/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/terrain/Heightfield.h"

#include <cmath>

#include <algorithm>
#include <utility>

namespace moa::terrain
{

Heightfield::Heightfield(int32_t resolution, std::array<float, 2> origin, std::array<float, 2> spacing,
                         std::vector<float> heights)
    : _resolution(resolution)
    , _origin(origin)
    , _spacing(spacing)
    , _heights(std::move(heights))
{
	if (_resolution < 2 || _heights.size() != static_cast<size_t>(_resolution) * static_cast<size_t>(_resolution))
	{
		_resolution = 0;
		_heights.clear();
		return;
	}
	const auto [low, high] = std::ranges::minmax_element(_heights);
	_minHeight = *low;
	_maxHeight = *high;
}

Heightfield Heightfield::FromTerrainData(const TerrainData& data, std::array<float, 2> origin, float baseHeight)
{
	std::vector<float> heights(data.heights.size());
	const float metresPerSample = data.scale[1] / k_MaxHeightSample;
	std::ranges::transform(data.heights, heights.begin(), [metresPerSample, baseHeight](int16_t sample) {
		return baseHeight + static_cast<float>(sample) * metresPerSample;
	});
	return Heightfield(data.resolution, origin, {data.scale[0], data.scale[2]}, std::move(heights));
}

std::array<float, 2> Heightfield::Size() const
{
	const auto cells = static_cast<float>(std::max(_resolution - 1, 0));
	return {cells * _spacing[0], cells * _spacing[1]};
}

std::array<float, 2> Heightfield::WorldToGrid(float x, float z) const
{
	return {(x - _origin[0]) / _spacing[0], (z - _origin[1]) / _spacing[1]};
}

std::array<float, 2> Heightfield::GridToWorld(float column, float row) const
{
	return {_origin[0] + column * _spacing[0], _origin[1] + row * _spacing[1]};
}

bool Heightfield::Contains(float x, float z) const
{
	const auto [column, row] = WorldToGrid(x, z);
	const auto last = static_cast<float>(_resolution - 1);
	return !Empty() && column >= 0.0f && row >= 0.0f && column <= last && row <= last;
}

float Heightfield::Sample(int32_t column, int32_t row) const
{
	if (Empty())
	{
		return 0.0f;
	}
	column = std::clamp(column, 0, _resolution - 1);
	row = std::clamp(row, 0, _resolution - 1);
	return _heights[static_cast<size_t>(row) * static_cast<size_t>(_resolution) + static_cast<size_t>(column)];
}

float Heightfield::HeightAt(float x, float z) const
{
	if (Empty())
	{
		return 0.0f;
	}
	const auto last = static_cast<float>(_resolution - 1);
	const auto [gridColumn, gridRow] = WorldToGrid(x, z);
	const float column = std::clamp(gridColumn, 0.0f, last);
	const float row = std::clamp(gridRow, 0.0f, last);
	const auto column0 = static_cast<int32_t>(std::floor(column));
	const auto row0 = static_cast<int32_t>(std::floor(row));
	const float u = column - static_cast<float>(column0);
	const float v = row - static_cast<float>(row0);
	const float near0 = Sample(column0, row0) + (Sample(column0 + 1, row0) - Sample(column0, row0)) * u;
	const float near1 = Sample(column0, row0 + 1) + (Sample(column0 + 1, row0 + 1) - Sample(column0, row0 + 1)) * u;
	return near0 + (near1 - near0) * v;
}

Heightfield Heightfield::Halved() const
{
	if (Empty())
	{
		return {};
	}
	// Keep the first and the last sample of each row, so that the size of the land stays the same.
	const int32_t resolution = (_resolution - 1) / 2 + 1;
	std::vector<float> heights(static_cast<size_t>(resolution) * static_cast<size_t>(resolution));
	for (int32_t row = 0; row < resolution; ++row)
	{
		for (int32_t column = 0; column < resolution; ++column)
		{
			heights[static_cast<size_t>(row) * static_cast<size_t>(resolution) + static_cast<size_t>(column)] =
			    Sample(column * 2, row * 2);
		}
	}
	const float scale = static_cast<float>(_resolution - 1) / static_cast<float>(resolution - 1);
	return Heightfield(resolution, _origin, {_spacing[0] * scale, _spacing[1] * scale}, std::move(heights));
}

HeightRegion Heightfield::Copy(const GridRect& rect) const
{
	HeightRegion region {.rect = Intersect(rect, Bounds()), .heights = {}};
	region.heights.resize(region.rect.Count());
	for (int32_t row = region.rect.row; row < region.rect.EndRow(); ++row)
	{
		const auto source = _heights.begin() + static_cast<std::ptrdiff_t>(row) * _resolution + region.rect.column;
		std::copy_n(source, region.rect.width, &region.At(region.rect.column, row));
	}
	return region;
}

void Heightfield::Write(const HeightRegion& region)
{
	const auto rect = Intersect(region.rect, Bounds());
	for (int32_t row = rect.row; row < rect.EndRow(); ++row)
	{
		const float* source = &region.At(rect.column, row);
		const auto target = _heights.begin() + static_cast<std::ptrdiff_t>(row) * _resolution + rect.column;
		std::copy_n(source, rect.width, target);
		const auto [low, high] = std::minmax_element(source, source + rect.width);
		_minHeight = std::min(_minHeight, *low);
		_maxHeight = std::max(_maxHeight, *high);
	}
}

} // namespace moa::terrain
