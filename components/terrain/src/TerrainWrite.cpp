/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/terrain/TerrainWrite.h"

#include <cmath>
#include <cstring>

#include <algorithm>
#include <limits>

#include "moa/terrain/TerrainData.h"

namespace moa::terrain
{

namespace
{
constexpr size_t k_TreeInstanceSize = 36;
constexpr int16_t k_MaxSample = 32766;

/// The shape of the patches of a land.
struct PatchGrid
{
	int32_t resolution = 0;
	int32_t levels = 0;
	int32_t patchCells = 0; ///< The side of a patch of level 0, in cells.

	/// The number of patches on one side at a level.
	[[nodiscard]] int32_t Side(int32_t level) const { return 1 << (levels - level); }

	/// The index of the first patch of a level.
	[[nodiscard]] size_t First(int32_t level) const
	{
		size_t first = 0;
		for (int32_t lower = 0; lower < level; ++lower)
		{
			first += static_cast<size_t>(Side(lower)) * static_cast<size_t>(Side(lower));
		}
		return first;
	}

	[[nodiscard]] size_t Count() const { return First(levels + 1); }

	/// The samples of a patch, with the samples on its edges.
	[[nodiscard]] GridRect Samples(int32_t level, int32_t x, int32_t y) const
	{
		const int32_t cells = patchCells << level;
		return {.column = x * cells, .row = y * cells, .width = cells + 1, .height = cells + 1};
	}
};

[[nodiscard]] Result<PatchGrid> MakePatchGrid(size_t heightCount, int32_t resolution, int32_t levels)
{
	if (resolution < 2 || levels < 0 || levels > 16 ||
	    static_cast<size_t>(resolution) * static_cast<size_t>(resolution) != heightCount)
	{
		return MakeError("the land has {} heights for the resolution {} and {} levels", heightCount, resolution, levels);
	}
	const int32_t patchCells = (resolution - 1) >> levels;
	if (patchCells < 1 || (patchCells << levels) != resolution - 1)
	{
		return MakeError("the resolution {} does not divide into patches of {} levels", resolution, levels);
	}
	return PatchGrid {.resolution = resolution, .levels = levels, .patchCells = patchCells};
}

[[nodiscard]] double SampleAt(std::span<const int16_t> heights, int32_t resolution, int32_t column, int32_t row)
{
	return static_cast<double>(
	    heights[static_cast<size_t>(row) * static_cast<size_t>(resolution) + static_cast<size_t>(column)]);
}

/// Return the largest difference between the samples of a patch and the land that the corners of its level give,
/// with bilinear interpolation between the corners. The value is in samples.
[[nodiscard]] double PatchError(std::span<const int16_t> heights, const PatchGrid& grid, int32_t level, const GridRect& patch)
{
	if (level == 0)
	{
		return 0.0;
	}
	const int32_t step = 1 << level;
	double largest = 0.0;
	for (int32_t row = patch.row; row < patch.EndRow(); ++row)
	{
		const int32_t row0 = row / step * step;
		const int32_t row1 = std::min(row0 + step, grid.resolution - 1);
		const double v = static_cast<double>(row - row0) / static_cast<double>(step);
		for (int32_t column = patch.column; column < patch.EndColumn(); ++column)
		{
			const int32_t column0 = column / step * step;
			const int32_t column1 = std::min(column0 + step, grid.resolution - 1);
			const double u = static_cast<double>(column - column0) / static_cast<double>(step);
			const double interpolated = SampleAt(heights, grid.resolution, column0, row0) * (1.0 - u) * (1.0 - v) +
			                            SampleAt(heights, grid.resolution, column1, row0) * u * (1.0 - v) +
			                            SampleAt(heights, grid.resolution, column0, row1) * (1.0 - u) * v +
			                            SampleAt(heights, grid.resolution, column1, row1) * u * v;
			largest = std::max(largest, std::abs(interpolated - SampleAt(heights, grid.resolution, column, row)));
		}
	}
	return largest;
}

/// Return the lowest and the highest sample of a patch.
[[nodiscard]] std::pair<int16_t, int16_t> PatchRange(std::span<const int16_t> heights, const PatchGrid& grid,
                                                     const GridRect& patch)
{
	int16_t low = std::numeric_limits<int16_t>::max();
	int16_t high = std::numeric_limits<int16_t>::min();
	for (int32_t row = patch.row; row < patch.EndRow(); ++row)
	{
		const auto first = heights.begin() + static_cast<std::ptrdiff_t>(row) * grid.resolution + patch.column;
		const auto [rowLow, rowHigh] = std::minmax_element(first, first + patch.width);
		low = std::min(low, *rowLow);
		high = std::max(high, *rowHigh);
	}
	return {low, high};
}

/// Unity keeps the patch data as floats: a value in samples, divided by the largest sample.
[[nodiscard]] float ToScale(double samples)
{
	return static_cast<float>(samples) / static_cast<float>(k_MaxSample);
}

/// Calculate the patch data of each patch whose samples touch a rectangle, and give it to a function.
template <typename Write>
void ForPatches(std::span<const int16_t> heights, const PatchGrid& grid, const GridRect& rect, Write&& write)
{
	for (int32_t level = 0; level <= grid.levels; ++level)
	{
		const int32_t side = grid.Side(level);
		const size_t first = grid.First(level);
		for (int32_t y = 0; y < side; ++y)
		{
			for (int32_t x = 0; x < side; ++x)
			{
				const auto patch = grid.Samples(level, x, y);
				if (Intersect(patch, rect).Empty())
				{
					continue;
				}
				const auto [low, high] = PatchRange(heights, grid, patch);
				write(first + static_cast<size_t>(y) * static_cast<size_t>(side) + static_cast<size_t>(x),
				      ToScale(PatchError(heights, grid, level, patch)), ToScale(low), ToScale(high));
			}
		}
	}
}

/// Return the height of the land at a normalised position (0 to 1 on x and z), as a part of the height scale.
[[nodiscard]] double NormalisedHeight(std::span<const int16_t> heights, int32_t resolution, float x, float z)
{
	const double last = static_cast<double>(resolution - 1);
	const double column = std::clamp(static_cast<double>(x) * last, 0.0, last);
	const double row = std::clamp(static_cast<double>(z) * last, 0.0, last);
	const auto column0 = std::min(static_cast<int32_t>(column), resolution - 2);
	const auto row0 = std::min(static_cast<int32_t>(row), resolution - 2);
	const double u = column - column0;
	const double v = row - row0;
	const double near0 =
	    SampleAt(heights, resolution, column0, row0) * (1.0 - u) + SampleAt(heights, resolution, column0 + 1, row0) * u;
	const double near1 =
	    SampleAt(heights, resolution, column0, row0 + 1) * (1.0 - u) + SampleAt(heights, resolution, column0 + 1, row0 + 1) * u;
	return (near0 * (1.0 - v) + near1 * v) / static_cast<double>(k_MaxSample);
}

template <typename T>
[[nodiscard]] T ReadAt(std::span<const std::byte> data, size_t position)
{
	T value {};
	std::memcpy(&value, data.data() + position, sizeof(T));
	return value;
}

template <typename T>
void WriteAt(std::span<std::byte> data, size_t position, T value)
{
	std::memcpy(data.data() + position, &value, sizeof(T));
}
} // namespace

Result<PatchData> ComputePatchData(std::span<const int16_t> heights, int32_t resolution, int32_t levels)
{
	auto grid = MakePatchGrid(heights.size(), resolution, levels);
	if (!grid)
	{
		return grid.GetError();
	}
	PatchData data;
	data.errors.resize(grid->Count());
	data.bounds.resize(grid->Count() * 2);
	ForPatches(heights, *grid, {.column = 0, .row = 0, .width = resolution, .height = resolution},
	           [&data](size_t index, float error, float low, float high) {
		           data.errors[index] = error;
		           data.bounds[index * 2] = low;
		           data.bounds[index * 2 + 1] = high;
	           });
	return data;
}

std::vector<int16_t> ToSamples(const Heightfield& field, float heightScale, float baseHeight)
{
	std::vector<int16_t> samples(field.Heights().size());
	const double perMetre = heightScale > 0.0f ? static_cast<double>(k_MaxSample) / static_cast<double>(heightScale) : 0.0;
	std::ranges::transform(field.Heights(), samples.begin(), [perMetre, baseHeight](float height) {
		const double sample = std::round((static_cast<double>(height) - static_cast<double>(baseHeight)) * perMetre);
		return static_cast<int16_t>(std::clamp(sample, 0.0, static_cast<double>(k_MaxSample)));
	});
	return samples;
}

Result<std::vector<std::byte>> WriteTerrainHeights(std::span<const std::byte> object, std::span<const int16_t> heights,
                                                   TerrainWriteReport* report)
{
	auto terrain = ReadTerrainData(object);
	if (!terrain)
	{
		return terrain.GetError();
	}
	if (heights.size() != terrain->heights.size())
	{
		return MakeError("the TerrainData has {} heights, not {}", terrain->heights.size(), heights.size());
	}
	auto grid = MakePatchGrid(heights.size(), terrain->resolution, terrain->levels);
	if (!grid)
	{
		return grid.GetError();
	}
	if (terrain->patchErrors.size() != grid->Count() || terrain->patchBounds.size() != grid->Count() * 2)
	{
		return MakeError("the TerrainData has {} patch errors and {} patch bounds for {} patches", terrain->patchErrors.size(),
		                 terrain->patchBounds.size(), grid->Count());
	}

	// Find the samples that change.
	const int32_t resolution = terrain->resolution;
	int32_t lowColumn = resolution;
	int32_t lowRow = resolution;
	int32_t highColumn = -1;
	int32_t highRow = -1;
	size_t changedSamples = 0;
	for (int32_t row = 0; row < resolution; ++row)
	{
		for (int32_t column = 0; column < resolution; ++column)
		{
			const auto index = static_cast<size_t>(row) * static_cast<size_t>(resolution) + static_cast<size_t>(column);
			if (heights[index] != terrain->heights[index])
			{
				++changedSamples;
				lowColumn = std::min(lowColumn, column);
				highColumn = std::max(highColumn, column);
				lowRow = std::min(lowRow, row);
				highRow = std::max(highRow, row);
			}
		}
	}
	std::vector<std::byte> copy(object.begin(), object.end());
	if (report != nullptr)
	{
		*report = {};
	}
	if (changedSamples == 0)
	{
		return copy;
	}
	const GridRect changed {
	    .column = lowColumn, .row = lowRow, .width = highColumn - lowColumn + 1, .height = highRow - lowRow + 1};

	std::memcpy(copy.data() + terrain->layout.heights, heights.data(), heights.size_bytes());
	ForPatches(heights, *grid, changed, [&](size_t index, float error, float low, float high) {
		WriteAt(std::span(copy), terrain->layout.patchErrors + index * 4, error);
		WriteAt(std::span(copy), terrain->layout.patchBounds + index * 8, low);
		WriteAt(std::span(copy), terrain->layout.patchBounds + index * 8 + 4, high);
	});

	// A tree keeps its distance to the land. Only the trees on changed land move.
	size_t movedTrees = 0;
	const float last = static_cast<float>(resolution - 1);
	for (size_t i = 0; i < terrain->trees.size(); ++i)
	{
		const auto& tree = terrain->trees[i];
		const float column = tree.position[0] * last;
		const float row = tree.position[2] * last;
		if (column < static_cast<float>(changed.column) - 1.0f || column > static_cast<float>(changed.EndColumn()) ||
		    row < static_cast<float>(changed.row) - 1.0f || row > static_cast<float>(changed.EndRow()))
		{
			continue;
		}
		const double before = NormalisedHeight(terrain->heights, resolution, tree.position[0], tree.position[2]);
		const double after = NormalisedHeight(heights, resolution, tree.position[0], tree.position[2]);
		if (before == after)
		{
			continue;
		}
		const size_t position = terrain->layout.trees + i * k_TreeInstanceSize + 4;
		const auto y = ReadAt<float>(copy, position);
		WriteAt(std::span(copy), position, static_cast<float>(static_cast<double>(y) + (after - before)));
		++movedTrees;
	}
	if (report != nullptr)
	{
		*report = {.changedSamples = changedSamples, .changed = changed, .movedTrees = movedTrees};
	}
	return copy;
}

} // namespace moa::terrain
