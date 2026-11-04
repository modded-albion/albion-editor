/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <cstddef>
#include <cstdint>

#include <filesystem>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include <gtest/gtest.h>
#include <moa/unityfs/Bundle.h>
#include <moa/unityfs/BundleStreamWriter.h>
#include <moa/unityfs/BundleWriter.h>
#include <moa/unityfs/ByteSource.h>
#include <moa/unityfs/Objects.h>
#include <moa/unityfs/SerializedFile.h>
#include <moa/unityfs/SerializedFileWriter.h>

using namespace moa::unityfs;

namespace
{
constexpr uint32_t k_TestBlockSize = 4096;

std::vector<std::byte> Text(const std::string& text)
{
	const auto bytes = std::as_bytes(std::span(text));
	return {bytes.begin(), bytes.end()};
}

std::vector<std::byte> RandomBytes(size_t size, unsigned seed)
{
	std::mt19937 random(seed);
	std::vector<std::byte> data(size);
	for (auto& value : data)
	{
		value = static_cast<std::byte>(random() & 0xff);
	}
	return data;
}

/// A bundle with stream data, a serialized file of three TextAssets, and a large node after it.
struct TestBundle
{
	std::vector<std::byte> assets;
	std::vector<std::byte> before = RandomBytes(10'000, 1);
	std::vector<std::byte> after = RandomBytes(50'000, 2);
	std::vector<std::byte> bytes;

	TestBundle()
	{
		const auto first = Text(std::string(3000, 'a'));
		const auto second = Text("the second text asset");
		const auto third = Text(std::string(5000, 'c'));
		const std::vector<TextAssetInput> inputs {{"First", first}, {"Second", second}, {"Third", third}};
		assets = WriteTextAssetFile(inputs).Value();
		const std::vector<NodeInput> nodes {
		    {.path = "before.resS", .flags = 0, .data = before},
		    {.path = "data.assets", .data = assets},
		    {.path = "after.resS", .flags = 0, .data = after},
		};
		bytes = WriteBundle(nodes, {.blockSize = k_TestBlockSize}).Value();
	}

	[[nodiscard]] Bundle Open() const { return Bundle::Open(std::make_unique<MemorySource>(bytes)).Value(); }
};

std::filesystem::path TempFile(const std::string& name)
{
	const auto folder = std::filesystem::temp_directory_path() / "moa-tests";
	std::filesystem::create_directories(folder);
	return folder / name;
}

Bundle OpenFile(const std::filesystem::path& path)
{
	return Bundle::Open(std::move(FileSource::Open(path).Value())).Value();
}
} // namespace

TEST(SerializedFileRewrite, KeepsTheSameBytesWithNoChange)
{
	TestBundle test;
	auto bundle = test.Open();
	const auto* node = bundle.FindNode("data.assets");
	auto file = SerializedFile::Open(bundle, *node);
	ASSERT_TRUE(file) << file.GetError().message;
	auto content = RewriteSerializedFile(bundle, *node, *file, {});
	ASSERT_TRUE(content) << content.GetError().message;
	auto bytes = MaterializeContent(bundle, *node, *content);
	ASSERT_TRUE(bytes);
	EXPECT_EQ(*bytes, test.assets);
	// The metadata, then one copy of all the objects.
	EXPECT_LE(content->size(), 3u);
}

TEST(SerializedFileRewrite, ReplacesAnObjectAndMovesTheOthers)
{
	TestBundle test;
	auto bundle = test.Open();
	const auto* node = bundle.FindNode("data.assets");
	auto file = SerializedFile::Open(bundle, *node);
	ASSERT_TRUE(file);

	// A TextAsset with a longer text, written as the reader expects it.
	const std::string newText(777, 'n');
	std::vector<std::byte> object = WriteTextAssetFile(std::vector<TextAssetInput> {{"Second", Text(newText)}}).Value();
	auto single = SerializedFile::Parse(object).Value();
	const auto& info = single.GetObjects()[0];
	std::vector<std::byte> objectData(object.begin() + static_cast<std::ptrdiff_t>(single.GetDataOffset() + info.byteStart),
	                                  object.begin() +
	                                      static_cast<std::ptrdiff_t>(single.GetDataOffset() + info.byteStart + info.byteSize));

	const std::vector<ObjectReplacement> replacements {{.pathId = 2, .data = objectData}};
	auto content = RewriteSerializedFile(bundle, *node, *file, replacements);
	ASSERT_TRUE(content) << content.GetError().message;
	auto bytes = MaterializeContent(bundle, *node, *content);
	ASSERT_TRUE(bytes);

	auto rewritten = SerializedFile::Parse(*bytes);
	ASSERT_TRUE(rewritten) << rewritten.GetError().message;
	ASSERT_EQ(rewritten->GetObjects().size(), 3u);
	const std::vector<std::string> expected {std::string(3000, 'a'), newText, std::string(5000, 'c')};
	for (size_t i = 0; i < 3; ++i)
	{
		const auto& entry = rewritten->GetObjects()[i];
		EXPECT_EQ(entry.byteStart % 16, 0u);
		const auto start = rewritten->GetDataOffset() + entry.byteStart;
		auto asset = ReadTextAsset(std::span(*bytes).subspan(start, entry.byteSize));
		ASSERT_TRUE(asset) << asset.GetError().message;
		EXPECT_EQ(std::string(reinterpret_cast<const char*>(asset->bytes.data()), asset->bytes.size()), expected[i]);
	}
	// The file ends at the end of the last object.
	const auto& last = rewritten->GetObjects()[2];
	EXPECT_EQ(rewritten->GetDataOffset() + last.byteStart + last.byteSize, bytes->size());
}

TEST(SerializedFileRewrite, RefusesAnObjectThatIsNotThere)
{
	TestBundle test;
	auto bundle = test.Open();
	const auto* node = bundle.FindNode("data.assets");
	auto file = SerializedFile::Open(bundle, *node);
	ASSERT_TRUE(file);
	const std::vector<ObjectReplacement> replacements {{.pathId = 99, .data = {}}};
	EXPECT_FALSE(RewriteSerializedFile(bundle, *node, *file, replacements));
}

class BundleStreamWriterTest: public ::testing::TestWithParam<bool>
{
};

TEST_P(BundleStreamWriterTest, WritesTheChangedNodeAndKeepsTheOthers)
{
	TestBundle test;
	auto bundle = test.Open();
	const auto* node = bundle.FindNode("data.assets");
	auto file = SerializedFile::Open(bundle, *node);
	ASSERT_TRUE(file);
	const std::vector<ObjectReplacement> replacements {{.pathId = 1, .data = std::vector<std::byte>(12'345, std::byte {7})}};
	auto content = RewriteSerializedFile(bundle, *node, *file, replacements);
	ASSERT_TRUE(content);
	auto expectedNode = MaterializeContent(bundle, *node, *content);
	ASSERT_TRUE(expectedNode);

	const auto output = TempFile(GetParam() ? "grid.unity3d" : "compact.unity3d");
	const std::vector<NodeChange> changes {{.path = "data.assets", .content = *content}};
	auto report = WriteChangedBundle(bundle, changes, output, {.keepBlockGrid = GetParam(), .blockSize = k_TestBlockSize});
	ASSERT_TRUE(report) << report.GetError().message;
	EXPECT_EQ(report->bytesWritten, std::filesystem::file_size(output));
	EXPECT_GT(report->blocksCopied, 0u);
	EXPECT_FALSE(std::filesystem::exists(output.string() + ".blocks.tmp"));

	{
		auto copy = OpenFile(output);
		EXPECT_EQ(copy.GetHeader().flags, bundle.GetHeader().flags);
		EXPECT_EQ(copy.ReadNode(*copy.FindNode("before.resS")).Value(), test.before);
		EXPECT_EQ(copy.ReadNode(*copy.FindNode("data.assets")).Value(), *expectedNode);
		EXPECT_EQ(copy.ReadNode(*copy.FindNode("after.resS")).Value(), test.after);
		if (GetParam())
		{
			// Every block of the node after the change is a copy, so the node starts on the grid of the original.
			const auto shift = copy.FindNode("after.resS")->offset - bundle.FindNode("after.resS")->offset;
			EXPECT_EQ(shift % k_TestBlockSize, 0u);
		}
		else
		{
			EXPECT_EQ(copy.FindNode("after.resS")->offset, copy.FindNode("data.assets")->offset + expectedNode->size());
		}
	}
	std::error_code ignored;
	std::filesystem::remove(output, ignored);
}

INSTANTIATE_TEST_SUITE_P(Layouts, BundleStreamWriterTest, ::testing::Values(false, true));

TEST(BundleStreamWriter, CopiesEveryBlockWhenNothingChanges)
{
	TestBundle test;
	auto bundle = test.Open();
	const auto output = TempFile("same.unity3d");
	auto report = WriteChangedBundle(bundle, {}, output, {.blockSize = k_TestBlockSize});
	ASSERT_TRUE(report) << report.GetError().message;
	EXPECT_EQ(report->blocksEncoded, 0u);
	EXPECT_EQ(report->blocksCopied, bundle.GetBlocks().size());
	{
		auto copy = OpenFile(output);
		for (const auto& node : bundle.GetNodes())
		{
			EXPECT_EQ(copy.ReadNode(*copy.FindNode(node.path)).Value(), bundle.ReadNode(node).Value()) << node.path;
		}
	}
	std::error_code ignored;
	std::filesystem::remove(output, ignored);
}

TEST(BundleStreamWriter, RefusesANodeThatIsNotThere)
{
	TestBundle test;
	auto bundle = test.Open();
	const std::vector<NodeChange> changes {{.path = "missing", .content = {}}};
	EXPECT_FALSE(WriteChangedBundle(bundle, changes, TempFile("missing.unity3d"), {.blockSize = k_TestBlockSize}));
}
