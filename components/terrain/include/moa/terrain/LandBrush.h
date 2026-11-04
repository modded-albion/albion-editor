/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstdint>

#include <array>
#include <optional>
#include <unordered_map>
#include <vector>

#include "GridRect.h"
#include "Heightfield.h"

namespace moa::terrain
{

/// What a brush does to the land under it.
enum class BrushMode : uint8_t
{
	Raise,   ///< Move the land up.
	Lower,   ///< Move the land down.
	Flatten, ///< Move the land to the target height.
	Smooth,  ///< Move the land to the mean height of the land around each sample.
};

/// The highest speed of the raise and lower brushes, in metres each second, at full strength.
constexpr float k_BrushMetresPerSecond = 20.0f;
/// The part of the distance to the target that the flatten and smooth brushes go in one second, at full strength, is
/// 1 - exp(-rate). This value moves the land most of the way in a half second.
constexpr float k_BrushBlendRate = 6.0f;
/// The longest time step that one application of a brush uses, so that a slow frame does not make a large change.
constexpr float k_BrushMaxSeconds = 0.1f;

/// The settings of a brush.
struct Brush
{
	BrushMode mode = BrushMode::Raise;
	float radius = 10.0f;  ///< Metres.
	float strength = 0.5f; ///< From 0 to 1.
	/// The part of the radius, from the edge in, where the effect becomes less. 0: a hard edge. 1: the effect becomes
	/// less from the centre to the edge.
	float falloff = 0.5f;
	float targetHeight = 0.0f; ///< The height in metres for the flatten brush.
	/// The lowest and the highest height in metres that the land can have.
	std::array<float, 2> limits {0.0f, 1.0e6f};
};

/// Return the weight of a brush at a distance from its centre: 1 in the part without falloff, 0 at the radius and
/// out of it, and a smooth curve between.
[[nodiscard]] float BrushWeight(float distance, float radius, float falloff);

/// Return the samples of the land that a brush at the world position (x, z) can change. The result is empty when the
/// brush is not on the land.
[[nodiscard]] GridRect BrushRect(const Heightfield& field, float x, float z, float radius);

/// Change the land under a brush at the world position (x, z) for a time step in seconds. Return the samples that the
/// brush can change, which is the rectangle of `BrushRect`.
GridRect ApplyBrush(Heightfield& field, const Brush& brush, float x, float z, float seconds);

/// The heights of a rectangle before and after a change.
struct HeightChange
{
	HeightRegion before;
	HeightRegion after;
};

/// Return the smallest rectangle that holds all the samples where the two regions are different. The two regions
/// must have the same rectangle. The result is empty when the regions are equal.
[[nodiscard]] GridRect ChangedRect(const HeightRegion& before, const HeightRegion& after);

/// Return the part of a region in a rectangle. The rectangle must be in the region.
[[nodiscard]] HeightRegion Crop(const HeightRegion& region, const GridRect& rect);

/// Return the height at a world position (x, z) with bilinear interpolation, as `Heightfield::HeightAt` does, but with
/// the heights of the region in place of the heights of the land where the region has samples.
[[nodiscard]] float HeightAtWith(const Heightfield& field, const HeightRegion& region, float x, float z);

/// Keep the heights of the land before the first change of a stroke, in tiles, so that a stroke of a brush gives one
/// change with only the samples that it changed. Save each rectangle before the brush changes it.
class StrokeRecorder
{
public:
	/// Start a new stroke on a land. This removes the tiles of the last stroke.
	void Begin(const Heightfield& field);

	/// Keep the heights of the tiles of a rectangle that the stroke did not change yet.
	void Save(const Heightfield& field, const GridRect& rect);

	[[nodiscard]] bool Active() const { return _active; }

	/// Return the height at a world position (x, z) of the land before the stroke, with bilinear interpolation. With no
	/// stroke, the result is the height of the land now. A brush that finds its point on this land does not move
	/// towards the camera while it raises the land.
	[[nodiscard]] float HeightAtStart(const Heightfield& field, float x, float z) const;

	/// End the stroke. Return the heights before and after the stroke, in the smallest rectangle that holds all the
	/// changed samples, or no value when the stroke changed nothing.
	[[nodiscard]] std::optional<HeightChange> Finish(const Heightfield& field);

	/// The side of a tile in samples.
	static constexpr int32_t k_TileSize = 64;

private:
	bool _active = false;
	int32_t _tilesPerSide = 0;
	GridRect _saved;
	std::unordered_map<int32_t, HeightRegion> _tiles;
};

} // namespace moa::terrain
