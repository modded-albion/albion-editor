/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/terrain/LandBrush.h"

#include <cmath>
#include <cstddef>

#include <algorithm>
#include <utility>

namespace moa::terrain
{

namespace
{
/// The smooth brush takes the mean of the samples in a square around each sample. The half side of the square is this
/// part of the radius of the brush, in samples.
constexpr float k_SmoothSpanOfRadius = 0.1f;
constexpr int32_t k_SmoothMaxSpan = 16;

/// Return the mean of the samples in a square of side `2 * span + 1` around each sample of a rectangle. The square
/// uses only the samples of the land.
[[nodiscard]] HeightRegion BoxMean(const Heightfield& field, const GridRect& rect, int32_t span)
{
	const GridRect outer = Intersect({.column = rect.column - span,
	                                  .row = rect.row - span,
	                                  .width = rect.width + 2 * span,
	                                  .height = rect.height + 2 * span},
	                                 field.Bounds());
	const auto source = field.Copy(outer);

	// The first pass goes along the rows of the outer rectangle, the second pass goes along the columns of the result.
	HeightRegion across {.rect = {.column = rect.column, .row = outer.row, .width = rect.width, .height = outer.height},
	                     .heights = {}};
	across.heights.resize(across.rect.Count());
	std::vector<double> sums(static_cast<size_t>(std::max(outer.width, outer.height)) + 1);
	for (int32_t row = outer.row; row < outer.EndRow(); ++row)
	{
		for (int32_t i = 0; i < outer.width; ++i)
		{
			sums[static_cast<size_t>(i) + 1] = sums[static_cast<size_t>(i)] + source.At(outer.column + i, row);
		}
		for (int32_t column = rect.column; column < rect.EndColumn(); ++column)
		{
			const int32_t first = std::max(column - span, outer.column) - outer.column;
			const int32_t end = std::min(column + span + 1, outer.EndColumn()) - outer.column;
			across.At(column, row) = static_cast<float>((sums[static_cast<size_t>(end)] - sums[static_cast<size_t>(first)]) /
			                                            static_cast<double>(end - first));
		}
	}
	HeightRegion result {.rect = rect, .heights = {}};
	result.heights.resize(rect.Count());
	for (int32_t column = rect.column; column < rect.EndColumn(); ++column)
	{
		for (int32_t i = 0; i < outer.height; ++i)
		{
			sums[static_cast<size_t>(i) + 1] = sums[static_cast<size_t>(i)] + across.At(column, outer.row + i);
		}
		for (int32_t row = rect.row; row < rect.EndRow(); ++row)
		{
			const int32_t first = std::max(row - span, outer.row) - outer.row;
			const int32_t end = std::min(row + span + 1, outer.EndRow()) - outer.row;
			result.At(column, row) = static_cast<float>((sums[static_cast<size_t>(end)] - sums[static_cast<size_t>(first)]) /
			                                            static_cast<double>(end - first));
		}
	}
	return result;
}
} // namespace

float BrushWeight(float distance, float radius, float falloff)
{
	if (radius <= 0.0f || distance >= radius)
	{
		return 0.0f;
	}
	const float inner = radius * (1.0f - std::clamp(falloff, 0.0f, 1.0f));
	if (distance <= inner)
	{
		return 1.0f;
	}
	const float t = (distance - inner) / (radius - inner);
	return 1.0f - t * t * (3.0f - 2.0f * t);
}

GridRect BrushRect(const Heightfield& field, float x, float z, float radius)
{
	if (field.Empty() || radius <= 0.0f)
	{
		return {};
	}
	const auto low = field.WorldToGrid(x - radius, z - radius);
	const auto high = field.WorldToGrid(x + radius, z + radius);
	// Keep the values in the range of int32_t before the conversion: a position far from the land gives no rectangle.
	const float limit = static_cast<float>(field.Resolution()) + 1.0f;
	const auto toIndex = [limit](float value) { return static_cast<int32_t>(std::clamp(value, -1.0f, limit)); };
	const int32_t column = toIndex(std::ceil(low[0]));
	const int32_t row = toIndex(std::ceil(low[1]));
	const int32_t endColumn = toIndex(std::floor(high[0])) + 1;
	const int32_t endRow = toIndex(std::floor(high[1])) + 1;
	return Intersect({.column = column, .row = row, .width = endColumn - column, .height = endRow - row}, field.Bounds());
}

GridRect ApplyBrush(Heightfield& field, const Brush& brush, float x, float z, float seconds)
{
	const auto rect = BrushRect(field, x, z, brush.radius);
	if (rect.Empty())
	{
		return rect;
	}
	const float time = std::clamp(seconds, 0.0f, k_BrushMaxSeconds);
	const float strength = std::clamp(brush.strength, 0.0f, 1.0f);
	const float step = strength * k_BrushMetresPerSecond * time;
	const float blend = 1.0f - std::exp(-strength * k_BrushBlendRate * time);

	std::optional<HeightRegion> mean;
	if (brush.mode == BrushMode::Smooth)
	{
		const float radiusInSamples = brush.radius / field.Spacing()[0];
		const auto span =
		    std::clamp(static_cast<int32_t>(std::lround(radiusInSamples * k_SmoothSpanOfRadius)), 1, k_SmoothMaxSpan);
		mean = BoxMean(field, rect, span);
	}

	auto region = field.Copy(rect);
	for (int32_t row = rect.row; row < rect.EndRow(); ++row)
	{
		for (int32_t column = rect.column; column < rect.EndColumn(); ++column)
		{
			const auto [sampleX, sampleZ] = field.GridToWorld(static_cast<float>(column), static_cast<float>(row));
			const float weight = BrushWeight(std::hypot(sampleX - x, sampleZ - z), brush.radius, brush.falloff);
			if (weight <= 0.0f)
			{
				continue;
			}
			float& height = region.At(column, row);
			switch (brush.mode)
			{
			case BrushMode::Raise:
				height += step * weight;
				break;
			case BrushMode::Lower:
				height -= step * weight;
				break;
			case BrushMode::Flatten:
				height += (brush.targetHeight - height) * blend * weight;
				break;
			case BrushMode::Smooth:
				height += (mean->At(column, row) - height) * blend * weight;
				break;
			}
			height = std::clamp(height, brush.limits[0], brush.limits[1]);
		}
	}
	field.Write(region);
	return rect;
}

GridRect ChangedRect(const HeightRegion& before, const HeightRegion& after)
{
	if (before.rect != after.rect || before.heights.size() != after.heights.size())
	{
		return {};
	}
	const auto& rect = before.rect;
	int32_t lowColumn = rect.EndColumn();
	int32_t lowRow = rect.EndRow();
	int32_t highColumn = rect.column - 1;
	int32_t highRow = rect.row - 1;
	for (int32_t row = rect.row; row < rect.EndRow(); ++row)
	{
		for (int32_t column = rect.column; column < rect.EndColumn(); ++column)
		{
			if (before.At(column, row) != after.At(column, row))
			{
				lowColumn = std::min(lowColumn, column);
				highColumn = std::max(highColumn, column);
				lowRow = std::min(lowRow, row);
				highRow = std::max(highRow, row);
			}
		}
	}
	if (highColumn < lowColumn)
	{
		return {};
	}
	return {.column = lowColumn, .row = lowRow, .width = highColumn - lowColumn + 1, .height = highRow - lowRow + 1};
}

HeightRegion Crop(const HeightRegion& region, const GridRect& rect)
{
	const auto inside = Intersect(rect, region.rect);
	HeightRegion result {.rect = inside, .heights = {}};
	result.heights.reserve(inside.Count());
	for (int32_t row = inside.row; row < inside.EndRow(); ++row)
	{
		const float* first = &region.At(inside.column, row);
		result.heights.insert(result.heights.end(), first, first + inside.width);
	}
	return result;
}

namespace
{
/// Return the height at a world position (x, z) with bilinear interpolation between four samples that a function
/// gives. The function gets a column and a row on the grid.
template <typename Sample>
[[nodiscard]] float Bilinear(const Heightfield& field, float x, float z, Sample&& sample)
{
	const int32_t last = field.Resolution() - 1;
	const auto [gridColumn, gridRow] = field.WorldToGrid(x, z);
	const float column = std::clamp(gridColumn, 0.0f, static_cast<float>(last));
	const float row = std::clamp(gridRow, 0.0f, static_cast<float>(last));
	const auto column0 = static_cast<int32_t>(std::floor(column));
	const auto row0 = static_cast<int32_t>(std::floor(row));
	const float u = column - static_cast<float>(column0);
	const float v = row - static_cast<float>(row0);
	const float near0 = sample(column0, row0) + (sample(column0 + 1, row0) - sample(column0, row0)) * u;
	const float near1 = sample(column0, row0 + 1) + (sample(column0 + 1, row0 + 1) - sample(column0, row0 + 1)) * u;
	return near0 + (near1 - near0) * v;
}
} // namespace

float HeightAtWith(const Heightfield& field, const HeightRegion& region, float x, float z)
{
	if (field.Empty())
	{
		return 0.0f;
	}
	const int32_t last = field.Resolution() - 1;
	return Bilinear(field, x, z, [&](int32_t column, int32_t row) {
		column = std::clamp(column, 0, last);
		row = std::clamp(row, 0, last);
		return region.rect.Contains(column, row) ? region.At(column, row) : field.Sample(column, row);
	});
}

float StrokeRecorder::HeightAtStart(const Heightfield& field, float x, float z) const
{
	if (field.Empty())
	{
		return 0.0f;
	}
	if (!_active || _tiles.empty())
	{
		return field.HeightAt(x, z);
	}
	const int32_t last = field.Resolution() - 1;
	return Bilinear(field, x, z, [&](int32_t column, int32_t row) {
		column = std::clamp(column, 0, last);
		row = std::clamp(row, 0, last);
		const auto tile = _tiles.find((row / k_TileSize) * _tilesPerSide + column / k_TileSize);
		return tile != _tiles.end() ? tile->second.At(column, row) : field.Sample(column, row);
	});
}

void StrokeRecorder::Begin(const Heightfield& field)
{
	_active = true;
	_tilesPerSide = (field.Resolution() + k_TileSize - 1) / k_TileSize;
	_saved = {};
	_tiles.clear();
}

void StrokeRecorder::Save(const Heightfield& field, const GridRect& rect)
{
	const auto inside = Intersect(rect, field.Bounds());
	if (!_active || inside.Empty())
	{
		return;
	}
	for (int32_t tileRow = inside.row / k_TileSize; tileRow <= (inside.EndRow() - 1) / k_TileSize; ++tileRow)
	{
		for (int32_t tileColumn = inside.column / k_TileSize; tileColumn <= (inside.EndColumn() - 1) / k_TileSize; ++tileColumn)
		{
			const int32_t key = tileRow * _tilesPerSide + tileColumn;
			if (_tiles.contains(key))
			{
				continue;
			}
			auto tile = field.Copy(
			    {.column = tileColumn * k_TileSize, .row = tileRow * k_TileSize, .width = k_TileSize, .height = k_TileSize});
			_saved = Union(_saved, tile.rect);
			_tiles.emplace(key, std::move(tile));
		}
	}
}

std::optional<HeightChange> StrokeRecorder::Finish(const Heightfield& field)
{
	const bool active = std::exchange(_active, false);
	if (!active || _saved.Empty())
	{
		_tiles.clear();
		return std::nullopt;
	}
	// A sample of a tile that the stroke did not save did not change, so the land has its height from before.
	auto before = field.Copy(_saved);
	for (const auto& [key, tile] : _tiles)
	{
		static_cast<void>(key);
		for (int32_t row = tile.rect.row; row < tile.rect.EndRow(); ++row)
		{
			std::copy_n(&tile.At(tile.rect.column, row), tile.rect.width, &before.At(tile.rect.column, row));
		}
	}
	_tiles.clear();
	const auto after = field.Copy(_saved);
	const auto changed = ChangedRect(before, after);
	if (changed.Empty())
	{
		return std::nullopt;
	}
	return HeightChange {.before = Crop(before, changed), .after = Crop(after, changed)};
}

} // namespace moa::terrain
