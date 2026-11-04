/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <cstddef>

#include <memory>
#include <string>
#include <vector>

#include <gtest/gtest.h>
#include <moa/unityfs/AssetSet.h>
#include <moa/unityfs/Bundle.h>
#include <moa/unityfs/BundleWriter.h>
#include <moa/unityfs/Objects.h>
#include <moa/unityfs/SerializedFile.h>
#include <moa/unityfs/SerializedFileWriter.h>

using namespace moa::unityfs;

namespace
{
std::vector<std::byte> Text(const std::string& text)
{
	const auto bytes = std::as_bytes(std::span(text));
	return {bytes.begin(), bytes.end()};
}
} // namespace

TEST(SerializedFileWriter, WritesTextAssetsThatTheReaderReadsBack)
{
	const auto first = Text(R"({"m_header": 1})");
	const auto second = Text("seven");
	const std::vector<TextAssetInput> assets {{.name = "seedmoa", .bytes = first}, {.name = "MOADistricts", .bytes = second}};
	auto written = WriteTextAssetFile(assets);
	ASSERT_TRUE(written) << written.GetError().message;

	auto file = SerializedFile::Parse(*written);
	ASSERT_TRUE(file) << file.GetError().message;
	EXPECT_EQ(file->GetFormat(), 23u);
	ASSERT_EQ(file->GetObjects().size(), 2u);
	for (size_t i = 0; i < assets.size(); ++i)
	{
		const auto& object = file->GetObjects()[i];
		EXPECT_EQ(object.classId, static_cast<int32_t>(ClassId::TextAsset));
		const auto data =
		    std::span(*written).subspan(static_cast<size_t>(file->GetDataOffset() + object.byteStart), object.byteSize);
		auto text = ReadTextAsset(data);
		ASSERT_TRUE(text) << text.GetError().message;
		EXPECT_EQ(text->name, assets[i].name);
		EXPECT_TRUE(std::ranges::equal(text->bytes, assets[i].bytes));
	}
}

TEST(SerializedFileWriter, MakesABundleThatAnAssetSetReads)
{
	const auto content = Text("[1, 2, 3]");
	const std::vector<TextAssetInput> assets {{.name = "RoadDetails", .bytes = content}};
	const auto serialized = WriteTextAssetFile(assets).Value();
	const std::vector<NodeInput> nodes {{.path = "resources.assets", .data = serialized}};
	auto bundle = Bundle::Open(std::make_unique<MemorySource>(WriteBundle(nodes).Value()));
	ASSERT_TRUE(bundle) << bundle.GetError().message;

	AssetSet set(*bundle);
	auto location = set.Resolve("resources.assets", PPtr {.fileId = 0, .pathId = 1});
	ASSERT_TRUE(location) << location.GetError().message;
	auto text = ReadTextAsset(set.Read(*location).Value());
	ASSERT_TRUE(text) << text.GetError().message;
	EXPECT_EQ(text->name, "RoadDetails");
	EXPECT_TRUE(std::ranges::equal(text->bytes, content));
}

TEST(SerializedFileWriter, PadsTheNameAndTheTextTo4Bytes)
{
	const std::vector<std::byte> text(5, std::byte {'x'});
	const auto data = EncodeTextAsset("ab", text);
	// 4 bytes of name length, "ab" and 2 bytes of padding, 4 bytes of text length, 5 bytes of text and 3 of padding.
	ASSERT_EQ(data.size(), 20u);
	auto asset = ReadTextAsset(data);
	ASSERT_TRUE(asset) << asset.GetError().message;
	EXPECT_EQ(asset->name, "ab");
	EXPECT_EQ(asset->bytes, text);
}
