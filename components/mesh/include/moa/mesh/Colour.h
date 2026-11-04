/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cmath>

#include <algorithm>

namespace moa::mesh
{

/// Change one sRGB channel (0 to 1, as images and colour pickers keep colours) to linear light.
[[nodiscard]] inline float SrgbToLinear(float value)
{
	value = std::clamp(value, 0.0f, 1.0f);
	return value <= 0.04045f ? value / 12.92f : std::pow((value + 0.055f) / 1.055f, 2.4f);
}

/// Change one channel of linear light (0 to 1) to sRGB.
[[nodiscard]] inline float LinearToSrgb(float value)
{
	value = std::clamp(value, 0.0f, 1.0f);
	return value <= 0.0031308f ? value * 12.92f : 1.055f * std::pow(value, 1.0f / 2.4f) - 0.055f;
}

} // namespace moa::mesh
