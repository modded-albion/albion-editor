/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <cstddef>
#include <cstdint>

#include <algorithm>
#include <array>
#include <bit>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>
#include <moa/terrain/Heightfield.h>
#include <moa/terrain/TerrainData.h>

#include "TestData.h"

using namespace moa::terrain;

namespace
{
/// Little-endian bytes for the test objects.
class Bytes
{
public:
	template <typename T>
	Bytes& Add(T value)
	{
		const auto bits = std::bit_cast<std::array<std::byte, sizeof(T)>>(value);
		data.insert(data.end(), bits.begin(), bits.end());
		return *this;
	}
	Bytes& Align()
	{
		data.resize((data.size() + 3) / 4 * 4);
		return *this;
	}
	Bytes& String(const std::string& text)
	{
		Add(static_cast<int32_t>(text.size()));
		for (const auto c : text)
		{
			data.push_back(static_cast<std::byte>(c));
		}
		return Align();
	}
	Bytes& PPtr(int32_t file, int64_t path) { return Add(file).Add(path); }

	std::vector<std::byte> data;
};

struct TerrainOptions
{
	int32_t resolution = 3;
	int32_t detailPrototypes = 0;
	int32_t holes = 0;
	size_t extraBytes = 0;
};

/// Make a TerrainData object with the layout of Unity 6000.5: a 3 x 3 land with heights 0..8, two trees, one tree
/// prototype, two empty detail patches.
std::vector<std::byte> MakeTerrainData(const TerrainOptions& options = {})
{
	Bytes bytes;
	bytes.String("Land");
	bytes.Add(int32_t {1}).PPtr(0, 10);             // Terrain layers
	bytes.Add(int32_t {2}).PPtr(0, 20).PPtr(0, 21); // Alpha textures
	bytes.Add(int32_t {512}).Add(int32_t {256});    // Alphamap and base map resolutions
	bytes.Add(int32_t {2});                         // Detail patches
	bytes.Add(int32_t {0}).Add(int32_t {0}).Add(int32_t {0}).Add(int32_t {0});
	bytes.Add(options.detailPrototypes);
	bytes.Add(int32_t {32}).Add(int32_t {16}); // Patch count and samples
	for (int i = 0; i < 7; ++i)
	{
		bytes.Add(0.5f); // Grass tint (4), strength, amount, speed
	}
	bytes.Add(int32_t {1}); // Scatter mode
	bytes.Add(int32_t {2}); // Trees
	for (int tree = 0; tree < 2; ++tree)
	{
		bytes.Add(0.25f * static_cast<float>(tree + 1)).Add(0.1f).Add(0.75f).Add(1.5f).Add(2.0f).Add(3.0f);
		bytes.Add(uint32_t {0xffffffff}).Add(uint32_t {0xffffffff}).Add(int32_t {tree});
	}
	bytes.Add(int32_t {1}).PPtr(0, 30).Add(0.0f).Add(int32_t {0x7fffffff}); // Tree prototypes
	bytes.Add(int32_t {0});                                                 // Texture atlases
	bytes.PPtr(1, 67).PPtr(1, 106).PPtr(1, 99);                             // Detail shaders
	const int32_t count = options.resolution * options.resolution;
	bytes.Add(count);
	for (int32_t i = 0; i < count; ++i)
	{
		bytes.Add(static_cast<int16_t>(i * 1000));
	}
	bytes.Align();
	bytes.Add(options.holes);
	for (int32_t i = 0; i < options.holes; ++i)
	{
		bytes.Add(uint8_t {1});
	}
	bytes.Align();
	bytes.Add(int32_t {0}); // Holes of the levels of detail
	bytes.Add(uint8_t {1}).Align();
	bytes.Add(int32_t {2}).Add(0.0f).Add(0.0f);     // The error of each level
	bytes.Add(int32_t {2}).Add(0.0f).Add(1.0f);     // The lowest and highest heights
	bytes.Add(options.resolution).Add(int32_t {1}); // Resolution and levels
	bytes.Add(0.5f).Add(327.66f).Add(0.5f);         // Scale
	bytes.Add(int32_t {1}).PPtr(1, 3669);           // Shaders to load first
	bytes.data.resize(bytes.data.size() + options.extraBytes);
	return bytes.data;
}
} // namespace

TEST(TerrainData, ReadsTheLayoutOfUnity6)
{
	const auto data = MakeTerrainData();
	auto terrain = ReadTerrainData(data);
	ASSERT_TRUE(terrain) << terrain.GetError().message;
	EXPECT_EQ(terrain->name, "Land");
	EXPECT_EQ(terrain->terrainLayers.size(), 1u);
	EXPECT_EQ(terrain->alphaTextures.size(), 2u);
	EXPECT_EQ(terrain->alphamapResolution, 512);
	EXPECT_EQ(terrain->detailPatchCount, 32);
	ASSERT_EQ(terrain->trees.size(), 2u);
	EXPECT_FLOAT_EQ(terrain->trees[1].position[0], 0.5f);
	EXPECT_EQ(terrain->trees[1].prototype, 1);
	ASSERT_EQ(terrain->treePrototypes.size(), 1u);
	EXPECT_EQ(terrain->treePrototypes[0].prefab.pathId, 30);
	EXPECT_EQ(terrain->resolution, 3);
	ASSERT_EQ(terrain->heights.size(), 9u);
	EXPECT_EQ(terrain->heights[8], 8000);
	EXPECT_FLOAT_EQ(terrain->scale[1], 327.66f);
}

TEST(TerrainData, RefusesBytesLeftOrMissing)
{
	EXPECT_FALSE(ReadTerrainData(MakeTerrainData({.extraBytes = 8})));
	auto data = MakeTerrainData();
	data.resize(data.size() - 6);
	EXPECT_FALSE(ReadTerrainData(data));
}

TEST(TerrainData, RefusesLayoutsThatNoDataProves)
{
	EXPECT_FALSE(ReadTerrainData(MakeTerrainData({.detailPrototypes = 1})));
	EXPECT_FALSE(ReadTerrainData(MakeTerrainData({.holes = 4})));
}

TEST(TerrainData, ReadsTheStartOfATerrainComponent)
{
	Bytes bytes;
	bytes.PPtr(0, 39294).Add(uint8_t {1}).Align().PPtr(2, 26140).Add(5000.0f);
	auto component = ReadTerrainComponent(bytes.data);
	ASSERT_TRUE(component) << component.GetError().message;
	EXPECT_EQ(component->gameObject.pathId, 39294);
	EXPECT_TRUE(component->enabled);
	EXPECT_EQ(component->terrainData.fileId, 2);
	EXPECT_EQ(component->terrainData.pathId, 26140);
}

TEST(Heightfield, ConvertsSamplesToMetres)
{
	auto terrain = ReadTerrainData(MakeTerrainData());
	ASSERT_TRUE(terrain);
	const auto field = Heightfield::FromTerrainData(*terrain, {-10.0f, 20.0f});
	ASSERT_EQ(field.Resolution(), 3);
	// A sample of 32766 is the whole height scale; the samples are 0, 1000, ..., 8000 and the scale is 327.66.
	EXPECT_NEAR(field.Sample(2, 2), 8000.0f / 32766.0f * 327.66f, 1e-3f);
	EXPECT_FLOAT_EQ(field.MinHeight(), 0.0f);
	EXPECT_NEAR(field.MaxHeight(), 80.0f, 1e-2f);
	EXPECT_FLOAT_EQ(field.Size()[0], 1.0f);
}

TEST(Heightfield, ConvertsBetweenWorldAndGrid)
{
	const Heightfield field(3, {-695.0f, -285.0f}, {0.25f, 0.25f}, std::vector<float>(9, 0.0f));
	const auto grid = field.WorldToGrid(-694.5f, -284.75f);
	EXPECT_FLOAT_EQ(grid[0], 2.0f);
	EXPECT_FLOAT_EQ(grid[1], 1.0f);
	const auto world = field.GridToWorld(2.0f, 1.0f);
	EXPECT_FLOAT_EQ(world[0], -694.5f);
	EXPECT_FLOAT_EQ(world[1], -284.75f);
	EXPECT_TRUE(field.Contains(-694.6f, -285.0f));
	EXPECT_FALSE(field.Contains(-694.4f, -285.0f));
}

TEST(Heightfield, InterpolatesAndClampsHeights)
{
	// Heights 0..8 in metres, row by row; the rows go along z.
	std::vector<float> heights(9);
	for (size_t i = 0; i < heights.size(); ++i)
	{
		heights[i] = static_cast<float>(i);
	}
	const Heightfield field(3, {0.0f, 0.0f}, {1.0f, 1.0f}, heights);
	EXPECT_FLOAT_EQ(field.HeightAt(1.0f, 1.0f), 4.0f);
	EXPECT_FLOAT_EQ(field.HeightAt(0.5f, 0.0f), 0.5f); // Between columns 0 and 1 of row 0
	EXPECT_FLOAT_EQ(field.HeightAt(0.0f, 0.5f), 1.5f); // Between rows 0 and 1 of column 0
	EXPECT_FLOAT_EQ(field.HeightAt(0.5f, 0.5f), 2.0f);
	EXPECT_FLOAT_EQ(field.HeightAt(-5.0f, -5.0f), 0.0f); // Outside: the nearest edge
	EXPECT_FLOAT_EQ(field.HeightAt(9.0f, 9.0f), 8.0f);
}

TEST(Heightfield, HalvesTheResolutionAndKeepsTheSize)
{
	std::vector<float> heights(25);
	for (size_t i = 0; i < heights.size(); ++i)
	{
		heights[i] = static_cast<float>(i);
	}
	const Heightfield field(5, {0.0f, 0.0f}, {1.0f, 1.0f}, heights);
	const auto half = field.Halved();
	EXPECT_EQ(half.Resolution(), 3);
	EXPECT_FLOAT_EQ(half.Size()[0], field.Size()[0]);
	EXPECT_FLOAT_EQ(half.Sample(2, 2), 24.0f);
	EXPECT_FLOAT_EQ(half.HeightAt(2.0f, 2.0f), field.HeightAt(2.0f, 2.0f));
}

TEST(Heightfield, RefusesTheWrongNumberOfHeights)
{
	const Heightfield field(3, {0.0f, 0.0f}, {1.0f, 1.0f}, std::vector<float>(8, 1.0f));
	EXPECT_TRUE(field.Empty());
	EXPECT_FLOAT_EQ(field.HeightAt(0.0f, 0.0f), 0.0f);
}

TEST(TerrainData, ReadsTheLandOfTheGame)
{
	// The TerrainData "MoATerrain" of the game, extracted with moa_bundletool. The test does not run without it.
	const std::filesystem::path path = moa::test::ExtractedFolder() / "MoATerrain.TerrainData.bin";
	if (!std::filesystem::exists(path))
	{
		GTEST_SKIP() << "no extracted TerrainData at " << path.string();
	}
	std::ifstream file(path, std::ios::binary);
	std::vector<std::byte> data(std::filesystem::file_size(path));
	file.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));
	auto terrain = ReadTerrainData(data);
	ASSERT_TRUE(terrain) << terrain.GetError().message;
	EXPECT_EQ(terrain->name, "MoATerrain");
	EXPECT_EQ(terrain->resolution, 4097);
	EXPECT_EQ(terrain->levels, 8);
	EXPECT_EQ(terrain->terrainLayers.size(), 16u);
	EXPECT_EQ(terrain->alphaTextures.size(), 4u);
	EXPECT_EQ(terrain->trees.size(), 8247u);
	EXPECT_EQ(terrain->treePrototypes.size(), 70u);
	const auto [low, high] = std::ranges::minmax_element(terrain->heights);
	EXPECT_EQ(*low, 463);
	EXPECT_EQ(*high, 1622);
	EXPECT_FLOAT_EQ(terrain->scale[0], 0.25f);
	EXPECT_NEAR(terrain->scale[1], 3686.4f, 1e-2f);
}
