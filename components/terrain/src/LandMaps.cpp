/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/terrain/LandMaps.h"

#include <cmath>

#include <algorithm>
#include <limits>

namespace moa::terrain
{

namespace
{
constexpr float k_MaxSample = 32766.0f;
constexpr size_t k_Bc1BlockSize = 8;
constexpr uint8_t k_EdgeValue = 255;

[[nodiscard]] size_t Index(int32_t column, int32_t row, int32_t side)
{
	return static_cast<size_t>(row) * static_cast<size_t>(side) + static_cast<size_t>(column);
}

/// Return the side of a square map with this count of cells, or 0 when the count is not a square.
[[nodiscard]] int32_t SquareSide(size_t count)
{
	const auto side = static_cast<int32_t>(std::lround(std::sqrt(static_cast<double>(count))));
	return static_cast<size_t>(side) * static_cast<size_t>(side) == count ? side : 0;
}

[[nodiscard]] Result<void> CheckLand(const LandSamples& land, int32_t cells)
{
	const auto count = static_cast<size_t>(land.resolution) * static_cast<size_t>(land.resolution);
	if (land.resolution < 2 || land.before.size() != count || land.after.size() != count)
	{
		return MakeError("the land has {} and {} samples for the resolution {}", land.before.size(), land.after.size(),
		                 land.resolution);
	}
	if (cells < 1 || cells * k_SamplesPerCell > land.resolution)
	{
		return MakeError("a map of {} cells needs {} samples on each side, but the land has {}", cells,
		                 cells * k_SamplesPerCell, land.resolution);
	}
	return {};
}

/// Calculate, for each sample of the square of `side` samples, the distance along the rows and the columns to the
/// nearest sample on the other side of the coast. Two passes over the grid give the exact distance.
[[nodiscard]] std::vector<uint16_t> CoastDistances(std::span<const int16_t> samples, int32_t resolution, float heightScale,
                                                   int32_t side)
{
	constexpr uint16_t k_Far = std::numeric_limits<uint16_t>::max();
	std::vector<uint8_t> sea(static_cast<size_t>(side) * static_cast<size_t>(side));
	for (int32_t row = 0; row < side; ++row)
	{
		for (int32_t column = 0; column < side; ++column)
		{
			sea[Index(column, row, side)] =
			    SampleMetres(samples[Index(column, row, resolution)], heightScale) <= k_SeaLevel ? 1 : 0;
		}
	}
	std::vector<uint16_t> distance(sea.size(), k_Far);
	// A neighbour on the other side is at a distance of 1. A neighbour on the same side adds 1 to its distance.
	const auto relax = [&](size_t index, size_t neighbour) {
		const uint16_t through = sea[neighbour] != sea[index]
		                             ? uint16_t {1}
		                             : static_cast<uint16_t>(std::min<int32_t>(distance[neighbour] + 1, k_Far));
		distance[index] = std::min(distance[index], through);
	};
	for (int32_t row = 0; row < side; ++row)
	{
		for (int32_t column = 0; column < side; ++column)
		{
			const auto index = Index(column, row, side);
			if (row > 0)
			{
				relax(index, index - static_cast<size_t>(side));
			}
			if (column > 0)
			{
				relax(index, index - 1);
			}
		}
	}
	for (int32_t row = side - 1; row >= 0; --row)
	{
		for (int32_t column = side - 1; column >= 0; --column)
		{
			const auto index = Index(column, row, side);
			if (row + 1 < side)
			{
				relax(index, index + static_cast<size_t>(side));
			}
			if (column + 1 < side)
			{
				relax(index, index + 1);
			}
		}
	}
	return distance;
}

[[nodiscard]] uint8_t Expand5(uint32_t value)
{
	return static_cast<uint8_t>((value << 3) | (value >> 2));
}

/// The four red values of a BC1 block with two end colours.
[[nodiscard]] std::array<int32_t, 4> Bc1Palette(uint16_t colour0, uint16_t colour1)
{
	const int32_t red0 = Expand5(colour0 >> 11);
	const int32_t red1 = Expand5(colour1 >> 11);
	if (colour0 > colour1)
	{
		return {red0, red1, (2 * red0 + red1) / 3, (red0 + 2 * red1) / 3};
	}
	return {red0, red1, (red0 + red1) / 2, 0};
}

/// A grey colour of BC1 with a red value of 5 bits.
[[nodiscard]] uint16_t Grey565(int32_t red5)
{
	const auto red = static_cast<uint32_t>(red5);
	const uint32_t green = (red << 1) | (red >> 4);
	return static_cast<uint16_t>((red << 11) | (green << 5) | red);
}

/// The size of one mip level of a square BC1 texture, in blocks on each side.
[[nodiscard]] int32_t BlocksOnSide(int32_t pixels)
{
	return std::max(1, (pixels + 3) / 4);
}

/// Return a separable Gaussian kernel with this standard deviation, from -radius to +radius.
[[nodiscard]] std::vector<float> GaussianKernel(float sigma, int32_t radius)
{
	std::vector<float> kernel(static_cast<size_t>(2 * radius + 1));
	float sum = 0.0f;
	for (int32_t i = -radius; i <= radius; ++i)
	{
		const float weight = std::exp(-static_cast<float>(i * i) / (2.0f * sigma * sigma));
		kernel[static_cast<size_t>(i + radius)] = weight;
		sum += weight;
	}
	for (auto& weight : kernel)
	{
		weight /= sum;
	}
	return kernel;
}
} // namespace

float SampleMetres(int16_t sample, float heightScale)
{
	return static_cast<float>(sample) / k_MaxSample * heightScale;
}

GridRect ChangedSamples(const LandSamples& land)
{
	const auto count = static_cast<size_t>(land.resolution) * static_cast<size_t>(land.resolution);
	if (land.resolution < 1 || land.before.size() != count || land.after.size() != count)
	{
		return {};
	}
	int32_t lowColumn = land.resolution;
	int32_t lowRow = land.resolution;
	int32_t highColumn = -1;
	int32_t highRow = -1;
	for (int32_t row = 0; row < land.resolution; ++row)
	{
		const auto first = Index(0, row, land.resolution);
		const auto before = land.before.subspan(first, static_cast<size_t>(land.resolution));
		const auto after = land.after.subspan(first, static_cast<size_t>(land.resolution));
		const auto [left, right] = std::ranges::mismatch(before, after);
		if (left == before.end())
		{
			continue;
		}
		lowRow = std::min(lowRow, row);
		highRow = row;
		lowColumn = std::min(lowColumn, static_cast<int32_t>(left - before.begin()));
		for (int32_t column = land.resolution - 1; column > highColumn; --column)
		{
			if (before[static_cast<size_t>(column)] != after[static_cast<size_t>(column)])
			{
				highColumn = column;
				break;
			}
		}
	}
	if (highRow < 0)
	{
		return {};
	}
	return {.column = lowColumn, .row = lowRow, .width = highColumn - lowColumn + 1, .height = highRow - lowRow + 1};
}

Result<std::vector<uint8_t>> ComputeCoastMap(std::span<const int16_t> samples, int32_t resolution, float heightScale,
                                             int32_t cells)
{
	const LandSamples land {.before = samples, .after = samples, .resolution = resolution, .heightScale = heightScale};
	if (auto check = CheckLand(land, cells); !check)
	{
		return check.GetError();
	}
	const int32_t side = cells * k_SamplesPerCell;
	const auto distance = CoastDistances(samples, resolution, heightScale, side);
	std::vector<uint8_t> map(static_cast<size_t>(cells) * static_cast<size_t>(cells));
	constexpr int32_t k_Middle = k_SamplesPerCell / 2;
	for (int32_t row = 0; row < cells; ++row)
	{
		for (int32_t column = 0; column < cells; ++column)
		{
			const int32_t samplesAway =
			    distance[Index(column * k_SamplesPerCell + k_Middle, row * k_SamplesPerCell + k_Middle, side)];
			map[Index(column, row, cells)] =
			    static_cast<uint8_t>(std::min<int32_t>((samplesAway + 1) / k_SamplesPerCell + 1, k_CoastLimit));
		}
	}
	return map;
}

Result<LandMapChange> UpdateCoastMap(std::span<uint8_t> coast, const LandSamples& land)
{
	const int32_t cells = SquareSide(coast.size());
	if (auto check = CheckLand(land, cells); !check)
	{
		return check.GetError();
	}
	if (ChangedSamples(land).Empty())
	{
		return LandMapChange {};
	}
	auto before = ComputeCoastMap(land.before, land.resolution, land.heightScale, cells);
	if (!before)
	{
		return before.GetError();
	}
	auto after = ComputeCoastMap(land.after, land.resolution, land.heightScale, cells);
	if (!after)
	{
		return after.GetError();
	}
	LandMapChange change;
	for (int32_t row = 1; row + 1 < cells; ++row)
	{
		for (int32_t column = 1; column + 1 < cells; ++column)
		{
			const auto index = Index(column, row, cells);
			if ((*before)[index] == (*after)[index] || coast[index] == (*after)[index])
			{
				continue;
			}
			coast[index] = (*after)[index];
			++change.changedCells;
			change.changed = Union(change.changed, {.column = column, .row = row, .width = 1, .height = 1});
		}
	}
	return change;
}

std::array<uint8_t, 16> DecodeBc1Red(std::span<const std::byte, 8> block)
{
	const auto word = [&](size_t at) {
		return static_cast<uint16_t>(std::to_integer<uint16_t>(block[at]) | (std::to_integer<uint16_t>(block[at + 1]) << 8));
	};
	const auto palette = Bc1Palette(word(0), word(2));
	const uint32_t indices = static_cast<uint32_t>(word(4)) | (static_cast<uint32_t>(word(6)) << 16);
	std::array<uint8_t, 16> values {};
	for (size_t pixel = 0; pixel < values.size(); ++pixel)
	{
		values[pixel] = static_cast<uint8_t>(palette[(indices >> (2 * pixel)) & 3u]);
	}
	return values;
}

std::array<std::byte, 8> EncodeBc1Grey(const std::array<uint8_t, 16>& values)
{
	const auto [low, high] = std::ranges::minmax(values);
	const int32_t first = std::max(0, (low >> 3) - 1);
	const int32_t last = std::min(31, ((high + 7) >> 3) + 1);
	int64_t bestError = std::numeric_limits<int64_t>::max();
	uint16_t bestColour0 = 0;
	uint16_t bestColour1 = 0;
	for (int32_t red0 = first; red0 <= last; ++red0)
	{
		for (int32_t red1 = first; red1 <= red0; ++red1)
		{
			const uint16_t colour0 = Grey565(red0);
			const uint16_t colour1 = Grey565(red1);
			const auto palette = Bc1Palette(colour0, colour1);
			// With equal end colours, the block has one colour: index 0.
			const size_t choices = colour0 > colour1 ? 4 : 1;
			int64_t error = 0;
			for (const uint8_t value : values)
			{
				int64_t nearest = std::numeric_limits<int64_t>::max();
				for (size_t choice = 0; choice < choices; ++choice)
				{
					const int64_t difference = static_cast<int64_t>(value) - palette[choice];
					nearest = std::min(nearest, difference * difference);
				}
				error += nearest;
			}
			if (error < bestError)
			{
				bestError = error;
				bestColour0 = colour0;
				bestColour1 = colour1;
			}
		}
	}
	const auto palette = Bc1Palette(bestColour0, bestColour1);
	const size_t choices = bestColour0 > bestColour1 ? 4 : 1;
	uint32_t indices = 0;
	for (size_t pixel = 0; pixel < values.size(); ++pixel)
	{
		size_t best = 0;
		for (size_t choice = 1; choice < choices; ++choice)
		{
			if (std::abs(values[pixel] - palette[choice]) < std::abs(values[pixel] - palette[best]))
			{
				best = choice;
			}
		}
		indices |= static_cast<uint32_t>(best) << (2 * pixel);
	}
	return {static_cast<std::byte>(bestColour0 & 0xff),     static_cast<std::byte>(bestColour0 >> 8),
	        static_cast<std::byte>(bestColour1 & 0xff),     static_cast<std::byte>(bestColour1 >> 8),
	        static_cast<std::byte>(indices & 0xff),         static_cast<std::byte>((indices >> 8) & 0xff),
	        static_cast<std::byte>((indices >> 16) & 0xff), static_cast<std::byte>(indices >> 24)};
}

Result<LandMapChange> UpdateCameraFloor(std::span<std::byte> mips, int32_t size, int32_t mipCount, const LandSamples& land)
{
	if (auto check = CheckLand(land, size); !check)
	{
		return check.GetError();
	}
	if (size % 4 != 0 || mipCount < 1 || mipCount > 16)
	{
		return MakeError("the camera floor has {} pixels on each side and {} mip levels", size, mipCount);
	}
	std::vector<size_t> mipOffsets;
	size_t bytes = 0;
	for (int32_t level = 0; level < mipCount; ++level)
	{
		mipOffsets.push_back(bytes);
		const auto blocks = static_cast<size_t>(BlocksOnSide(std::max(1, size >> level)));
		bytes += blocks * blocks * k_Bc1BlockSize;
	}
	if (bytes != mips.size())
	{
		return MakeError("the camera floor has {} bytes, but {} mip levels of BC1 need {}", mips.size(), mipCount, bytes);
	}
	const auto samples = ChangedSamples(land);
	const GridRect all {.column = 0, .row = 0, .width = size, .height = size};
	const auto changedCells =
	    Intersect({.column = samples.column / k_SamplesPerCell,
	               .row = samples.row / k_SamplesPerCell,
	               .width = (samples.EndColumn() - 1) / k_SamplesPerCell - samples.column / k_SamplesPerCell + 1,
	               .height = (samples.EndRow() - 1) / k_SamplesPerCell - samples.row / k_SamplesPerCell + 1},
	              all);
	if (samples.Empty() || changedCells.Empty())
	{
		return LandMapChange {};
	}

	// The change of the mean height of each cell, then a blur along the rows and along the columns.
	const auto radius = static_cast<int32_t>(std::ceil(3.0f * k_CameraFloorBlur));
	const auto kernel = GaussianKernel(k_CameraFloorBlur, radius);
	const auto window = Intersect({.column = changedCells.column - radius,
	                               .row = changedCells.row - radius,
	                               .width = changedCells.width + 2 * radius,
	                               .height = changedCells.height + 2 * radius},
	                              all);
	HeightRegion raw {.rect = window, .heights = std::vector<float>(window.Count(), 0.0f)};
	for (int32_t row = changedCells.row; row < changedCells.EndRow(); ++row)
	{
		for (int32_t column = changedCells.column; column < changedCells.EndColumn(); ++column)
		{
			float sum = 0.0f;
			for (int32_t y = 0; y < k_SamplesPerCell; ++y)
			{
				for (int32_t x = 0; x < k_SamplesPerCell; ++x)
				{
					const auto index = Index(column * k_SamplesPerCell + x, row * k_SamplesPerCell + y, land.resolution);
					sum +=
					    SampleMetres(land.after[index], land.heightScale) - SampleMetres(land.before[index], land.heightScale);
				}
			}
			raw.At(column, row) = sum / static_cast<float>(k_SamplesPerCell * k_SamplesPerCell);
		}
	}
	const auto blur = [&](const HeightRegion& source, bool alongRows) {
		HeightRegion result {.rect = window, .heights = std::vector<float>(window.Count(), 0.0f)};
		for (int32_t row = window.row; row < window.EndRow(); ++row)
		{
			for (int32_t column = window.column; column < window.EndColumn(); ++column)
			{
				float sum = 0.0f;
				for (int32_t i = -radius; i <= radius; ++i)
				{
					const int32_t sourceColumn = alongRows ? column + i : column;
					const int32_t sourceRow = alongRows ? row : row + i;
					if (window.Contains(sourceColumn, sourceRow))
					{
						sum += source.At(sourceColumn, sourceRow) * kernel[static_cast<size_t>(i + radius)];
					}
				}
				result.At(column, row) = sum;
			}
		}
		return result;
	};
	const auto delta = blur(blur(raw, true), false);

	// The floor of mip level 0, with the change. A change of less than half a metre does not change a pixel.
	const int32_t blocksOnSide = size / 4;
	std::vector<float> level(static_cast<size_t>(size) * static_cast<size_t>(size));
	for (int32_t blockRow = 0; blockRow < blocksOnSide; ++blockRow)
	{
		for (int32_t blockColumn = 0; blockColumn < blocksOnSide; ++blockColumn)
		{
			const auto offset = Index(blockColumn, blockRow, blocksOnSide) * k_Bc1BlockSize;
			const auto values = DecodeBc1Red(std::span<const std::byte, 8>(mips.subspan(offset, k_Bc1BlockSize)));
			for (int32_t pixel = 0; pixel < 16; ++pixel)
			{
				level[Index(blockColumn * 4 + pixel % 4, blockRow * 4 + pixel / 4, size)] =
				    static_cast<float>(values[static_cast<size_t>(pixel)]);
			}
		}
	}
	LandMapChange change;
	for (int32_t row = window.row; row < window.EndRow(); ++row)
	{
		for (int32_t column = window.column; column < window.EndColumn(); ++column)
		{
			const float shift = delta.At(column, row);
			auto& value = level[Index(column, row, size)];
			const float moved = std::clamp(std::round(value + shift), 0.0f, 255.0f);
			if (std::abs(shift) < 0.5f || moved == value)
			{
				continue;
			}
			value = moved;
			++change.changedCells;
			change.changed = Union(change.changed, {.column = column, .row = row, .width = 1, .height = 1});
		}
	}
	if (change.changedCells == 0)
	{
		return change;
	}

	// Encode again the blocks that hold a changed pixel, on each mip level. Each level is the mean of 2 x 2 pixels
	// of the level before it.
	int32_t width = size;
	for (int32_t mip = 0; mip < mipCount; ++mip)
	{
		if (mip > 0)
		{
			const int32_t next = std::max(1, width / 2);
			std::vector<float> smaller(static_cast<size_t>(next) * static_cast<size_t>(next));
			for (int32_t row = 0; row < next; ++row)
			{
				for (int32_t column = 0; column < next; ++column)
				{
					const auto at = [&](int32_t x, int32_t y) {
						return level[Index(std::min(x, width - 1), std::min(y, width - 1), width)];
					};
					smaller[Index(column, row, next)] = (at(2 * column, 2 * row) + at(2 * column + 1, 2 * row) +
					                                     at(2 * column, 2 * row + 1) + at(2 * column + 1, 2 * row + 1)) *
					                                    0.25f;
				}
			}
			level = std::move(smaller);
			width = next;
		}
		const int32_t blocks = BlocksOnSide(width);
		const int32_t firstColumn = (change.changed.column >> mip) / 4;
		const int32_t firstRow = (change.changed.row >> mip) / 4;
		const int32_t lastColumn = std::min(blocks - 1, ((change.changed.EndColumn() - 1) >> mip) / 4);
		const int32_t lastRow = std::min(blocks - 1, ((change.changed.EndRow() - 1) >> mip) / 4);
		for (int32_t blockRow = firstRow; blockRow <= lastRow; ++blockRow)
		{
			for (int32_t blockColumn = firstColumn; blockColumn <= lastColumn; ++blockColumn)
			{
				std::array<uint8_t, 16> values {};
				for (int32_t pixel = 0; pixel < 16; ++pixel)
				{
					const int32_t x = std::min(blockColumn * 4 + pixel % 4, width - 1);
					const int32_t y = std::min(blockRow * 4 + pixel / 4, width - 1);
					values[static_cast<size_t>(pixel)] =
					    static_cast<uint8_t>(std::clamp(std::round(level[Index(x, y, width)]), 0.0f, 255.0f));
				}
				const auto block = EncodeBc1Grey(values);
				std::ranges::copy(
				    block, mips.begin() + static_cast<std::ptrdiff_t>(mipOffsets[static_cast<size_t>(mip)] +
				                                                      Index(blockColumn, blockRow, blocks) * k_Bc1BlockSize));
			}
		}
	}
	return change;
}

float LandChangeAt(const LandSamples& land, float column, float row)
{
	const auto count = static_cast<size_t>(land.resolution) * static_cast<size_t>(land.resolution);
	if (land.resolution < 2 || land.before.size() != count || land.after.size() != count)
	{
		return 0.0f;
	}
	const auto last = static_cast<float>(land.resolution - 1);
	column = std::clamp(column, 0.0f, last);
	row = std::clamp(row, 0.0f, last);
	const auto column0 = std::min(static_cast<int32_t>(column), land.resolution - 2);
	const auto row0 = std::min(static_cast<int32_t>(row), land.resolution - 2);
	const float u = column - static_cast<float>(column0);
	const float v = row - static_cast<float>(row0);
	const auto change = [&](int32_t x, int32_t y) {
		const auto index = Index(x, y, land.resolution);
		return SampleMetres(land.after[index], land.heightScale) - SampleMetres(land.before[index], land.heightScale);
	};
	const float near0 = change(column0, row0) + (change(column0 + 1, row0) - change(column0, row0)) * u;
	const float near1 = change(column0, row0 + 1) + (change(column0 + 1, row0 + 1) - change(column0, row0 + 1)) * u;
	return near0 + (near1 - near0) * v;
}

} // namespace moa::terrain
