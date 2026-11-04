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
#include <moa/unityfs/SerializedFile.h>

namespace moa::lighting
{

// The readers of the light data of a Unity 6000.5 scene, without type trees. Each reader makes sure that it used all
// the bytes of the object (or of the script fields), so that a changed layout gives an error and not wrong values.

/// An RGBA colour as Unity keeps it in a scene: the colour that the user picked, not linear.
using Colour = std::array<float, 4>;

/// How Unity computes the ambient light (`AmbientMode`).
enum class AmbientMode : int32_t
{
	Skybox = 0,
	Trilight = 1,
	Flat = 3,
	Custom = 4,
};

/// How the fog increases with the distance (`FogMode`).
enum class FogMode : int32_t
{
	Linear = 1,
	Exponential = 2,
	ExponentialSquared = 3,
};

/// The `RenderSettings` object of a scene: the ambient light, the fog and the reflections of the sky.
struct RenderSettings
{
	bool fog = false;
	Colour fogColour {0.5f, 0.5f, 0.5f, 1.0f};
	FogMode fogMode = FogMode::ExponentialSquared;
	float fogDensity = 0.01f;
	float linearFogStart = 0.0f;
	float linearFogEnd = 300.0f;
	Colour ambientSky {0.212f, 0.227f, 0.259f, 1.0f};
	Colour ambientEquator {0.114f, 0.125f, 0.133f, 1.0f};
	Colour ambientGround {0.047f, 0.043f, 0.035f, 1.0f};
	float ambientIntensity = 1.0f;
	AmbientMode ambientMode = AmbientMode::Skybox;
	unityfs::PPtr skybox;
	int32_t defaultReflectionMode = 0; ///< 0: the reflection of the skybox; 1: the custom cubemap.
	int32_t reflectionResolution = 128;
	int32_t reflectionBounces = 1;
	float reflectionIntensity = 1.0f;
	unityfs::PPtr customReflection;
	std::array<float, 27> ambientProbe {}; ///< The spherical harmonics (L2) of the baked ambient light.
	unityfs::PPtr sun;
};

/// Read a `RenderSettings` object (class 104).
[[nodiscard]] Result<RenderSettings> ReadRenderSettings(std::span<const std::byte> data);

/// The type of a `Light` component.
enum class LightType : int32_t
{
	Spot = 0,
	Directional = 1,
	Point = 2,
	Area = 3,
};

/// The fields of a `Light` component (class 108) that the editor uses.
struct LightData
{
	unityfs::PPtr gameObject;
	bool enabled = false;
	LightType type = LightType::Directional;
	Colour colour {1.0f, 1.0f, 1.0f, 1.0f};
	float intensity = 1.0f;
	float range = 10.0f;
	int32_t shadows = 0; ///< 0: none; 1: hard; 2: soft.
	float shadowStrength = 1.0f;
	float shadowBias = 0.05f;
	float shadowNormalBias = 0.4f;
	float colourTemperature = 6570.0f; ///< Kelvin.
	bool useColourTemperature = false;
};

/// Read a `Light` component.
[[nodiscard]] Result<LightData> ReadLight(std::span<const std::byte> data);

/// The light of one time of day in the procedural sky of the game (`Marcos_Procedural_Sky`).
struct SkyKey
{
	Colour sunColour {1.0f, 1.0f, 1.0f, 1.0f};
	float sunTemperature = 6570.0f;
	float sunIntensity = 1.0f;
	Colour moonColour {0.0f, 0.0f, 0.0f, 0.0f};
	float moonTemperature = 6570.0f;
	float moonIntensity = 0.0f;
	float reflectionIntensity = 1.0f;
	Colour ambientSky {0.0f, 0.0f, 0.0f, 0.0f};
	Colour ambientEquator {0.0f, 0.0f, 0.0f, 0.0f};
	Colour ambientGround {0.0f, 0.0f, 0.0f, 0.0f};
	Colour fogColour {0.0f, 0.0f, 0.0f, 0.0f}; ///< The alpha scales the fog density.
	float exposure = 0.0f;                     ///< The post exposure in EV.
	float contrast = 0.0f;                     ///< -100 to 100.
	float saturation = 0.0f;                   ///< -100 to 100.
	float bloomThreshold = 0.9f;
	float bloomIntensity = 0.0f;
};

/// The serialized fields of the procedural sky of the game (`Marcos_Procedural_Sky`). The sky sets the sun, the
/// moon, the ambient light, the fog, the reflections and the post-processing from the time of day.
struct SkyProfile
{
	unityfs::PPtr reflectionDay;
	unityfs::PPtr reflectionSunset;
	unityfs::PPtr reflectionNight;
	float dayNightCycle = 0.5f; ///< 0 to 1 for a full day; 0.5 is midday.
	bool animateDayNightCycle = false;
	bool renderFog = true;
	float maxFogDensity = 0.0f;
	float shadowStrengthMax = 1.0f;
	SkyKey midday;
	SkyKey sunset;
	SkyKey night;
	unityfs::PPtr globalVolume;
	unityfs::PPtr sunRotater;
	unityfs::PPtr sunLight;
	unityfs::PPtr moonLight;
	unityfs::PPtr skyboxMaterial;
	unityfs::PPtr earthAngle;
};

/// Read the script fields of a `Marcos_Procedural_Sky` MonoBehaviour. `scriptData` starts at the first field of the
/// script, after the header of the MonoBehaviour.
[[nodiscard]] Result<SkyProfile> ReadSkyProfile(std::span<const std::byte> scriptData);

/// The fields of a `Volume` component (URP) that choose its profile and its effect.
struct VolumeData
{
	bool isGlobal = false;
	float priority = 0.0f;
	float blendDistance = 0.0f;
	float weight = 1.0f;
	unityfs::PPtr profile;
};

/// Read the script fields of a `UnityEngine.Rendering.Volume` MonoBehaviour.
[[nodiscard]] Result<VolumeData> ReadVolume(std::span<const std::byte> scriptData);

/// Read the script fields of a `VolumeProfile`: the volume components (the overrides) that it holds.
[[nodiscard]] Result<std::vector<unityfs::PPtr>> ReadVolumeProfile(std::span<const std::byte> scriptData);

/// One parameter of a volume component: the value, and whether the component overrides the value below it.
template <typename T>
struct VolumeParameter
{
	bool overrides = false;
	T value {};
};

/// The `ColorAdjustments` override of URP.
struct ColourAdjustments
{
	bool active = true;
	VolumeParameter<float> postExposure;
	VolumeParameter<float> contrast;
	VolumeParameter<Colour> colourFilter {.overrides = false, .value = {1.0f, 1.0f, 1.0f, 1.0f}};
	VolumeParameter<float> hueShift;
	VolumeParameter<float> saturation;
};

/// The `Bloom` override of URP.
struct BloomData
{
	bool active = true;
	VolumeParameter<float> threshold {.overrides = false, .value = 0.9f};
	VolumeParameter<float> intensity;
	VolumeParameter<float> scatter {.overrides = false, .value = 0.7f};
	VolumeParameter<float> clamp {.overrides = false, .value = 65472.0f};
	VolumeParameter<Colour> tint {.overrides = false, .value = {1.0f, 1.0f, 1.0f, 1.0f}};
	VolumeParameter<bool> highQualityFiltering;
	VolumeParameter<int32_t> maxIterations {.overrides = false, .value = 6};
};

/// The tone mappers of URP (`TonemappingMode`).
enum class TonemappingMode : int32_t
{
	None = 0,
	Neutral = 1,
	Aces = 2,
};

/// The `Tonemapping` override of URP.
struct TonemappingData
{
	bool active = true;
	VolumeParameter<TonemappingMode> mode;
};

/// The `Vignette` override of URP.
struct VignetteData
{
	bool active = true;
	VolumeParameter<Colour> colour {.overrides = false, .value = {0.0f, 0.0f, 0.0f, 1.0f}};
	VolumeParameter<std::array<float, 2>> centre {.overrides = false, .value = {0.5f, 0.5f}};
	VolumeParameter<float> intensity;
	VolumeParameter<float> smoothness {.overrides = false, .value = 0.2f};
	VolumeParameter<bool> rounded;
};

/// Read the script fields of the URP volume components that the editor uses.
[[nodiscard]] Result<ColourAdjustments> ReadColourAdjustments(std::span<const std::byte> scriptData);
[[nodiscard]] Result<BloomData> ReadBloom(std::span<const std::byte> scriptData);
[[nodiscard]] Result<TonemappingData> ReadTonemapping(std::span<const std::byte> scriptData);
[[nodiscard]] Result<VignetteData> ReadVignette(std::span<const std::byte> scriptData);

} // namespace moa::lighting
