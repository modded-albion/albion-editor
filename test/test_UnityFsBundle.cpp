/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <cstddef>

#include <memory>
#include <random>
#include <vector>

#include <gtest/gtest.h>
#include <moa/unityfs/Bundle.h>
#include <moa/unityfs/BundleWriter.h>

using namespace moa::unityfs;

namespace
{
/// Make bytes that compress well: a repeated pattern.
std::vector<std::byte> PatternBytes(size_t size)
{
	std::vector<std::byte> data(size);
	for (size_t i = 0; i < size; ++i)
	{
		data[i] = static_cast<std::byte>((i / 7) % 13);
	}
	return data;
}

/// Make bytes that do not compress: random values with a fixed seed.
std::vector<std::byte> RandomBytes(size_t size)
{
	std::mt19937 random(1234);
	std::vector<std::byte> data(size);
	for (auto& value : data)
	{
		value = static_cast<std::byte>(random() & 0xff);
	}
	return data;
}

moa::Result<Bundle> OpenInMemory(std::vector<std::byte> bytes)
{
	return Bundle::Open(std::make_unique<MemorySource>(std::move(bytes)));
}
} // namespace

TEST(UnityFsBundle, WritesAndReadsTheDirectory)
{
	const auto level = PatternBytes(300'000);
	const auto stream = RandomBytes(50'000);
	const std::vector<NodeInput> nodes {
	    {.path = "level1", .flags = node_flags::k_SerializedFile, .data = level},
	    {.path = "sharedassets1.assets.resS", .flags = 0, .data = stream},
	};
	auto written = WriteBundle(nodes, {.blockSize = 64 * 1024});
	ASSERT_TRUE(written) << written.GetError().message;

	auto bundle = OpenInMemory(std::move(*written));
	ASSERT_TRUE(bundle) << bundle.GetError().message;
	EXPECT_EQ(bundle->GetHeader().signature, "UnityFS");
	EXPECT_EQ(bundle->GetHeader().format, 8u);
	EXPECT_EQ(bundle->GetHeader().engineVersion, "6000.5.7f1");
	ASSERT_EQ(bundle->GetNodes().size(), 2u);
	EXPECT_EQ(bundle->GetNodes()[0].path, "level1");
	EXPECT_TRUE(bundle->GetNodes()[0].IsSerializedFile());
	EXPECT_FALSE(bundle->GetNodes()[1].IsSerializedFile());
	EXPECT_EQ(bundle->GetDataSize(), level.size() + stream.size());
	// 350,000 bytes in 64 KiB blocks make 6 blocks.
	EXPECT_EQ(bundle->GetBlocks().size(), 6u);
}

TEST(UnityFsBundle, ReadsEachNodeAsWritten)
{
	const auto level = PatternBytes(300'000);
	const auto stream = RandomBytes(50'000);
	const std::vector<NodeInput> nodes {{.path = "level1", .data = level}, {.path = "data.resS", .flags = 0, .data = stream}};
	auto bundle = OpenInMemory(WriteBundle(nodes, {.blockSize = 64 * 1024}).Value());
	ASSERT_TRUE(bundle);

	auto levelRead = bundle->ReadNode(*bundle->FindNode("level1"));
	ASSERT_TRUE(levelRead) << levelRead.GetError().message;
	EXPECT_EQ(*levelRead, level);
	auto streamRead = bundle->ReadNode(*bundle->FindNode("data.resS"));
	ASSERT_TRUE(streamRead) << streamRead.GetError().message;
	EXPECT_EQ(*streamRead, stream);
	EXPECT_EQ(bundle->FindNode("level2"), nullptr);
}

TEST(UnityFsBundle, KeepsBlocksThatDoNotCompressWithoutCompression)
{
	const auto stream = RandomBytes(100'000);
	const std::vector<NodeInput> nodes {{.path = "data.resS", .flags = 0, .data = stream}};
	auto bundle = OpenInMemory(WriteBundle(nodes).Value());
	ASSERT_TRUE(bundle);
	ASSERT_EQ(bundle->GetBlocks().size(), 1u);
	EXPECT_EQ(bundle->GetBlocks()[0].GetCompression(), Compression::None);
}

TEST(UnityFsBundle, ReadsARangeThatCrossesBlocks)
{
	const auto level = PatternBytes(200'000);
	const std::vector<NodeInput> nodes {{.path = "level1", .data = level}};
	auto bundle = OpenInMemory(WriteBundle(nodes, {.blockSize = 4096}).Value());
	ASSERT_TRUE(bundle);

	std::vector<std::byte> part(10'000);
	const auto& node = *bundle->FindNode("level1");
	ASSERT_TRUE(bundle->ReadNode(node, 4000, part));
	EXPECT_TRUE(std::equal(part.begin(), part.end(), level.begin() + 4000));

	// Read backwards, so that the cache must change block each time.
	for (int64_t offset = 190'000; offset >= 1000; offset -= 9'000)
	{
		std::vector<std::byte> small(100);
		ASSERT_TRUE(bundle->ReadNode(node, static_cast<uint64_t>(offset), small));
		EXPECT_TRUE(std::equal(small.begin(), small.end(), level.begin() + offset));
	}
}

TEST(UnityFsBundle, RefusesARangeOutsideTheNode)
{
	const auto level = PatternBytes(1000);
	const std::vector<NodeInput> nodes {{.path = "level1", .data = level}};
	auto bundle = OpenInMemory(WriteBundle(nodes).Value());
	ASSERT_TRUE(bundle);
	std::vector<std::byte> part(10);
	EXPECT_FALSE(bundle->ReadNode(*bundle->FindNode("level1"), 995, part));
}

TEST(UnityFsBundle, RefusesBadData)
{
	EXPECT_FALSE(OpenInMemory({}));
	std::vector<std::byte> notABundle(64, std::byte {'x'});
	EXPECT_FALSE(OpenInMemory(notABundle));

	// Cut a good bundle short: the reader must return an error, not crash.
	const auto level = PatternBytes(10'000);
	const std::vector<NodeInput> nodes {{.path = "level1", .data = level}};
	auto bytes = WriteBundle(nodes).Value();
	for (const size_t size : {8u, 40u, 60u, 100u})
	{
		std::vector<std::byte> cut(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(size));
		EXPECT_FALSE(OpenInMemory(cut)) << "size " << size;
	}
}
