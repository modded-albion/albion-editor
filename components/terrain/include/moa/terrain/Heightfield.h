/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <array>
#include <span>
#include <vector>

#include "GridRect.h"
#include "TerrainData.h"

namespace moa::terrain
{

/// The largest value of a height sample. Unity divides a sample by this value to get a part of the height scale.
constexpr float k_MaxHeightSample = 32766.0f;

/// The heights of the land in metres, on a square grid in the world. The y axis points up. The grid starts at the
/// origin (the lowest x and z), and its rows go along z.
class Heightfield
{
public:
	Heightfield() = default;

	/// Make the heights from heights in metres. The count of heights must be resolution * resolution.
	Heightfield(int32_t resolution, std::array<float, 2> origin, std::array<float, 2> spacing, std::vector<float> heights);

	/// Make the heights of a TerrainData at the world position of its Terrain: x and z of the grid origin, and the world
	/// height of the Terrain, which the heights add to.
	[[nodiscard]] static Heightfield FromTerrainData(const TerrainData& data, std::array<float, 2> origin,
	                                                 float baseHeight = 0.0f);

	[[nodiscard]] int32_t Resolution() const { return _resolution; }
	[[nodiscard]] std::array<float, 2> Origin() const { return _origin; }
	[[nodiscard]] std::array<float, 2> Spacing() const { return _spacing; }
	[[nodiscard]] std::array<float, 2> Size() const;
	[[nodiscard]] float MinHeight() const { return _minHeight; }
	[[nodiscard]] float MaxHeight() const { return _maxHeight; }
	[[nodiscard]] std::span<const float> Heights() const { return _heights; }
	[[nodiscard]] bool Empty() const { return _heights.empty(); }

	/// Return the grid position (column, row) of a world position (x, z). The values are not clamped.
	[[nodiscard]] std::array<float, 2> WorldToGrid(float x, float z) const;

	/// Return the world position (x, z) of a grid position (column, row).
	[[nodiscard]] std::array<float, 2> GridToWorld(float column, float row) const;

	/// Return true if the world position (x, z) is on the land.
	[[nodiscard]] bool Contains(float x, float z) const;

	/// Return the height of one sample. A sample outside the grid takes the nearest edge sample.
	[[nodiscard]] float Sample(int32_t column, int32_t row) const;

	/// Return the height at a world position (x, z), with bilinear interpolation between the four nearest samples. A
	/// position outside the land takes the height at the nearest edge.
	[[nodiscard]] float HeightAt(float x, float z) const;

	/// Return a copy with half the resolution in each direction (every second sample). The size of the land stays the
	/// same. A renderer uses it when the GPU cannot hold a texture of the full grid.
	[[nodiscard]] Heightfield Halved() const;

	/// Return the rectangle of all the samples.
	[[nodiscard]] GridRect Bounds() const { return {.column = 0, .row = 0, .width = _resolution, .height = _resolution}; }

	/// Return a copy of the heights in a rectangle. The part of the rectangle that is not on the grid is not in the
	/// copy.
	[[nodiscard]] HeightRegion Copy(const GridRect& rect) const;

	/// Put the heights of a region on the grid. The part of the region that is not on the grid has no effect. The
	/// lowest and highest heights get larger to hold the new heights; they do not get smaller.
	void Write(const HeightRegion& region);

private:
	int32_t _resolution = 0;
	std::array<float, 2> _origin {};
	std::array<float, 2> _spacing {1.0f, 1.0f};
	std::vector<float> _heights;
	float _minHeight = 0.0f;
	float _maxHeight = 0.0f;
};

} // namespace moa::terrain
