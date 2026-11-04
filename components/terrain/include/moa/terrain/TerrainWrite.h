/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <span>
#include <vector>

#include <moa/common/Result.h>

#include "GridRect.h"
#include "Heightfield.h"

namespace moa::terrain
{

/// The data of the patches of the levels of detail that Unity keeps in a TerrainData. Each level has a square of
/// patches: level 0 has the smallest patches, and the last level has one patch for the whole land. The patches of a
/// level follow the patches of the lower levels, row by row; a row has one z.
struct PatchData
{
	/// For each patch, the largest difference between the samples and the land that the corners of the level give,
	/// as a part of the height scale. Level 0 has no difference.
	std::vector<float> errors;
	/// For each patch, the lowest and then the highest sample, as parts of the height scale.
	std::vector<float> bounds;
};

/// Calculate the patch data of a land as Unity does. The resolution less one must be the patch size times
/// `2 ^ levels`, and the patch size must be one or more cells.
[[nodiscard]] Result<PatchData> ComputePatchData(std::span<const int16_t> heights, int32_t resolution, int32_t levels);

/// Return the height samples of a land: the heights less the base height, as parts of the height scale times 32766,
/// rounded and kept in the range 0 to 32766.
[[nodiscard]] std::vector<int16_t> ToSamples(const Heightfield& field, float heightScale, float baseHeight);

/// What a write of heights changed.
struct TerrainWriteReport
{
	size_t changedSamples = 0;
	GridRect changed; ///< The smallest rectangle that holds the changed samples.
	size_t movedTrees = 0;
};

/// Make a copy of the data of a TerrainData object with new heights. The copy has the same size. The writer also:
///
/// - calculates the patch data again from the new heights;
/// - moves each tree up or down by the change of the land under it, so that the tree stays on the land.
///
/// The count of heights must be the count in the object. With the same heights, the copy has the same bytes.
[[nodiscard]] Result<std::vector<std::byte>>
WriteTerrainHeights(std::span<const std::byte> object, std::span<const int16_t> heights, TerrainWriteReport* report = nullptr);

} // namespace moa::terrain
