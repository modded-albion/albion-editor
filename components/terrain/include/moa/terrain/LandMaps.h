/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <array>
#include <span>
#include <vector>

#include <moa/common/Result.h>

#include "GridRect.h"

namespace moa::terrain
{

// The game keeps two maps of 1024 x 1024 cells that it made from the land: the coast map (the distance to the coast)
// and the camera floor (the lowest height of the camera). A cell is one metre: it holds 4 x 4 height samples. The
// functions below change these maps where the land changed, and keep all other cells as they are.

/// The sea level of the game in metres. Land at this height or lower is sea.
constexpr float k_SeaLevel = 90.0f;
/// The cells on each side of the coast map and of the camera floor.
constexpr int32_t k_LandMapSize = 1024;
/// The height samples on each side of a cell.
constexpr int32_t k_SamplesPerCell = 4;
/// The largest distance in the coast map. The cells on the edge of the map keep their value.
constexpr uint8_t k_CoastLimit = 253;
/// The standard deviation, in cells, of the blur that spreads a change of the land into the camera floor.
constexpr float k_CameraFloorBlur = 8.0f;

/// The heights of a land before and after an edit, as samples of the TerrainData.
struct LandSamples
{
	std::span<const int16_t> before;
	std::span<const int16_t> after;
	int32_t resolution = 0;   ///< The samples on each side.
	float heightScale = 0.0f; ///< The height of the largest sample in metres.
};

/// The cells of a map that an update changed.
struct LandMapChange
{
	size_t changedCells = 0;
	GridRect changed; ///< The smallest rectangle of cells that holds the changed cells.
};

/// Return the height of a sample in metres, as the game calculates it.
[[nodiscard]] float SampleMetres(int16_t sample, float heightScale);

/// Return the smallest rectangle that holds the samples that are different in the two lands. The result is empty
/// when the lands are equal or have different sizes.
[[nodiscard]] GridRect ChangedSamples(const LandSamples& land);

/// Calculate the coast map of a land: for each cell, 1 plus a quarter of the distance in samples from the middle of
/// the cell to the nearest sample on the other side of the coast. The distance goes along the rows and the columns.
/// The values go from 1 to `k_CoastLimit`. The map has `cells` x `cells` values; the resolution must be
/// `cells * k_SamplesPerCell` or more. The game uses `k_LandMapSize` cells.
[[nodiscard]] Result<std::vector<uint8_t>> ComputeCoastMap(std::span<const int16_t> samples, int32_t resolution,
                                                           float heightScale, int32_t cells);

/// Change the coast map of the game where the edit of the land changed the calculated coast distance. Each such cell
/// gets the calculated value for the new land. The other cells and the cells on the edge of the map do not change.
/// The map must be square.
[[nodiscard]] Result<LandMapChange> UpdateCoastMap(std::span<uint8_t> coast, const LandSamples& land);

/// Decode the red values of the 16 pixels of a BC1 (DXT1) block, row by row.
[[nodiscard]] std::array<uint8_t, 16> DecodeBc1Red(std::span<const std::byte, 8> block);

/// Encode 16 grey values (row by row) as a BC1 (DXT1) block. The encoder finds the two end colours that give the
/// smallest error in the red values.
[[nodiscard]] std::array<std::byte, 8> EncodeBc1Grey(const std::array<uint8_t, 16>& values);

/// Change the camera floor of the game: a square BC1 texture of `size` pixels on each side (`k_LandMapSize` in the
/// game), with `mipCount` mip levels. The red value of a pixel is the floor height in metres. The function adds the change of
/// the mean land height of each cell, blurred with `k_CameraFloorBlur`, to the floor. It encodes again only the blocks that
/// hold a changed pixel, on each mip level.
[[nodiscard]] Result<LandMapChange> UpdateCameraFloor(std::span<std::byte> mips, int32_t size, int32_t mipCount,
                                                      const LandSamples& land);

/// Return the change of the land height in metres at a grid position (column, row) of the samples, with bilinear
/// interpolation.
[[nodiscard]] float LandChangeAt(const LandSamples& land, float column, float row);

} // namespace moa::terrain
