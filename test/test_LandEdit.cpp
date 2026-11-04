/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <cstddef>
#include <cstdint>
#include <cstring>

#include <algorithm>
#include <array>
#include <bit>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>
#include <moa/terrain/GridRect.h>
#include <moa/terrain/Heightfield.h>
#include <moa/terrain/LandBrush.h>
#include <moa/terrain/TerrainData.h>
#include <moa/terrain/TerrainWrite.h>

#include "TestData.h"

using namespace moa::terrain;

namespace
{
/// A flat land of 33 x 33 samples, 1 m apart, at height 10 m, with the origin at (0, 0).
Heightfield FlatLand(float height = 10.0f, int32_t resolution = 33)
{
	return Heightfield(resolution, {0.0f, 0.0f}, {1.0f, 1.0f},
	                   std::vector<float>(static_cast<size_t>(resolution) * static_cast<size_t>(resolution), height));
}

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
	Bytes& PPtr(int32_t file, int64_t path) { return Add(file).Add(path); }

	std::vector<std::byte> data;
};

struct TestTree
{
	float x = 0.0f;
	float y = 0.0f;
	float z = 0.0f;
};

/// Make a TerrainData object with the layout of Unity 6000.5, the heights, the trees and the patch data that Unity
/// calculates for the heights.
std::vector<std::byte> MakeTerrainData(const std::vector<int16_t>& heights, int32_t resolution, int32_t levels,
                                       const std::vector<TestTree>& trees)
{
	Bytes bytes;
	bytes.Add(int32_t {4}).Add('L').Add('a').Add('n').Add('d');
	bytes.Add(int32_t {0});                      // Terrain layers
	bytes.Add(int32_t {0});                      // Alpha textures
	bytes.Add(int32_t {512}).Add(int32_t {256}); // Alphamap and base map resolutions
	bytes.Add(int32_t {0});                      // Detail patches
	bytes.Add(int32_t {0});                      // Detail prototypes
	bytes.Add(int32_t {32}).Add(int32_t {16});   // Patch count and samples
	for (int i = 0; i < 7; ++i)
	{
		bytes.Add(0.5f); // Grass tint (4), strength, amount, speed
	}
	bytes.Add(int32_t {1}); // Scatter mode
	bytes.Add(static_cast<int32_t>(trees.size()));
	for (const auto& tree : trees)
	{
		bytes.Add(tree.x).Add(tree.y).Add(tree.z).Add(1.0f).Add(1.0f).Add(0.0f);
		bytes.Add(uint32_t {0xffffffff}).Add(uint32_t {0xffffffff}).Add(int32_t {0});
	}
	bytes.Add(int32_t {0});                     // Tree prototypes
	bytes.Add(int32_t {0});                     // Texture atlases
	bytes.PPtr(1, 67).PPtr(1, 106).PPtr(1, 99); // Detail shaders
	bytes.Add(static_cast<int32_t>(heights.size()));
	for (const auto height : heights)
	{
		bytes.Add(height);
	}
	bytes.Align();
	bytes.Add(int32_t {0}).Add(int32_t {0}); // Holes
	bytes.Add(uint8_t {1}).Align();
	const auto patches = ComputePatchData(heights, resolution, levels);
	EXPECT_TRUE(patches);
	bytes.Add(static_cast<int32_t>(patches->errors.size()));
	for (const auto value : patches->errors)
	{
		bytes.Add(value);
	}
	bytes.Add(static_cast<int32_t>(patches->bounds.size()));
	for (const auto value : patches->bounds)
	{
		bytes.Add(value);
	}
	bytes.Add(resolution).Add(levels);
	bytes.Add(0.25f).Add(3276.6f).Add(0.25f);
	bytes.Add(int32_t {0}); // Shaders to load first
	return bytes.data;
}

/// The heights of a 9 x 9 land with a slope along x.
std::vector<int16_t> SlopeHeights()
{
	std::vector<int16_t> heights(81);
	for (int32_t row = 0; row < 9; ++row)
	{
		for (int32_t column = 0; column < 9; ++column)
		{
			heights[static_cast<size_t>(row * 9 + column)] = static_cast<int16_t>(100 + column * 10);
		}
	}
	return heights;
}
} // namespace

TEST(GridRect, JoinsAndCuts)
{
	const GridRect a {.column = 0, .row = 0, .width = 4, .height = 4};
	const GridRect b {.column = 2, .row = 3, .width = 4, .height = 2};
	EXPECT_EQ(Union(a, b), (GridRect {.column = 0, .row = 0, .width = 6, .height = 5}));
	EXPECT_EQ(Intersect(a, b), (GridRect {.column = 2, .row = 3, .width = 2, .height = 1}));
	EXPECT_TRUE(Intersect(a, {.column = 4, .row = 0, .width = 2, .height = 2}).Empty());
	EXPECT_EQ(Union(GridRect {}, b), b);
	EXPECT_EQ(b.Count(), 8u);
}

TEST(Heightfield, CopiesAndWritesRegions)
{
	auto land = FlatLand(10.0f, 5);
	auto region = land.Copy({.column = 3, .row = 3, .width = 4, .height = 4});
	ASSERT_EQ(region.rect, (GridRect {.column = 3, .row = 3, .width = 2, .height = 2}));
	region.At(4, 4) = 30.0f;
	region.At(3, 3) = -2.0f;
	land.Write(region);
	EXPECT_FLOAT_EQ(land.Sample(4, 4), 30.0f);
	EXPECT_FLOAT_EQ(land.Sample(3, 3), -2.0f);
	EXPECT_FLOAT_EQ(land.Sample(3, 4), 10.0f);
	EXPECT_FLOAT_EQ(land.MaxHeight(), 30.0f);
	EXPECT_FLOAT_EQ(land.MinHeight(), -2.0f);
}

TEST(LandBrush, WeightFallsFromTheCentreToTheEdge)
{
	EXPECT_FLOAT_EQ(BrushWeight(0.0f, 10.0f, 0.5f), 1.0f);
	EXPECT_FLOAT_EQ(BrushWeight(5.0f, 10.0f, 0.5f), 1.0f);
	EXPECT_FLOAT_EQ(BrushWeight(7.5f, 10.0f, 0.5f), 0.5f);
	EXPECT_FLOAT_EQ(BrushWeight(10.0f, 10.0f, 0.5f), 0.0f);
	EXPECT_FLOAT_EQ(BrushWeight(9.99f, 10.0f, 0.0f), 1.0f);
	EXPECT_GT(BrushWeight(1.0f, 10.0f, 1.0f), BrushWeight(2.0f, 10.0f, 1.0f));
	EXPECT_FLOAT_EQ(BrushWeight(1.0f, 0.0f, 0.5f), 0.0f);
}

TEST(LandBrush, RectangleStaysOnTheLand)
{
	const auto land = FlatLand();
	EXPECT_EQ(BrushRect(land, 16.0f, 16.0f, 2.5f), (GridRect {.column = 14, .row = 14, .width = 5, .height = 5}));
	EXPECT_EQ(BrushRect(land, 0.0f, 32.0f, 2.0f), (GridRect {.column = 0, .row = 30, .width = 3, .height = 3}));
	EXPECT_TRUE(BrushRect(land, 100.0f, 16.0f, 2.0f).Empty());
	EXPECT_TRUE(BrushRect(land, 1.0e9f, -1.0e9f, 2.0f).Empty());
}

TEST(LandBrush, RaisesAndLowersInsideTheRadius)
{
	auto land = FlatLand();
	const Brush raise {.mode = BrushMode::Raise, .radius = 4.0f, .strength = 1.0f, .falloff = 0.5f};
	const auto rect = ApplyBrush(land, raise, 16.0f, 16.0f, 0.05f);
	EXPECT_EQ(rect, BrushRect(land, 16.0f, 16.0f, 4.0f));
	EXPECT_FLOAT_EQ(land.Sample(16, 16), 10.0f + k_BrushMetresPerSecond * 0.05f);
	EXPECT_GT(land.Sample(19, 16), 10.0f);
	EXPECT_LT(land.Sample(19, 16), land.Sample(16, 16));
	EXPECT_FLOAT_EQ(land.Sample(20, 16), 10.0f);
	EXPECT_FLOAT_EQ(land.Sample(10, 10), 10.0f);

	Brush lower = raise;
	lower.mode = BrushMode::Lower;
	ApplyBrush(land, lower, 16.0f, 16.0f, 0.05f);
	EXPECT_NEAR(land.Sample(16, 16), 10.0f, 1e-5f);
}

TEST(LandBrush, LimitsTheTimeStepAndTheHeight)
{
	auto land = FlatLand();
	const Brush raise {.mode = BrushMode::Raise, .radius = 3.0f, .strength = 1.0f, .falloff = 0.0f, .limits = {0.0f, 11.0f}};
	ApplyBrush(land, raise, 16.0f, 16.0f, 5.0f);
	EXPECT_FLOAT_EQ(land.Sample(16, 16), 11.0f);
	auto other = FlatLand();
	Brush free = raise;
	free.limits = {0.0f, 1000.0f};
	ApplyBrush(other, free, 16.0f, 16.0f, 5.0f);
	EXPECT_FLOAT_EQ(other.Sample(16, 16), 10.0f + k_BrushMetresPerSecond * k_BrushMaxSeconds);
}

TEST(LandBrush, FlattensToTheTarget)
{
	auto land = FlatLand();
	const Brush flatten {.mode = BrushMode::Flatten, .radius = 4.0f, .strength = 1.0f, .falloff = 0.0f, .targetHeight = 20.0f};
	for (int i = 0; i < 40; ++i)
	{
		ApplyBrush(land, flatten, 16.0f, 16.0f, 0.1f);
	}
	EXPECT_NEAR(land.Sample(16, 16), 20.0f, 1e-3f);
	EXPECT_NEAR(land.Sample(18, 18), 20.0f, 1e-3f);
	EXPECT_FLOAT_EQ(land.Sample(16, 21), 10.0f);
}

TEST(LandBrush, SmoothsASpike)
{
	auto land = FlatLand();
	land.Write({.rect = {.column = 16, .row = 16, .width = 1, .height = 1}, .heights = {50.0f}});
	const Brush smooth {.mode = BrushMode::Smooth, .radius = 6.0f, .strength = 1.0f, .falloff = 0.5f};
	ApplyBrush(land, smooth, 16.0f, 16.0f, 0.1f);
	EXPECT_LT(land.Sample(16, 16), 50.0f);
	EXPECT_GT(land.Sample(17, 16), 10.0f);
	// The mean keeps a flat land flat.
	auto flat = FlatLand();
	ApplyBrush(flat, smooth, 16.0f, 16.0f, 0.1f);
	EXPECT_FLOAT_EQ(flat.Sample(16, 16), 10.0f);
	EXPECT_FLOAT_EQ(flat.Sample(0, 0), 10.0f);
}

TEST(LandBrush, ChangedRectangleIsTheSmallest)
{
	const auto land = FlatLand();
	auto before = land.Copy({.column = 4, .row = 4, .width = 10, .height = 10});
	auto after = before;
	EXPECT_TRUE(ChangedRect(before, after).Empty());
	after.At(6, 9) = 1.0f;
	after.At(8, 5) = 2.0f;
	const auto changed = ChangedRect(before, after);
	EXPECT_EQ(changed, (GridRect {.column = 6, .row = 5, .width = 3, .height = 5}));
	const auto cropped = Crop(after, changed);
	EXPECT_EQ(cropped.rect, changed);
	EXPECT_FLOAT_EQ(cropped.At(6, 9), 1.0f);
	EXPECT_FLOAT_EQ(cropped.At(8, 5), 2.0f);
}

TEST(LandBrush, ReadsHeightsWithARegionInPlace)
{
	const auto land = FlatLand();
	const HeightRegion region {.rect = {.column = 5, .row = 5, .width = 1, .height = 1}, .heights = {30.0f}};
	EXPECT_FLOAT_EQ(HeightAtWith(land, region, 5.0f, 5.0f), 30.0f);
	EXPECT_FLOAT_EQ(HeightAtWith(land, region, 5.5f, 5.0f), 20.0f);
	EXPECT_FLOAT_EQ(HeightAtWith(land, region, 8.0f, 8.0f), 10.0f);
	EXPECT_FLOAT_EQ(HeightAtWith(land, region, -50.0f, 8.0f), 10.0f);
}

TEST(StrokeRecorder, KeepsOnlyTheChangedSamples)
{
	auto land = FlatLand(10.0f, 200);
	const auto original = land;
	StrokeRecorder stroke;
	stroke.Begin(land);
	const Brush raise {.mode = BrushMode::Raise, .radius = 5.0f, .strength = 0.5f, .falloff = 0.5f};
	// Three dabs along a line that crosses the edge of a tile.
	for (const float x : {60.0f, 64.0f, 70.0f})
	{
		stroke.Save(land, BrushRect(land, x, 100.0f, raise.radius));
		ApplyBrush(land, raise, x, 100.0f, 0.05f);
	}
	auto change = stroke.Finish(land);
	ASSERT_TRUE(change.has_value());
	EXPECT_FALSE(stroke.Active());
	// The brush changes the samples nearer than its radius: columns 56 to 74 and rows 96 to 104.
	EXPECT_EQ(change->after.rect, (GridRect {.column = 56, .row = 96, .width = 19, .height = 9}));
	EXPECT_EQ(change->before.rect, change->after.rect);
	EXPECT_TRUE(std::ranges::all_of(change->before.heights, [](float height) { return height == 10.0f; }));

	// The before region gives the land back, and the after region gives the stroke again.
	land.Write(change->before);
	EXPECT_TRUE(std::ranges::equal(land.Heights(), original.Heights()));
	land.Write(change->after);
	EXPECT_GT(land.Sample(64, 100), 10.0f);
}

TEST(StrokeRecorder, GivesTheLandBeforeTheStroke)
{
	auto land = FlatLand(10.0f, 200);
	StrokeRecorder stroke;
	EXPECT_FLOAT_EQ(stroke.HeightAtStart(land, 64.0f, 100.0f), 10.0f);
	stroke.Begin(land);
	const Brush raise {.mode = BrushMode::Raise, .radius = 5.0f, .strength = 1.0f, .falloff = 0.0f};
	for (int dab = 0; dab < 5; ++dab)
	{
		stroke.Save(land, BrushRect(land, 64.0f, 100.0f, raise.radius));
		ApplyBrush(land, raise, 64.0f, 100.0f, 0.1f);
	}
	ASSERT_GT(land.HeightAt(64.0f, 100.0f), 15.0f);
	EXPECT_FLOAT_EQ(stroke.HeightAtStart(land, 64.0f, 100.0f), 10.0f);
	EXPECT_FLOAT_EQ(stroke.HeightAtStart(land, 63.5f, 99.5f), 10.0f);
	EXPECT_FLOAT_EQ(stroke.HeightAtStart(land, 150.0f, 150.0f), 10.0f);
	ASSERT_TRUE(stroke.Finish(land).has_value());
	// After the stroke, the result is the land now.
	EXPECT_GT(stroke.HeightAtStart(land, 64.0f, 100.0f), 15.0f);
}

TEST(StrokeRecorder, GivesNothingForNoChange)
{
	auto land = FlatLand();
	StrokeRecorder stroke;
	EXPECT_FALSE(stroke.Finish(land).has_value());
	stroke.Begin(land);
	stroke.Save(land, BrushRect(land, 16.0f, 16.0f, 3.0f));
	EXPECT_FALSE(stroke.Finish(land).has_value());
	// A brush that flattens to the height of a flat land changes nothing.
	stroke.Begin(land);
	const Brush flatten {.mode = BrushMode::Flatten, .radius = 3.0f, .strength = 1.0f, .targetHeight = 10.0f};
	stroke.Save(land, BrushRect(land, 16.0f, 16.0f, 3.0f));
	ApplyBrush(land, flatten, 16.0f, 16.0f, 0.1f);
	EXPECT_FALSE(stroke.Finish(land).has_value());
}

TEST(PatchData, FollowsTheLayoutOfUnity)
{
	// A 5 x 5 land with 1 level: four patches of 2 x 2 cells, then one patch for the whole land.
	std::vector<int16_t> heights(25, 0);
	heights[1 * 5 + 1] = 100; // Column 1, row 1: not a corner of level 1.
	heights[0 * 5 + 3] = 50;  // Column 3, row 0: in the patch x = 1, y = 0.
	heights[3 * 5 + 0] = 70;  // Column 0, row 3: in the patch x = 0, y = 1.
	const auto data = ComputePatchData(heights, 5, 1);
	ASSERT_TRUE(data) << data.GetError().message;
	ASSERT_EQ(data->errors.size(), 5u);
	ASSERT_EQ(data->bounds.size(), 10u);
	for (size_t i = 0; i < 4; ++i)
	{
		EXPECT_EQ(data->errors[i], 0.0f);
	}
	EXPECT_EQ(data->bounds[0 * 2 + 1], 100.0f / 32766.0f);
	EXPECT_EQ(data->bounds[1 * 2 + 1], 50.0f / 32766.0f);
	EXPECT_EQ(data->bounds[2 * 2 + 1], 70.0f / 32766.0f);
	EXPECT_EQ(data->bounds[3 * 2 + 1], 0.0f);
	EXPECT_EQ(data->bounds[4 * 2 + 1], 100.0f / 32766.0f);
	// The corners of level 1 are the even samples, which are 0; the largest difference is the 100 at (1, 1).
	EXPECT_EQ(data->errors[4], 100.0f / 32766.0f);

	EXPECT_FALSE(ComputePatchData(heights, 5, 3));
	EXPECT_FALSE(ComputePatchData(std::vector<int16_t>(24), 5, 1));
}

TEST(PatchData, InterpolatesBetweenTheCornersOfALevel)
{
	// A slope along x is linear, so each level gives the same land and no difference.
	const auto data = ComputePatchData(SlopeHeights(), 9, 2);
	ASSERT_TRUE(data);
	EXPECT_TRUE(std::ranges::all_of(data->errors, [](float error) { return error == 0.0f; }));
	EXPECT_EQ(data->bounds.back(), 180.0f / 32766.0f);
}

TEST(TerrainWrite, ConvertsMetresToSamples)
{
	const Heightfield land(2, {0.0f, 0.0f}, {1.0f, 1.0f}, {5.0f, 15.0f, 4.0f, 99999.0f});
	// A scale of 327.66 m gives 100 samples for each metre. The base height is 5 m.
	const auto samples = ToSamples(land, 327.66f, 5.0f);
	EXPECT_EQ(samples, (std::vector<int16_t> {0, 1000, 0, 32766}));
}

TEST(TerrainWrite, KeepsTheBytesForTheSameHeights)
{
	const auto heights = SlopeHeights();
	const auto object = MakeTerrainData(heights, 9, 2, {{.x = 0.5f, .y = 0.1f, .z = 0.5f}});
	ASSERT_TRUE(ReadTerrainData(object));
	TerrainWriteReport report;
	const auto copy = WriteTerrainHeights(object, heights, &report);
	ASSERT_TRUE(copy) << copy.GetError().message;
	EXPECT_EQ(*copy, object);
	EXPECT_EQ(report.changedSamples, 0u);
	EXPECT_FALSE(WriteTerrainHeights(object, std::vector<int16_t>(80)));
}

TEST(TerrainWrite, WritesHeightsPatchesAndTrees)
{
	const auto heights = SlopeHeights();
	// One tree on the changed land, 0.01 of the height scale over it, and one tree far from the change.
	const float landAtTree = 140.0f / 32766.0f;
	const auto object =
	    MakeTerrainData(heights, 9, 2, {{.x = 0.5f, .y = landAtTree + 0.01f, .z = 0.5f}, {.x = 0.0f, .y = 0.5f, .z = 1.0f}});
	auto edited = heights;
	edited[4 * 9 + 4] = 1140; // The centre sample, under the first tree.
	TerrainWriteReport report;
	const auto copy = WriteTerrainHeights(object, edited, &report);
	ASSERT_TRUE(copy) << copy.GetError().message;
	ASSERT_EQ(copy->size(), object.size());
	EXPECT_EQ(report.changedSamples, 1u);
	EXPECT_EQ(report.changed, (GridRect {.column = 4, .row = 4, .width = 1, .height = 1}));
	EXPECT_EQ(report.movedTrees, 1u);

	auto terrain = ReadTerrainData(*copy);
	ASSERT_TRUE(terrain) << terrain.GetError().message;
	EXPECT_EQ(terrain->heights, edited);
	const auto expected = ComputePatchData(edited, 9, 2);
	ASSERT_TRUE(expected);
	EXPECT_EQ(terrain->patchErrors, expected->errors);
	EXPECT_EQ(terrain->patchBounds, expected->bounds);
	EXPECT_NEAR(terrain->trees[0].position[1], 1140.0f / 32766.0f + 0.01f, 1e-6f);
	EXPECT_EQ(terrain->trees[1].position[1], 0.5f);

	// The bytes before the trees do not change.
	const auto original = ReadTerrainData(object);
	ASSERT_TRUE(original);
	EXPECT_TRUE(
	    std::equal(object.begin(), object.begin() + static_cast<std::ptrdiff_t>(original->layout.trees), copy->begin()));
}

TEST(TerrainWrite, CalculatesThePatchDataOfTheGame)
{
	// The TerrainData "MoATerrain" of the game, extracted with moa_bundletool. The test does not run without it.
	const std::filesystem::path path = moa::test::ExtractedFolder() / "MoATerrain.TerrainData.bin";
	if (!std::filesystem::exists(path))
	{
		GTEST_SKIP() << "no extracted TerrainData at " << path.string();
	}
	std::ifstream file(path, std::ios::binary);
	std::vector<std::byte> object(std::filesystem::file_size(path));
	file.read(reinterpret_cast<char*>(object.data()), static_cast<std::streamsize>(object.size()));
	const auto terrain = ReadTerrainData(object);
	ASSERT_TRUE(terrain) << terrain.GetError().message;
	const auto data = ComputePatchData(terrain->heights, terrain->resolution, terrain->levels);
	ASSERT_TRUE(data) << data.GetError().message;
	// Unity keeps the patch data that it calculated; the calculation here gives the same bits.
	EXPECT_EQ(data->errors, terrain->patchErrors);
	EXPECT_EQ(data->bounds, terrain->patchBounds);
	// The same heights give the same bytes.
	const auto copy = WriteTerrainHeights(object, terrain->heights);
	ASSERT_TRUE(copy);
	EXPECT_EQ(*copy, object);
}
