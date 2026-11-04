/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <array>

#include "LightingData.h"

namespace moa::lighting
{

// The light formulas of the game and of Unity's Universal Render Pipeline, as pure functions. The shaders of the
// editor use the same formulas; these functions give the values that go into the shaders, and the tests use them.

/// A linear RGB colour.
using Rgb = std::array<float, 3>;
/// A direction or a position.
using Vec3 = std::array<float, 3>;
/// A rotation (x, y, z, w), as Unity keeps it.
using Quaternion = std::array<float, 4>;

/// Change one channel from the colour that the user picked to a linear value, as Unity does. Values above 1 (HDR
/// colours) use a power of 2.2.
[[nodiscard]] float GammaToLinear(float value);
[[nodiscard]] Rgb GammaToLinear(const Colour& colour);

/// Change a linear value to sRGB for the screen.
[[nodiscard]] float LinearToSrgb(float value);

/// The colour of a black body at a temperature in kelvin (1000 to 40000), with the largest channel at 1. This is the
/// curve that Unity uses for the colour temperature of a light.
[[nodiscard]] Rgb ColourTemperatureToRgb(float kelvin);

/// The linear colour of a light: its colour, multiplied by its colour temperature and its intensity.
[[nodiscard]] Rgb LightColour(const Colour& colour, float temperature, bool useTemperature, float intensity);

/// Return the day-night cycle of the sky (0 to 1, 0.5 at midday) for an hour of the clock (0 to 24). The game
/// divides a day into six stages of four hours, and the sky turns one sixth of a turn in each stage.
[[nodiscard]] float DayNightCycleOfHour(float hour);

/// The light of the sky at one time of day.
struct SkyState
{
	float dayNightCycle = 0.5f;
	float sunAngle = 90.0f; ///< Degrees: 0 at sunrise, 90 at midday, 180 at sunset.
	float dayNightMix = 0.0f;
	float sunsetMix = 0.0f;
	float nightMix = 0.0f;
	float dayAmount = 1.0f;
	float sunsetAmount = 0.0f;
	float nightAmount = 0.0f;
	SkyKey mixed;                ///< The values of the time of day, blended from midday, sunset and night.
	bool moonActive = false;     ///< At night the moon is the light of the scene, and the sun has no light.
	float lightPitch = 90.0f;    ///< Degrees about the axis of the sun path for the light of the scene.
	float shadowStrength = 0.8f; ///< The strength of the shadows of the light of the scene.
};

/// Blend the three times of day of the sky for a day-night cycle, as the procedural sky of the game does in the
/// open world (not in a cave, the crypt or the title screen).
[[nodiscard]] SkyState EvaluateSky(const SkyProfile& profile, float dayNightCycle);

/// Return the part of the full fog density for a camera at a height. The fog is thinner when the camera is high.
[[nodiscard]] float FogHeightScale(float cameraHeight);

/// Return the fog density (exponential squared) for the sky state and a camera height.
[[nodiscard]] float FogDensity(const SkyProfile& profile, const SkyState& state, float cameraHeight);

/// Return the part of the colour of a surface that stays after the fog, for a density and a depth from the eye.
[[nodiscard]] float FogVisibility(float density, float depth);

/// Return the direction in which the light of the sky travels. `earth` is the world rotation of the parent of the
/// sun path; the light turns `pitchDegrees` about the x axis of that parent.
[[nodiscard]] Vec3 LightTravelDirection(const Quaternion& earth, float pitchDegrees);

/// The light that a surface gets from the ambient gradient of the sky, for each direction of its normal. The value
/// for a normal with the up component `y` is `c0 + c1 * y + c2 * (3 * y * y - 1)`.
struct AmbientGradient
{
	std::array<Rgb, 3> coefficients {};
};

/// Make the ambient light of a three-colour gradient (sky above, equator at the sides, ground below). Unity puts
/// the gradient in second order spherical harmonics and lights a surface with their cosine convolution.
[[nodiscard]] AmbientGradient TrilightAmbient(const Rgb& sky, const Rgb& equator, const Rgb& ground);

/// Return the ambient light of a surface with a normal that has the up component `normalY`.
[[nodiscard]] Rgb EvaluateAmbient(const AmbientGradient& ambient, float normalY);

/// Return the weights of the day, sunset and night reflection cubemaps. The weights add to 1.
[[nodiscard]] std::array<float, 3> ReflectionWeights(const SkyState& state);

/// The tone mappers that the editor has.
enum class Tonemapper : int
{
	None,       ///< The game: no tone mapping. The screen clips colours above 1.
	Neutral,    ///< The neutral curve of URP.
	AcesFitted, ///< An approximation of ACES. The editor used this before it read the light of the game.
};

[[nodiscard]] Rgb Tonemap(Tonemapper mapper, const Rgb& colour);

/// The colour grading of URP with the overrides that the game uses.
struct ColourGrading
{
	float exposure = 0.0f;   ///< EV.
	float contrast = 0.0f;   ///< -100 to 100.
	float saturation = 0.0f; ///< -100 to 100.
	Rgb colourFilter {1.0f, 1.0f, 1.0f};
};

/// Grade a linear HDR colour as the colour grading of URP does: the exposure, the contrast in a log space, the colour
/// filter and the saturation.
[[nodiscard]] Rgb GradeColour(const ColourGrading& grading, const Rgb& colour);

/// Return the vignette factor (0 to 1) of URP at a point of the screen (0 to 1 on each side).
[[nodiscard]] float VignetteFactor(const VignetteData& vignette, float u, float v, float aspect);

} // namespace moa::lighting
