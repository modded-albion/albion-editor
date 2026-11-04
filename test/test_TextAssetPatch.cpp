/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <cctype>
#include <cstddef>
#include <cstdint>

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <gtest/gtest.h>
#include <moa/common/ExportPath.h>
#include <moa/unityfs/AssetSet.h>
#include <moa/unityfs/Bundle.h>
#include <moa/unityfs/BundleWriter.h>
#include <moa/unityfs/ByteSource.h>
#include <moa/unityfs/SerializedFileWriter.h>
#include <moa/unityfs/TextAssetPatch.h>

using namespace moa::unityfs;

namespace
{
std::vector<std::byte> Bytes(std::string_view text)
{
	const auto bytes = std::as_bytes(std::span(text));
	return {bytes.begin(), bytes.end()};
}

std::string Text(const std::vector<std::byte>& bytes)
{
	return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}

/// Make a bundle file with a serialized file of three TextAssets and a stream node, and return its path.
std::filesystem::path MakeBundleFile(const std::filesystem::path& folder, bool duplicateName = false)
{
	const auto start = Bytes(R"({"m_buildings": [{"m_x": 1.0}]})");
	const auto districts = Bytes(R"({"m_districtPolygons": []})");
	const auto other = Bytes(std::string(300'000, 'x'));
	const std::vector<TextAssetInput> assets {
	    {.name = "seedmoa", .bytes = start},
	    {.name = duplicateName ? "seedmoa" : "MOADistricts", .bytes = districts},
	    {.name = "bedrock", .bytes = other},
	};
	auto file = WriteTextAssetFile(assets);
	EXPECT_TRUE(file) << file.GetError().message;
	const auto stream = Bytes(std::string(200'000, 's'));
	const std::vector<NodeInput> nodes {
	    {.path = "resources.assets", .flags = node_flags::k_SerializedFile, .data = *file},
	    {.path = "resources.assets.resS", .flags = 0, .data = stream},
	};
	auto bundle = WriteBundle(nodes);
	EXPECT_TRUE(bundle) << bundle.GetError().message;
	std::filesystem::create_directories(folder);
	const auto path = folder / (duplicateName ? "duplicate.unity3d" : "original.unity3d");
	std::ofstream(path, std::ios::binary)
	    .write(reinterpret_cast<const char*>(bundle->data()), static_cast<std::streamsize>(bundle->size()));
	return path;
}

Bundle OpenBundle(const std::filesystem::path& path)
{
	auto source = FileSource::Open(path);
	EXPECT_TRUE(source) << source.GetError().message;
	auto bundle = Bundle::Open(std::move(*source));
	EXPECT_TRUE(bundle) << bundle.GetError().message;
	return std::move(*bundle);
}

std::string ReadText(Bundle& bundle, std::string_view name)
{
	AssetSet assets(bundle);
	auto location = assets.FindNamed("resources.assets", ClassId::TextAsset, name);
	EXPECT_TRUE(location) << location.GetError().message;
	auto data = assets.Read(*location);
	auto text = data ? ReadTextAsset(*data) : moa::Result<TextAsset>(data.GetError());
	EXPECT_TRUE(text) << text.GetError().message;
	return Text(text->bytes);
}

class TextAssetPatch: public ::testing::Test
{
protected:
	void SetUp() override
	{
		_folder = std::filesystem::temp_directory_path() / "moa-test-text-asset-patch";
		std::filesystem::remove_all(_folder);
	}
	void TearDown() override { std::filesystem::remove_all(_folder); }

	std::filesystem::path _folder;
};
} // namespace

TEST_F(TextAssetPatch, ReplacesTheNamedTextAssetsAndKeepsTheRest)
{
	auto original = OpenBundle(MakeBundleFile(_folder));
	const std::vector<TextAssetUpdate> updates {
	    {.name = "seedmoa", .bytes = Bytes(R"({"m_buildings": [{"m_x": 25.5}], "more": "a longer text than before"})")},
	    {.name = "MOADistricts", .bytes = Bytes(R"({"m_districtPolygons": [1]})"), .pathId = std::nullopt},
	};
	const auto output = _folder / "copy.unity3d";
	auto report = WriteTextAssetCopy(original, "resources.assets", updates, output);
	ASSERT_TRUE(report) << report.GetError().message;
	ASSERT_EQ(report->replaced.size(), 2u);
	EXPECT_EQ(report->replaced[0].name, "seedmoa");

	auto copy = OpenBundle(output);
	EXPECT_EQ(ReadText(copy, "seedmoa"), Text(updates[0].bytes));
	EXPECT_EQ(ReadText(copy, "MOADistricts"), Text(updates[1].bytes));
	EXPECT_EQ(ReadText(copy, "bedrock"), ReadText(original, "bedrock"));
	auto originalStream = original.ReadNode(*original.FindNode("resources.assets.resS"));
	auto copyStream = copy.ReadNode(*copy.FindNode("resources.assets.resS"));
	ASSERT_TRUE(originalStream && copyStream);
	EXPECT_EQ(*originalStream, *copyStream);
}

TEST_F(TextAssetPatch, TheSameTextGivesTheSameNode)
{
	auto original = OpenBundle(MakeBundleFile(_folder));
	const std::vector<TextAssetUpdate> updates {
	    {.name = "seedmoa", .bytes = Bytes(ReadText(original, "seedmoa")), .pathId = std::nullopt}};
	const auto output = _folder / "same.unity3d";
	ASSERT_TRUE(WriteTextAssetCopy(original, "resources.assets", updates, output));
	auto copy = OpenBundle(output);
	auto before = original.ReadNode(*original.FindNode("resources.assets"));
	auto after = copy.ReadNode(*copy.FindNode("resources.assets"));
	ASSERT_TRUE(before && after);
	EXPECT_EQ(*before, *after);
}

TEST_F(TextAssetPatch, ReportsProgressToTheEnd)
{
	auto original = OpenBundle(MakeBundleFile(_folder));
	const std::vector<TextAssetUpdate> updates {{.name = "seedmoa", .bytes = Bytes("{}"), .pathId = std::nullopt}};
	double last = -1.0;
	bool increasing = true;
	StreamWriteOptions options;
	options.progress = [&](double done) {
		increasing = increasing && done >= last;
		last = done;
	};
	ASSERT_TRUE(WriteTextAssetCopy(original, "resources.assets", updates, _folder / "progress.unity3d", options));
	EXPECT_TRUE(increasing);
	EXPECT_DOUBLE_EQ(last, 1.0);
}

TEST_F(TextAssetPatch, RefusesAMissingOrRepeatedName)
{
	auto original = OpenBundle(MakeBundleFile(_folder));
	const std::vector<TextAssetUpdate> missing {{.name = "nothing", .bytes = Bytes("{}"), .pathId = std::nullopt}};
	EXPECT_FALSE(WriteTextAssetCopy(original, "resources.assets", missing, _folder / "missing.unity3d"));
	EXPECT_FALSE(std::filesystem::exists(_folder / "missing.unity3d"));

	auto duplicate = OpenBundle(MakeBundleFile(_folder, true));
	const std::vector<TextAssetUpdate> twice {{.name = "seedmoa", .bytes = Bytes("{}"), .pathId = std::nullopt}};
	EXPECT_FALSE(WriteTextAssetCopy(duplicate, "resources.assets", twice, _folder / "twice.unity3d"));

	const std::vector<TextAssetUpdate> sameUpdateTwice {{.name = "seedmoa", .bytes = Bytes("{}"), .pathId = std::nullopt},
	                                                    {.name = "seedmoa", .bytes = Bytes("{}"), .pathId = std::nullopt}};
	EXPECT_FALSE(WriteTextAssetCopy(original, "resources.assets", sameUpdateTwice, _folder / "two.unity3d"));
}

namespace
{
/// The texts of the TextAssets of the serialized file, in the order of their objects, with their path ids.
std::vector<std::pair<int64_t, std::string>> AllTexts(Bundle& bundle)
{
	std::vector<std::pair<int64_t, std::string>> texts;
	const auto* node = bundle.FindNode("resources.assets");
	auto file = SerializedFile::Open(bundle, *node);
	EXPECT_TRUE(file);
	for (const auto& object : file->GetObjects())
	{
		auto data = file->ReadObject(bundle, *node, object);
		auto text = data ? ReadTextAsset(*data) : moa::Result<TextAsset>(data.GetError());
		EXPECT_TRUE(text);
		texts.emplace_back(object.pathId, Text(text->bytes));
	}
	return texts;
}
} // namespace

TEST_F(TextAssetPatch, APathIdChoosesOneOfTwoTextAssetsWithOneName)
{
	auto duplicate = OpenBundle(MakeBundleFile(_folder, true));
	const auto before = AllTexts(duplicate);
	ASSERT_EQ(before.size(), 3u);
	const auto second = before[1].first;
	const std::vector<TextAssetUpdate> updates {{.name = "seedmoa", .bytes = Bytes("{}"), .pathId = second}};
	const auto output = _folder / "chosen.unity3d";
	auto report = WriteTextAssetCopy(duplicate, "resources.assets", updates, output);
	ASSERT_TRUE(report) << report.GetError().message;
	ASSERT_EQ(report->replaced.size(), 1u);
	EXPECT_EQ(report->replaced[0].pathId, second);
	auto copy = OpenBundle(output);
	const auto after = AllTexts(copy);
	ASSERT_EQ(after.size(), 3u);
	EXPECT_EQ(after[0], before[0]);
	EXPECT_EQ(after[1].second, "{}");
	EXPECT_EQ(after[2], before[2]);

	// The path id must be a TextAsset with the name of the update.
	const std::vector<TextAssetUpdate> wrongName {{.name = "bedrock", .bytes = Bytes("{}"), .pathId = second}};
	EXPECT_FALSE(WriteTextAssetCopy(duplicate, "resources.assets", wrongName, _folder / "wrong.unity3d"));
	const std::vector<TextAssetUpdate> missing {{.name = "seedmoa", .bytes = Bytes("{}"), .pathId = 999'999}};
	EXPECT_FALSE(WriteTextAssetCopy(duplicate, "resources.assets", missing, _folder / "missing.unity3d"));
}

TEST_F(TextAssetPatch, FindsObjectsByName)
{
	auto bundle = OpenBundle(MakeBundleFile(_folder, true));
	const auto* node = bundle.FindNode("resources.assets");
	ASSERT_NE(node, nullptr);
	auto file = SerializedFile::Open(bundle, *node);
	ASSERT_TRUE(file);
	auto found = FindNamedObjects(bundle, *node, *file, ClassId::TextAsset, "seedmoa");
	ASSERT_TRUE(found) << found.GetError().message;
	EXPECT_EQ(found->size(), 2u);
	found = FindNamedObjects(bundle, *node, *file, ClassId::TextAsset, "missing");
	ASSERT_TRUE(found);
	EXPECT_TRUE(found->empty());
	found = FindNamedObjects(bundle, *node, *file, ClassId::Texture2D, "bedrock");
	ASSERT_TRUE(found);
	EXPECT_TRUE(found->empty());
}

TEST(ExportPath, AllowsOnlyTheExportFolder)
{
	const std::filesystem::path folder = moa::k_GameDataExportFolder;
	const std::array<std::filesystem::path, 1> inputs {folder / "input.unity3d"};
	EXPECT_TRUE(moa::CheckExportTarget(folder / "copy.unity3d", folder, inputs));
#if defined(_WIN32)
	// On Windows, the test ignores case and the kind of separator.
	auto upper = std::filesystem::absolute(folder / "x.unity3d").string();
	std::ranges::transform(upper, upper.begin(),
	                       [](char c) { return static_cast<char>(std::toupper(static_cast<unsigned char>(c))); });
	std::ranges::replace(upper, '/', '\\');
	EXPECT_TRUE(moa::CheckExportTarget(upper, folder, inputs));
#endif
	EXPECT_FALSE(moa::CheckExportTarget(folder, folder, inputs));
	EXPECT_FALSE(moa::CheckExportTarget(folder / "input.unity3d", folder, inputs));
	EXPECT_FALSE(moa::CheckExportTarget(folder.parent_path() / "database" / "x.unity3d", folder, inputs));

	// A folder with the files of the game is a game folder, also when it is the allowed folder.
	const auto game = std::filesystem::temp_directory_path() / "moa-export-path-game";
	std::filesystem::create_directories(game / "moa_Data");
	EXPECT_TRUE(moa::PathIsInGameFolder(game / "moa_Data" / "data.unity3d"));
	EXPECT_FALSE(moa::CheckExportTarget(game / "moa_Data" / "data.unity3d", folder, inputs));
	EXPECT_FALSE(moa::CheckExportTarget(game / "copy.unity3d", game, inputs));
	EXPECT_FALSE(moa::PathIsInGameFolder(folder / "copy.unity3d"));
	std::filesystem::remove_all(game);
}
