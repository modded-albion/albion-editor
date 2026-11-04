/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>

#include <algorithm>
#include <array>
#include <limits>
#include <random>
#include <vector>

#include <gtest/gtest.h>
#include <moa/terrain/LandMaps.h>
#include <moa/terrain/SceneTrees.h>

using namespace moa::terrain;

namespace
{
/// A height scale that makes one sample one centimetre.
constexpr float k_Scale = 327.66f;

[[nodiscard]] int16_t Metres(float metres)
{
	return static_cast<int16_t>(metres * 100.0f);
}

/// A land of `cells` x `cells` cells, with one more sample on each side, at one height.
[[nodiscard]] std::vector<int16_t> FlatLand(int32_t cells, float metres)
{
	const int32_t resolution = cells * k_SamplesPerCell + 1;
	return std::vector<int16_t>(static_cast<size_t>(resolution) * static_cast<size_t>(resolution), Metres(metres));
}

void Fill(std::vector<int16_t>& land, int32_t resolution, int32_t column, int32_t row, int32_t width, int32_t height,
          float metres)
{
	for (int32_t y = row; y < row + height; ++y)
	{
		for (int32_t x = column; x < column + width; ++x)
		{
			land[static_cast<size_t>(y) * static_cast<size_t>(resolution) + static_cast<size_t>(x)] = Metres(metres);
		}
	}
}

/// The coast map rule, with a search over all samples.
[[nodiscard]] std::vector<uint8_t> CoastByHand(const std::vector<int16_t>& land, int32_t resolution, int32_t cells)
{
	const int32_t side = cells * k_SamplesPerCell;
	const auto sea = [&](int32_t x, int32_t y) {
		return SampleMetres(land[static_cast<size_t>(y) * static_cast<size_t>(resolution) + static_cast<size_t>(x)], k_Scale) <=
		       k_SeaLevel;
	};
	std::vector<uint8_t> map;
	for (int32_t row = 0; row < cells; ++row)
	{
		for (int32_t column = 0; column < cells; ++column)
		{
			const int32_t x0 = column * k_SamplesPerCell + 2;
			const int32_t y0 = row * k_SamplesPerCell + 2;
			int32_t nearest = std::numeric_limits<uint16_t>::max();
			for (int32_t y = 0; y < side; ++y)
			{
				for (int32_t x = 0; x < side; ++x)
				{
					if (sea(x, y) != sea(x0, y0))
					{
						nearest = std::min(nearest, std::abs(x - x0) + std::abs(y - y0));
					}
				}
			}
			map.push_back(static_cast<uint8_t>(std::min<int32_t>((nearest + 1) / 4 + 1, k_CoastLimit)));
		}
	}
	return map;
}

/// A BC1 texture of one grey value, with all its mip levels.
[[nodiscard]] std::vector<std::byte> FlatFloor(int32_t size, int32_t mipCount, uint8_t value)
{
	std::array<uint8_t, 16> values {};
	values.fill(value);
	const auto block = EncodeBc1Grey(values);
	std::vector<std::byte> mips;
	for (int32_t level = 0; level < mipCount; ++level)
	{
		const int32_t blocks = std::max(1, ((size >> level) + 3) / 4);
		for (int32_t i = 0; i < blocks * blocks; ++i)
		{
			mips.insert(mips.end(), block.begin(), block.end());
		}
	}
	return mips;
}

[[nodiscard]] uint8_t FloorAt(const std::vector<std::byte>& mips, int32_t size, int32_t column, int32_t row)
{
	const auto offset = static_cast<size_t>((row / 4) * (size / 4) + column / 4) * 8;
	const auto values = DecodeBc1Red(std::span<const std::byte, 8>(mips.data() + offset, 8));
	return values[static_cast<size_t>((row % 4) * 4 + column % 4)];
}
} // namespace

TEST(LandMaps, FindsTheChangedSamples)
{
	auto before = FlatLand(4, 100.0f);
	auto after = before;
	const int32_t resolution = 17;
	EXPECT_TRUE(ChangedSamples({.before = before, .after = after, .resolution = resolution, .heightScale = k_Scale}).Empty());
	Fill(after, resolution, 3, 5, 2, 4, 101.0f);
	const auto rect = ChangedSamples({.before = before, .after = after, .resolution = resolution, .heightScale = k_Scale});
	EXPECT_EQ(rect, (GridRect {.column = 3, .row = 5, .width = 2, .height = 4}));
}

TEST(LandMaps, CoastMapGivesTheDistanceAlongRowsAndColumns)
{
	const int32_t cells = 8;
	const int32_t resolution = cells * k_SamplesPerCell + 1;
	std::mt19937 random(7);
	std::uniform_real_distribution<float> height(85.0f, 95.0f);
	std::vector<int16_t> land;
	for (int32_t i = 0; i < resolution * resolution; ++i)
	{
		land.push_back(Metres(height(random)));
	}
	auto map = ComputeCoastMap(land, resolution, k_Scale, cells);
	ASSERT_TRUE(map) << map.GetError().message;
	EXPECT_EQ(*map, CoastByHand(land, resolution, cells));

	// An island in the sea: the distance grows from its coast, on both sides.
	auto island = FlatLand(cells, 50.0f);
	Fill(island, resolution, 12, 12, 8, 8, 120.0f);
	map = ComputeCoastMap(island, resolution, k_Scale, cells);
	ASSERT_TRUE(map);
	EXPECT_EQ(*map, CoastByHand(island, resolution, cells));
	EXPECT_EQ((*map)[3 * cells + 3], 2);
	EXPECT_EQ((*map)[0], 6);

	// A land with no coast has the largest distance everywhere.
	map = ComputeCoastMap(FlatLand(cells, 50.0f), resolution, k_Scale, cells);
	ASSERT_TRUE(map);
	EXPECT_TRUE(std::ranges::all_of(*map, [](uint8_t value) { return value == k_CoastLimit; }));
	EXPECT_FALSE(ComputeCoastMap(land, resolution, k_Scale, cells + 1));
}

TEST(LandMaps, CoastMapChangesOnlyWhereTheCoastMoved)
{
	const int32_t cells = 16;
	const int32_t resolution = cells * k_SamplesPerCell + 1;
	auto before = FlatLand(cells, 50.0f);
	Fill(before, resolution, 8, 8, 20, 20, 120.0f);
	// The map of the game is not the calculated map: it comes from an older land.
	std::vector<uint8_t> coast(static_cast<size_t>(cells * cells), 77);

	auto inland = before;
	Fill(inland, resolution, 14, 14, 6, 6, 150.0f);
	auto same = UpdateCoastMap(coast, {.before = before, .after = inland, .resolution = resolution, .heightScale = k_Scale});
	ASSERT_TRUE(same) << same.GetError().message;
	EXPECT_EQ(same->changedCells, 0u);
	EXPECT_TRUE(std::ranges::all_of(coast, [](uint8_t value) { return value == 77; }));

	auto after = before;
	Fill(after, resolution, 40, 40, 12, 12, 120.0f);
	auto change = UpdateCoastMap(coast, {.before = before, .after = after, .resolution = resolution, .heightScale = k_Scale});
	ASSERT_TRUE(change) << change.GetError().message;
	EXPECT_GT(change->changedCells, 0u);
	const auto calculated = ComputeCoastMap(after, resolution, k_Scale, cells);
	ASSERT_TRUE(calculated);
	const auto old = ComputeCoastMap(before, resolution, k_Scale, cells);
	ASSERT_TRUE(old);
	for (int32_t row = 0; row < cells; ++row)
	{
		for (int32_t column = 0; column < cells; ++column)
		{
			const auto index = static_cast<size_t>(row * cells + column);
			const bool edge = row == 0 || column == 0 || row == cells - 1 || column == cells - 1;
			const bool moved = (*old)[index] != (*calculated)[index];
			EXPECT_EQ(coast[index], moved && !edge ? (*calculated)[index] : 77) << column << ", " << row;
		}
	}
}

TEST(LandMaps, Bc1KeepsGreyValues)
{
	std::array<uint8_t, 16> flat {};
	flat.fill(99);
	const auto flatBlock = EncodeBc1Grey(flat);
	EXPECT_EQ(DecodeBc1Red(flatBlock), DecodeBc1Red(EncodeBc1Grey(DecodeBc1Red(flatBlock))));
	for (const auto value : DecodeBc1Red(flatBlock))
	{
		EXPECT_NEAR(value, 99, 4);
	}

	std::array<uint8_t, 16> ramp {};
	for (size_t i = 0; i < ramp.size(); ++i)
	{
		ramp[i] = static_cast<uint8_t>(60 + 3 * i);
	}
	const auto decoded = DecodeBc1Red(EncodeBc1Grey(ramp));
	for (size_t i = 0; i < ramp.size(); ++i)
	{
		EXPECT_NEAR(decoded[i], ramp[i], 8) << i;
	}

	// A block of the camera floor of the game: both end colours have the red value 49.
	const std::array<std::byte, 8> game {std::byte {0x86}, std::byte {0x31}, std::byte {0x66}, std::byte {0x31},
	                                     std::byte {0xff}, std::byte {0xff}, std::byte {0xff}, std::byte {0xff}};
	const auto values = DecodeBc1Red(game);
	EXPECT_TRUE(std::ranges::all_of(values, [](uint8_t value) { return value == 49; }));
}

TEST(LandMaps, CameraFloorFollowsTheChangeOfTheLand)
{
	const int32_t size = 64;
	const int32_t mipCount = 7;
	const int32_t resolution = size * k_SamplesPerCell + 1;
	const auto before = FlatLand(size, 100.0f);
	auto floor = FlatFloor(size, mipCount, 120);
	const auto original = floor;

	auto same = UpdateCameraFloor(floor, size, mipCount,
	                              {.before = before, .after = before, .resolution = resolution, .heightScale = k_Scale});
	ASSERT_TRUE(same) << same.GetError().message;
	EXPECT_EQ(same->changedCells, 0u);
	EXPECT_EQ(floor, original);

	auto after = before;
	Fill(after, resolution, 96, 96, 64, 64, 140.0f);
	const LandSamples land {.before = before, .after = after, .resolution = resolution, .heightScale = k_Scale};
	auto change = UpdateCameraFloor(floor, size, mipCount, land);
	ASSERT_TRUE(change) << change.GetError().message;
	EXPECT_GT(change->changedCells, 0u);
	const int base = FloorAt(original, size, 0, 0);
	EXPECT_GT(FloorAt(floor, size, 31, 31), base + 5);
	EXPECT_LT(FloorAt(floor, size, 31, 31), base + 40);
	// Far from the change, the blocks keep their bytes.
	EXPECT_EQ(FloorAt(floor, size, 0, 0), base);
	EXPECT_TRUE(std::equal(floor.begin(), floor.begin() + 8, original.begin()));
	// The smaller mip levels also show the change.
	EXPECT_NE(std::vector<std::byte>(floor.end() - 8, floor.end()), std::vector<std::byte>(original.end() - 8, original.end()));

	// A floor with the wrong size gives an error.
	std::vector<std::byte> small(16);
	EXPECT_FALSE(UpdateCameraFloor(small, size, mipCount, land));
}

TEST(LandMaps, InterpolatesTheChangeOfTheLand)
{
	const int32_t resolution = 9;
	const auto before = FlatLand(2, 100.0f);
	auto after = before;
	Fill(after, resolution, 4, 0, 5, 9, 102.0f);
	const LandSamples land {.before = before, .after = after, .resolution = resolution, .heightScale = k_Scale};
	EXPECT_NEAR(LandChangeAt(land, 1.0f, 2.0f), 0.0f, 1.0e-4f);
	EXPECT_NEAR(LandChangeAt(land, 3.5f, 2.0f), 1.0f, 1.0e-3f);
	EXPECT_NEAR(LandChangeAt(land, 6.0f, 8.0f), 2.0f, 1.0e-3f);
	EXPECT_NEAR(LandChangeAt(land, 20.0f, 20.0f), 2.0f, 1.0e-3f);
}

namespace
{
[[nodiscard]] SceneTransform MakeTransform(int64_t pathId, std::string name, std::array<float, 3> position, int64_t parent = 0)
{
	SceneTransform transform {.pathId = pathId, .name = std::move(name), .transform = {}};
	transform.transform.position = position;
	transform.transform.parent = {.fileId = 0, .pathId = parent};
	return transform;
}

void Append(std::vector<std::byte>& bytes, const void* data, size_t size)
{
	const auto* first = static_cast<const std::byte*>(data);
	bytes.insert(bytes.end(), first, first + size);
}
} // namespace

TEST(SceneTrees, MovesTreesByTheChangeOfTheLand)
{
	std::vector<SceneTransform> transforms {
	    MakeTransform(1, "Cell_2_0", {-567.0f, 0.0f, -285.0f}),
	    MakeTransform(2, "TreeHolder1328", {21.0f, 118.0f, 64.0f}, 1),
	    MakeTransform(3, "TreeHolder1395", {300.0f, 115.0f, 64.0f}, 1),
	    MakeTransform(4, "Rock", {21.0f, 118.0f, 64.0f}, 1),
	    MakeTransform(5, "Turned", {0.0f, 0.0f, 0.0f}),
	    MakeTransform(6, "TreeHolder7", {21.0f, 118.0f, 64.0f}, 5),
	    MakeTransform(7, "TreeHolder", {21.0f, 118.0f, 64.0f}, 1),
	    MakeTransform(8, "TreeHolderBox", {21.0f, 118.0f, 64.0f}, 1),
	};
	transforms[4].transform.rotation = {0.0f, 0.7071f, 0.0f, 0.7071f};
	// The land changes by 2 m only near the world position (-546, -221).
	const auto change = [](float x, float z) {
		return std::abs(x + 546.0f) < 1.0f && std::abs(z + 221.0f) < 1.0f ? 2.0f : 0.0f;
	};
	const auto result = MoveTransformsOnLand(transforms, "TreeHolder", change);
	EXPECT_EQ(result.matched, 3u);
	EXPECT_EQ(result.skipped, 1u);
	ASSERT_EQ(result.moves.size(), 1u);
	EXPECT_EQ(result.moves[0].pathId, 2);
	EXPECT_FLOAT_EQ(result.moves[0].after, 120.0f);
}

TEST(SceneTrees, WritesTheHeightOfATransform)
{
	std::vector<std::byte> data;
	const int32_t fileId = 0;
	const int64_t gameObject = 42;
	const std::array<float, 10> values {0.0f, 0.0f, 0.0f, 1.0f, 5.0f, 118.0f, 7.0f, 1.0f, 1.0f, 1.0f};
	const int32_t children = 0;
	const int64_t parent = 9;
	Append(data, &fileId, 4);
	Append(data, &gameObject, 8);
	Append(data, values.data(), sizeof(values));
	Append(data, &children, 4);
	Append(data, &fileId, 4);
	Append(data, &parent, 8);
	auto written = SetTransformHeight(data, 120.5f);
	ASSERT_TRUE(written) << written.GetError().message;
	auto transform = moa::unityfs::ReadTransform(*written);
	ASSERT_TRUE(transform);
	EXPECT_EQ(transform->position, (std::array<float, 3> {5.0f, 120.5f, 7.0f}));
	EXPECT_EQ(transform->parent.pathId, 9);
	EXPECT_FALSE(SetTransformHeight(std::span(data).first(20), 1.0f));
}
