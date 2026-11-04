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

namespace moa::terrain
{

/// The texture settings of one layer of the land, from the property texture of the land material (MicroSplat).
struct SplatLayer
{
	std::array<float, 2> uvScale {1.0f, 1.0f}; ///< The repeats of the layer textures across the full land.
	std::array<float, 2> uvOffset {0.0f, 0.0f};
	std::array<float, 3> tint {1.0f, 1.0f, 1.0f}; ///< Multiplies the colour of the layer.
	float normalStrength = 1.0f;
	float smoothness = 0.0f; ///< Added to the smoothness of the normal texture.
	float occlusion = 1.0f;  ///< The strength of the occlusion of the normal texture.
	float metallic = 0.0f;
	float brightness = 0.0f;
	float contrast = 1.0f;
};

/// The rows of the property texture that the reader uses. Each row holds four values for each layer.
enum class SplatPropertyRow : uint32_t
{
	UvScaleOffset = 0,
	Tint = 1,
	NormalSmoothnessOcclusionMetallic = 2,
	BrightnessContrast = 3,
};

/// Read the layer settings from the pixels of the property texture: RGBA floats, one column for each layer and one
/// row for each group of settings. The texture must have a column for each layer and the rows that the reader uses.
[[nodiscard]] Result<std::vector<SplatLayer>> ReadSplatLayers(std::span<const float> pixels, uint32_t width, uint32_t height,
                                                              size_t layerCount);

/// The number of layers that one point of the land blends.
constexpr size_t k_BlendLayers = 4;

/// The layers that a point of the land shows, and their weights.
struct SplatSelection
{
	std::array<uint32_t, k_BlendLayers> layers {};
	std::array<float, k_BlendLayers> weights {};
};

/// Make the weights add to one. If all the weights are zero, the first weight becomes one.
[[nodiscard]] std::array<float, k_BlendLayers> NormaliseWeights(const std::array<float, k_BlendLayers>& weights);

/// Select the layers with the largest weights from the weights of all the layers at a point (one value for each layer,
/// from the splat maps), and make their weights add to one. When weights are equal, the lower layer comes first.
[[nodiscard]] SplatSelection SelectLayers(std::span<const float> weights);

/// Blend by height: near the border of two layers, the layer with the higher point in its height texture shows.
/// `contrast` is the part of the largest weighted height in which the layers blend (near 0: a hard border, 1: a soft
/// border). The result adds to one.
[[nodiscard]] std::array<float, k_BlendLayers> HeightBlend(const std::array<float, k_BlendLayers>& weights,
                                                           const std::array<float, k_BlendLayers>& heights, float contrast);

} // namespace moa::terrain
