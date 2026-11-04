/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/lighting/LightingMath.h"

#include <cmath>

#include <algorithm>
#include <numbers>

namespace moa::lighting
{

namespace
{
constexpr float k_Pi = std::numbers::pi_v<float>;

[[nodiscard]] float Lerp(float from, float to, float amount)
{
	return from + (to - from) * amount;
}

[[nodiscard]] Colour Lerp(const Colour& from, const Colour& to, float amount)
{
	return {Lerp(from[0], to[0], amount), Lerp(from[1], to[1], amount), Lerp(from[2], to[2], amount),
	        Lerp(from[3], to[3], amount)};
}

[[nodiscard]] float Saturate(float value)
{
	return std::clamp(value, 0.0f, 1.0f);
}

/// Blend two times of day of the sky. The alpha of the fog colour stays the alpha of midday, as in the game.
[[nodiscard]] SkyKey BlendKeys(const SkyKey& from, const SkyKey& to, float amount, float fogAlpha)
{
	SkyKey key;
	key.sunColour = Lerp(from.sunColour, to.sunColour, amount);
	key.sunTemperature = Lerp(from.sunTemperature, to.sunTemperature, amount);
	key.sunIntensity = Lerp(from.sunIntensity, to.sunIntensity, amount);
	key.moonColour = Lerp(from.moonColour, to.moonColour, amount);
	key.moonTemperature = Lerp(from.moonTemperature, to.moonTemperature, amount);
	key.moonIntensity = Lerp(from.moonIntensity, to.moonIntensity, amount);
	key.reflectionIntensity = Lerp(from.reflectionIntensity, to.reflectionIntensity, amount);
	key.ambientSky = Lerp(from.ambientSky, to.ambientSky, amount);
	key.ambientEquator = Lerp(from.ambientEquator, to.ambientEquator, amount);
	key.ambientGround = Lerp(from.ambientGround, to.ambientGround, amount);
	key.fogColour = Lerp(from.fogColour, to.fogColour, amount);
	key.fogColour[3] = fogAlpha;
	key.exposure = Lerp(from.exposure, to.exposure, amount);
	key.contrast = Lerp(from.contrast, to.contrast, amount);
	key.saturation = Lerp(from.saturation, to.saturation, amount);
	key.bloomThreshold = Lerp(from.bloomThreshold, to.bloomThreshold, amount);
	key.bloomIntensity = Lerp(from.bloomIntensity, to.bloomIntensity, amount);
	return key;
}

/// The turn of the sun light and of the moon light about the sun path near sunrise and sunset. The game turns the
/// lights a little up from the horizon, so that the light does not come along the land.
struct TwilightTurn
{
	float sun = 0.0f;
	float moon = 0.0f;
};

[[nodiscard]] TwilightTurn TwilightOffset(float cycle)
{
	constexpr float k_Scale = 256.0f;
	if (cycle > 0.2f && cycle < 0.3f)
	{
		const bool late = cycle > 0.25f;
		const float sun = late ? cycle - 0.3f : 0.2f - cycle;
		const float moon = late ? 0.3f - cycle : cycle - 0.2f;
		return {.sun = sun * k_Scale, .moon = moon * k_Scale};
	}
	if (cycle > 0.7f && cycle < 0.8f)
	{
		const bool late = cycle > 0.75f;
		const float sun = late ? cycle - 0.8f : 0.7f - cycle;
		const float moon = late ? 0.8f - cycle : cycle - 0.7f;
		return {.sun = -sun * k_Scale, .moon = -moon * k_Scale};
	}
	return {};
}

[[nodiscard]] Vec3 Rotate(const Quaternion& rotation, const Vec3& vector)
{
	const float x = rotation[0];
	const float y = rotation[1];
	const float z = rotation[2];
	const float w = rotation[3];
	// v + 2 w (q x v) + 2 q x (q x v), with q the vector part of the rotation.
	const Vec3 cross1 {y * vector[2] - z * vector[1], z * vector[0] - x * vector[2], x * vector[1] - y * vector[0]};
	const Vec3 cross2 {y * cross1[2] - z * cross1[1], z * cross1[0] - x * cross1[2], x * cross1[1] - y * cross1[0]};
	return {vector[0] + 2.0f * (w * cross1[0] + cross2[0]), vector[1] + 2.0f * (w * cross1[1] + cross2[1]),
	        vector[2] + 2.0f * (w * cross1[2] + cross2[2])};
}

/// The parameters of the log encoding (ALEXA LogC) that the colour grading of URP uses for the contrast.
struct LogC
{
	static constexpr float k_Cut = 0.011361f;
	static constexpr float k_A = 5.555556f;
	static constexpr float k_B = 0.047996f;
	static constexpr float k_C = 0.244161f;
	static constexpr float k_D = 0.386036f;
	static constexpr float k_E = 5.301883f;
	static constexpr float k_F = 0.092819f;
};
constexpr float k_AcesCcMiddleGrey = 0.4135884f;

[[nodiscard]] float LinearToLogC(float value)
{
	return value > LogC::k_Cut ? LogC::k_C * std::log10(LogC::k_A * value + LogC::k_B) + LogC::k_D
	                           : LogC::k_E * value + LogC::k_F;
}

[[nodiscard]] float LogCToLinear(float value)
{
	return value > LogC::k_E * LogC::k_Cut + LogC::k_F
	           ? (std::pow(10.0f, (value - LogC::k_D) / LogC::k_C) - LogC::k_B) / LogC::k_A
	           : (value - LogC::k_F) / LogC::k_E;
}

[[nodiscard]] float NeutralCurve(float x)
{
	constexpr float k_A = 0.2f;
	constexpr float k_B = 0.29f;
	constexpr float k_C = 0.24f;
	constexpr float k_D = 0.272f;
	constexpr float k_E = 0.02f;
	constexpr float k_F = 0.3f;
	return ((x * (k_A * x + k_C * k_B) + k_D * k_E) / (x * (k_A * x + k_B) + k_D * k_F)) - k_E / k_F;
}
} // namespace

float GammaToLinear(float value)
{
	if (value <= 0.04045f)
	{
		return value / 12.92f;
	}
	if (value < 1.0f)
	{
		return std::pow((value + 0.055f) / 1.055f, 2.4f);
	}
	return std::pow(value, 2.2f);
}

Rgb GammaToLinear(const Colour& colour)
{
	return {GammaToLinear(colour[0]), GammaToLinear(colour[1]), GammaToLinear(colour[2])};
}

float LinearToSrgb(float value)
{
	value = Saturate(value);
	return value <= 0.0031308f ? value * 12.92f : 1.055f * std::pow(value, 1.0f / 2.4f) - 0.055f;
}

Rgb ColourTemperatureToRgb(float kelvin)
{
	// A curve fit to the colours of a black body, with the pivot at 6570 K where the colour is approximately white.
	const float k = std::clamp(kelvin, 1000.0f, 40000.0f) / 1000.0f;
	const float k2 = k * k;
	constexpr float k_Pivot = 6.570f;
	const float red =
	    k < k_Pivot ? 1.0f : Saturate((1.35651f + 0.216422f * k + 0.000633715f * k2) / (-3.24223f + 0.918711f * k));
	const float green = k < k_Pivot
	                        ? Saturate((-399.809f + 414.271f * k + 111.543f * k2) / (2779.24f + 164.143f * k + 84.7356f * k2))
	                        : Saturate((1370.38f + 734.616f * k + 0.689955f * k2) / (-4625.69f + 1699.87f * k));
	const float blue =
	    k > k_Pivot ? 1.0f : Saturate((348.963f - 523.53f * k + 183.62f * k2) / (2848.82f - 214.52f * k + 78.8614f * k2));
	return {red, green, blue};
}

Rgb LightColour(const Colour& colour, float temperature, bool useTemperature, float intensity)
{
	Rgb result = GammaToLinear(colour);
	const Rgb tint = useTemperature ? ColourTemperatureToRgb(temperature) : Rgb {1.0f, 1.0f, 1.0f};
	for (size_t i = 0; i < 3; ++i)
	{
		result[i] *= tint[i] * intensity;
	}
	return result;
}

float DayNightCycleOfHour(float hour)
{
	const float cycle = hour / 24.0f;
	return cycle - std::floor(cycle);
}

SkyState EvaluateSky(const SkyProfile& profile, float dayNightCycle)
{
	SkyState state;
	state.dayNightCycle = dayNightCycle - std::floor(dayNightCycle);
	float angle = state.dayNightCycle * 360.0f - 90.0f;
	if (angle > 360.0f)
	{
		angle -= 360.0f;
	}
	if (angle < 0.0f)
	{
		angle += 360.0f;
	}
	state.sunAngle = angle;
	const float radians = angle / 360.0f * 2.0f * k_Pi;
	state.dayNightMix = (std::cos(radians + 0.5f * k_Pi) + 1.0f) * 0.5f;
	state.sunsetMix = 1.0f - std::abs(std::sin(radians));
	const float fogAlpha = profile.midday.fogColour[3];
	if (state.dayNightMix <= 0.5f)
	{
		state.nightMix = 0.0f;
		state.mixed = BlendKeys(profile.midday, profile.sunset, Saturate(state.sunsetMix), fogAlpha);
	}
	else
	{
		state.nightMix = 1.0f - state.sunsetMix;
		state.sunsetMix = 1.0f;
		state.mixed = BlendKeys(profile.sunset, profile.night, Saturate(state.nightMix), fogAlpha);
	}
	state.dayAmount = 1.0f - state.sunsetMix;
	state.sunsetAmount = state.sunsetMix - state.nightMix;
	state.nightAmount = state.nightMix;

	// In the day the sun is the light of the scene; at night the moon is. The other light has no intensity.
	const auto turn = TwilightOffset(state.dayNightCycle);
	state.moonActive = state.dayAmount <= 0.0f;
	if (state.moonActive)
	{
		state.mixed.sunIntensity = 0.0f;
		state.lightPitch = angle + 180.0f - turn.moon;
	}
	else
	{
		state.mixed.moonIntensity = 0.0f;
		state.lightPitch = angle - turn.sun;
	}
	state.shadowStrength = 0.8f;
	return state;
}

float FogHeightScale(float cameraHeight)
{
	constexpr float k_Height = 800.0f;
	return std::clamp((k_Height - cameraHeight) / k_Height, 0.04f, 0.8f);
}

float FogDensity(const SkyProfile& profile, const SkyState& state, float cameraHeight)
{
	if (!profile.renderFog)
	{
		return 0.0f;
	}
	return state.mixed.fogColour[3] * profile.maxFogDensity * FogHeightScale(cameraHeight);
}

float FogVisibility(float density, float depth)
{
	const float amount = density * depth;
	return Saturate(std::exp(-amount * amount));
}

Vec3 LightTravelDirection(const Quaternion& earth, float pitchDegrees)
{
	const float pitch = pitchDegrees * k_Pi / 180.0f;
	// The light starts along +z of the sun path and turns about its x axis: at 90 degrees it travels down.
	const Vec3 local {0.0f, -std::sin(pitch), std::cos(pitch)};
	return Rotate(earth, local);
}

AmbientGradient TrilightAmbient(const Rgb& sky, const Rgb& equator, const Rgb& ground)
{
	// Put the gradient in the zonal spherical harmonics (the bands that have no turn about the up axis), by a sum
	// over the up component of the direction. Then apply the cosine convolution and the basis of each band.
	constexpr int k_Steps = 512;
	constexpr float k_Y0 = 0.282095f;
	constexpr float k_Y1 = 0.488603f;
	constexpr float k_Y2 = 0.315392f;
	std::array<Rgb, 3> projected {};
	for (int step = 0; step < k_Steps; ++step)
	{
		const float y = -1.0f + (static_cast<float>(step) + 0.5f) * 2.0f / static_cast<float>(k_Steps);
		const float weight = 2.0f * k_Pi * 2.0f / static_cast<float>(k_Steps);
		const std::array<float, 3> basis {k_Y0, k_Y1 * y, k_Y2 * (3.0f * y * y - 1.0f)};
		for (size_t channel = 0; channel < 3; ++channel)
		{
			const float radiance =
			    y >= 0.0f ? Lerp(equator[channel], sky[channel], y) : Lerp(equator[channel], ground[channel], -y);
			for (size_t band = 0; band < 3; ++band)
			{
				projected[band][channel] += radiance * basis[band] * weight;
			}
		}
	}
	// The cosine convolution of each band, divided by pi so that a constant light gives its own value.
	constexpr std::array<float, 3> k_Convolution {1.0f, 2.0f / 3.0f, 0.25f};
	constexpr std::array<float, 3> k_Basis {k_Y0, k_Y1, k_Y2};
	AmbientGradient ambient;
	for (size_t band = 0; band < 3; ++band)
	{
		for (size_t channel = 0; channel < 3; ++channel)
		{
			ambient.coefficients[band][channel] = projected[band][channel] * k_Convolution[band] * k_Basis[band];
		}
	}
	return ambient;
}

Rgb EvaluateAmbient(const AmbientGradient& ambient, float normalY)
{
	Rgb result {};
	for (size_t channel = 0; channel < 3; ++channel)
	{
		result[channel] = std::max(0.0f, ambient.coefficients[0][channel] + ambient.coefficients[1][channel] * normalY +
		                                     ambient.coefficients[2][channel] * (3.0f * normalY * normalY - 1.0f));
	}
	return result;
}

std::array<float, 3> ReflectionWeights(const SkyState& state)
{
	float total = state.dayAmount + state.sunsetAmount + state.nightAmount;
	if (total < 1.0e-4f)
	{
		total = 1.0f;
	}
	return {state.dayAmount / total, state.sunsetAmount / total, state.nightAmount / total};
}

Rgb Tonemap(Tonemapper mapper, const Rgb& colour)
{
	Rgb result {};
	for (size_t i = 0; i < 3; ++i)
	{
		const float x = std::max(colour[i], 0.0f);
		switch (mapper)
		{
		case Tonemapper::None:
			result[i] = Saturate(x);
			break;
		case Tonemapper::Neutral:
		{
			constexpr float k_WhiteLevel = 5.3f;
			const float whiteScale = 1.0f / NeutralCurve(k_WhiteLevel);
			result[i] = Saturate(NeutralCurve(x * whiteScale) * whiteScale);
			break;
		}
		case Tonemapper::AcesFitted:
			result[i] = Saturate((x * (2.51f * x + 0.03f)) / (x * (2.43f * x + 0.59f) + 0.14f));
			break;
		}
	}
	return result;
}

Rgb GradeColour(const ColourGrading& grading, const Rgb& colour)
{
	const float exposure = std::exp2(grading.exposure);
	const float contrast = grading.contrast / 100.0f + 1.0f;
	const float saturation = grading.saturation / 100.0f + 1.0f;
	Rgb result {};
	for (size_t i = 0; i < 3; ++i)
	{
		const float log = (LinearToLogC(colour[i] * exposure) - k_AcesCcMiddleGrey) * contrast + k_AcesCcMiddleGrey;
		result[i] = std::max(0.0f, LogCToLinear(log) * grading.colourFilter[i]);
	}
	const float luma = 0.2126729f * result[0] + 0.7151522f * result[1] + 0.0721750f * result[2];
	for (auto& channel : result)
	{
		channel = std::max(0.0f, luma + saturation * (channel - luma));
	}
	return result;
}

float VignetteFactor(const VignetteData& vignette, float u, float v, float aspect)
{
	// URP scales the intensity by 3 and the smoothness by 5. A rounded vignette is a circle on the screen.
	const float intensity = vignette.intensity.value * 3.0f;
	const float smoothness = vignette.smoothness.value * 5.0f;
	const float roundness = vignette.rounded.value ? aspect : 1.0f;
	float dx = std::abs(u - vignette.centre.value[0]) * intensity;
	const float dy = std::abs(v - vignette.centre.value[1]) * intensity;
	dx *= roundness;
	return std::pow(Saturate(1.0f - (dx * dx + dy * dy)), smoothness);
}

} // namespace moa::lighting
