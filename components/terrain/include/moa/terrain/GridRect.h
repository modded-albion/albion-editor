/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <algorithm>
#include <vector>

namespace moa::terrain
{

/// A rectangle of samples on the grid of the land: the first column and row, and the number of columns and rows.
struct GridRect
{
	int32_t column = 0;
	int32_t row = 0;
	int32_t width = 0;
	int32_t height = 0;

	[[nodiscard]] bool Empty() const { return width <= 0 || height <= 0; }
	[[nodiscard]] int32_t EndColumn() const { return column + width; }
	[[nodiscard]] int32_t EndRow() const { return row + height; }
	[[nodiscard]] size_t Count() const { return Empty() ? 0 : static_cast<size_t>(width) * static_cast<size_t>(height); }
	[[nodiscard]] bool Contains(int32_t sampleColumn, int32_t sampleRow) const
	{
		return sampleColumn >= column && sampleColumn < EndColumn() && sampleRow >= row && sampleRow < EndRow();
	}
	bool operator==(const GridRect&) const = default;
};

/// Return the smallest rectangle that holds the two rectangles. An empty rectangle adds nothing.
[[nodiscard]] inline GridRect Union(const GridRect& a, const GridRect& b)
{
	if (a.Empty())
	{
		return b;
	}
	if (b.Empty())
	{
		return a;
	}
	const int32_t column = std::min(a.column, b.column);
	const int32_t row = std::min(a.row, b.row);
	return {.column = column,
	        .row = row,
	        .width = std::max(a.EndColumn(), b.EndColumn()) - column,
	        .height = std::max(a.EndRow(), b.EndRow()) - row};
}

/// Return the part that the two rectangles share. The result is empty if they do not touch.
[[nodiscard]] inline GridRect Intersect(const GridRect& a, const GridRect& b)
{
	const int32_t column = std::max(a.column, b.column);
	const int32_t row = std::max(a.row, b.row);
	const int32_t endColumn = std::min(a.EndColumn(), b.EndColumn());
	const int32_t endRow = std::min(a.EndRow(), b.EndRow());
	if (endColumn <= column || endRow <= row)
	{
		return {};
	}
	return {.column = column, .row = row, .width = endColumn - column, .height = endRow - row};
}

/// The heights of a rectangle of the land in metres, row by row.
struct HeightRegion
{
	GridRect rect;
	std::vector<float> heights;

	[[nodiscard]] const float& At(int32_t column, int32_t row) const
	{
		return heights[static_cast<size_t>(row - rect.row) * static_cast<size_t>(rect.width) +
		               static_cast<size_t>(column - rect.column)];
	}
	[[nodiscard]] float& At(int32_t column, int32_t row)
	{
		return heights[static_cast<size_t>(row - rect.row) * static_cast<size_t>(rect.width) +
		               static_cast<size_t>(column - rect.column)];
	}
};

} // namespace moa::terrain
