/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <algorithm>
#include <array>
#include <numeric>
#include <vector>

#include <gtest/gtest.h>
#include <moa/mesh/Colour.h>
#include <moa/terrain/SplatMaterial.h>

#include "Graphics/LandMaterial.h"

using namespace moa::terrain;

namespace
{
float Sum(const std::array<float, k_BlendLayers>& values)
{
	return std::accumulate(values.begin(), values.end(), 0.0f);
}
} // namespace

TEST(Colour, ChangesBetweenSrgbAndLinear)
{
	EXPECT_FLOAT_EQ(moa::mesh::SrgbToLinear(0.0f), 0.0f);
	EXPECT_FLOAT_EQ(moa::mesh::SrgbToLinear(1.0f), 1.0f);
	EXPECT_NEAR(moa::mesh::SrgbToLinear(0.5f), 0.214f, 0.001f);
	EXPECT_NEAR(moa::mesh::SrgbToLinear(0.02f), 0.02f / 12.92f, 1e-6f); // The straight part near black.
	for (int step = 0; step <= 20; ++step)
	{
		const float value = static_cast<float>(step) / 20.0f;
		EXPECT_NEAR(moa::mesh::LinearToSrgb(moa::mesh::SrgbToLinear(value)), value, 1e-5f);
	}
	EXPECT_FLOAT_EQ(moa::mesh::SrgbToLinear(2.0f), 1.0f); // Values outside 0 to 1 are clamped.
}

TEST(SplatMaterial, NormalisesWeights)
{
	EXPECT_EQ(NormaliseWeights({2.0f, 2.0f, 0.0f, 0.0f}), (std::array {0.5f, 0.5f, 0.0f, 0.0f}));
	EXPECT_EQ(NormaliseWeights({0.0f, 0.0f, 0.0f, 0.0f}), (std::array {1.0f, 0.0f, 0.0f, 0.0f}));
}

TEST(SplatMaterial, SelectsTheFourLargestLayers)
{
	std::vector<float> weights(16, 0.0f);
	weights[3] = 0.1f;
	weights[7] = 0.4f;
	weights[9] = 0.2f;
	weights[12] = 0.2f;
	weights[15] = 0.05f;
	const auto selection = SelectLayers(weights);
	EXPECT_EQ(selection.layers, (std::array<uint32_t, 4> {7, 9, 12, 3})); // Equal weights keep the lower layer first.
	EXPECT_NEAR(Sum(selection.weights), 1.0f, 1e-6f);
	EXPECT_NEAR(selection.weights[0], 0.4f / 0.9f, 1e-6f);

	const auto empty = SelectLayers(std::vector<float>(16, 0.0f));
	EXPECT_EQ(empty.weights, (std::array {1.0f, 0.0f, 0.0f, 0.0f}));
}

TEST(SplatMaterial, BlendsByHeight)
{
	// Equal weights: the layer with the higher point wins when the contrast is low.
	const auto sharp = HeightBlend({0.5f, 0.5f, 0.0f, 0.0f}, {1.0f, 0.2f, 0.0f, 0.0f}, 0.1f);
	EXPECT_FLOAT_EQ(sharp[0], 1.0f);
	EXPECT_FLOAT_EQ(sharp[1], 0.0f);
	// A soft blend keeps both, and the result adds to one.
	const auto soft = HeightBlend({0.5f, 0.5f, 0.0f, 0.0f}, {1.0f, 0.8f, 0.0f, 0.0f}, 1.0f);
	EXPECT_GT(soft[1], 0.0f);
	EXPECT_GT(soft[0], soft[1]);
	EXPECT_NEAR(Sum(soft), 1.0f, 1e-6f);
	// A layer with a height of zero can still show.
	const auto flat = HeightBlend({1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 0.0f}, 0.4f);
	EXPECT_FLOAT_EQ(flat[0], 1.0f);
}

TEST(SplatMaterial, ReadsTheLayerSettings)
{
	// Two layers in a 4 x 4 texture: the rows hold the UV, tint, surface and brightness values.
	std::vector<float> pixels(4 * 4 * 4, 0.0f);
	const auto set = [&](size_t row, size_t layer, std::array<float, 4> value) {
		std::ranges::copy(value, pixels.begin() + static_cast<std::ptrdiff_t>((row * 4 + layer) * 4));
	};
	set(0, 1, {51.0f, 52.0f, 0.5f, 0.25f});
	set(1, 1, {0.6f, 1.0f, 0.5f, 0.0f});
	set(2, 1, {3.0f, 0.1f, 1.0f, 0.0f});
	set(3, 1, {-0.1f, 1.05f, 0.4f, 1.0f});
	auto layers = ReadSplatLayers(pixels, 4, 4, 2);
	ASSERT_TRUE(layers) << layers.GetError().message;
	ASSERT_EQ(layers->size(), 2u);
	const auto& layer = layers->at(1);
	EXPECT_EQ(layer.uvScale, (std::array {51.0f, 52.0f}));
	EXPECT_EQ(layer.uvOffset, (std::array {0.5f, 0.25f}));
	EXPECT_EQ(layer.tint, (std::array {0.6f, 1.0f, 0.5f}));
	EXPECT_FLOAT_EQ(layer.normalStrength, 3.0f);
	EXPECT_FLOAT_EQ(layer.smoothness, 0.1f);
	EXPECT_FLOAT_EQ(layer.brightness, -0.1f);
	EXPECT_FLOAT_EQ(layer.contrast, 1.05f);

	EXPECT_FALSE(ReadSplatLayers(pixels, 4, 4, 5)); // More layers than columns.
	EXPECT_FALSE(ReadSplatLayers(pixels, 4, 3, 2)); // Too few rows.
}

TEST(LandMaterial, PacksTheLayerValuesForTheShader)
{
	std::vector<SplatLayer> layers(2);
	layers[1].uvScale = {51.0f, 51.0f};
	layers[1].tint = {0.5f, 0.6f, 0.7f};
	layers[1].brightness = -0.1f;
	layers[1].normalStrength = 2.0f;
	layers[1].contrast = 1.1f;
	const auto values = moa::graphics::PackLayerValues(layers);
	ASSERT_EQ(values.size(), moa::graphics::k_MaxLandLayers * moa::graphics::k_LandLayerValues);
	EXPECT_EQ(values[3], glm::vec4(51.0f, 51.0f, 0.0f, 0.0f));
	EXPECT_EQ(values[4], glm::vec4(0.5f, 0.6f, 0.7f, -0.1f));
	EXPECT_EQ(values[5], glm::vec4(2.0f, 0.0f, 1.0f, 1.1f));
	EXPECT_EQ(values[3 * 15], glm::vec4(1.0f, 1.0f, 0.0f, 0.0f)); // A layer after the last is neutral.
}
