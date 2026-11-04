/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/terrain/SplatMaterial.h"

#include <algorithm>
#include <numeric>
#include <utility>

namespace moa::terrain
{

namespace
{
/// The smallest weighted height and blend width, so that a layer with a height of zero can show.
constexpr float k_Epsilon = 1.0f / 1024.0f;
} // namespace

Result<std::vector<SplatLayer>> ReadSplatLayers(std::span<const float> pixels, uint32_t width, uint32_t height,
                                                size_t layerCount)
{
	constexpr auto k_RowsUsed = static_cast<uint32_t>(SplatPropertyRow::BrightnessContrast) + 1;
	const size_t needed = static_cast<size_t>(width) * height * 4;
	if (pixels.size() < needed)
	{
		return MakeError("the property texture has {} values, but {}x{} RGBA pixels need {}", pixels.size(), width, height,
		                 needed);
	}
	if (layerCount > width || height < k_RowsUsed)
	{
		return MakeError("the property texture is {}x{}, but {} layers need {} columns and {} rows", width, height, layerCount,
		                 layerCount, k_RowsUsed);
	}
	const auto value = [&](SplatPropertyRow row, size_t layer, size_t channel) {
		return pixels[(static_cast<size_t>(row) * width + layer) * 4 + channel];
	};
	std::vector<SplatLayer> layers(layerCount);
	for (size_t i = 0; i < layerCount; ++i)
	{
		using enum SplatPropertyRow;
		auto& layer = layers[i];
		layer.uvScale = {value(UvScaleOffset, i, 0), value(UvScaleOffset, i, 1)};
		layer.uvOffset = {value(UvScaleOffset, i, 2), value(UvScaleOffset, i, 3)};
		layer.tint = {value(Tint, i, 0), value(Tint, i, 1), value(Tint, i, 2)};
		layer.normalStrength = value(NormalSmoothnessOcclusionMetallic, i, 0);
		layer.smoothness = value(NormalSmoothnessOcclusionMetallic, i, 1);
		layer.occlusion = value(NormalSmoothnessOcclusionMetallic, i, 2);
		layer.metallic = value(NormalSmoothnessOcclusionMetallic, i, 3);
		layer.brightness = value(BrightnessContrast, i, 0);
		layer.contrast = value(BrightnessContrast, i, 1);
	}
	return layers;
}

std::array<float, k_BlendLayers> NormaliseWeights(const std::array<float, k_BlendLayers>& weights)
{
	const float total = std::accumulate(weights.begin(), weights.end(), 0.0f);
	if (total <= 0.0f)
	{
		return {1.0f, 0.0f, 0.0f, 0.0f};
	}
	std::array<float, k_BlendLayers> result {};
	std::ranges::transform(weights, result.begin(), [total](float weight) { return weight / total; });
	return result;
}

SplatSelection SelectLayers(std::span<const float> weights)
{
	SplatSelection selection;
	std::array<float, k_BlendLayers> best {-1.0f, -1.0f, -1.0f, -1.0f};
	for (size_t layer = 0; layer < weights.size(); ++layer)
	{
		// Put the layer in its place in the sorted list. The smallest falls off the end.
		float weight = weights[layer];
		auto index = static_cast<uint32_t>(layer);
		for (size_t slot = 0; slot < k_BlendLayers; ++slot)
		{
			if (weight > best[slot])
			{
				std::swap(weight, best[slot]);
				std::swap(index, selection.layers[slot]);
			}
		}
	}
	std::ranges::transform(best, best.begin(), [](float weight) { return std::max(weight, 0.0f); });
	selection.weights = NormaliseWeights(best);
	return selection;
}

std::array<float, k_BlendLayers> HeightBlend(const std::array<float, k_BlendLayers>& weights,
                                             const std::array<float, k_BlendLayers>& heights, float contrast)
{
	std::array<float, k_BlendLayers> blended {};
	for (size_t i = 0; i < k_BlendLayers; ++i)
	{
		blended[i] = weights[i] * std::max(heights[i], k_Epsilon);
	}
	const float highest = *std::ranges::max_element(blended);
	const float transition = std::max(contrast * highest, k_Epsilon);
	const float threshold = highest - transition;
	std::ranges::transform(blended, blended.begin(),
	                       [&](float value) { return std::clamp((value - threshold) / transition, 0.0f, 1.0f); });
	return NormaliseWeights(blended);
}

} // namespace moa::terrain
