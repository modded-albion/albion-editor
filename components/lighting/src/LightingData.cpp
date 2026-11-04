/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/lighting/LightingData.h"

#include <moa/common/BinaryReader.h>
#include <moa/unityfs/Objects.h>

namespace moa::lighting
{

namespace
{
constexpr size_t k_RenderSettingsSize = 333;
constexpr size_t k_LightSize = 280;
constexpr size_t k_SkyProfileSize = 1312;
constexpr size_t k_SkyKeySize = 152;
constexpr size_t k_VolumeSize = 28;
constexpr size_t k_ColourAdjustmentsSize = 56;
constexpr size_t k_BloomSize = 124;
constexpr size_t k_TonemappingSize = 76;
constexpr size_t k_VignetteSize = 60;

[[nodiscard]] Colour ReadColour(BinaryReader& reader)
{
	Colour colour {};
	for (auto& channel : colour)
	{
		channel = reader.Read<float>();
	}
	return colour;
}

/// Read a bool that Unity aligns to four bytes.
[[nodiscard]] bool ReadAlignedBool(BinaryReader& reader)
{
	const bool value = reader.Read<uint8_t>() != 0;
	reader.Align(4);
	return value;
}

[[nodiscard]] Result<void> CheckSize(std::span<const std::byte> data, size_t size, std::string_view name)
{
	if (data.size() != size)
	{
		return MakeError("the {} has {} bytes, but the layout of this Unity version has {}", name, data.size(), size);
	}
	return {};
}

[[nodiscard]] Result<void> CheckRead(const BinaryReader& reader, std::string_view name)
{
	if (reader.Failed())
	{
		return MakeError("the {} is shorter than its layout", name);
	}
	if (reader.Remaining() != 0)
	{
		return MakeError("the layout of the {} leaves {} of {} bytes", name, reader.Remaining(), reader.Size());
	}
	return {};
}

[[nodiscard]] VolumeParameter<float> ReadFloatParameter(BinaryReader& reader)
{
	VolumeParameter<float> parameter;
	parameter.overrides = ReadAlignedBool(reader);
	parameter.value = reader.Read<float>();
	return parameter;
}

[[nodiscard]] VolumeParameter<int32_t> ReadIntParameter(BinaryReader& reader)
{
	VolumeParameter<int32_t> parameter;
	parameter.overrides = ReadAlignedBool(reader);
	parameter.value = reader.Read<int32_t>();
	return parameter;
}

[[nodiscard]] VolumeParameter<bool> ReadBoolParameter(BinaryReader& reader)
{
	VolumeParameter<bool> parameter;
	parameter.overrides = ReadAlignedBool(reader);
	parameter.value = ReadAlignedBool(reader);
	return parameter;
}

[[nodiscard]] VolumeParameter<Colour> ReadColourParameter(BinaryReader& reader)
{
	VolumeParameter<Colour> parameter;
	parameter.overrides = ReadAlignedBool(reader);
	parameter.value = ReadColour(reader);
	return parameter;
}

/// Read the values of one time of day of the procedural sky. The key ends with the colour of the districts, which
/// the editor does not use.
[[nodiscard]] SkyKey ReadSkyKey(BinaryReader& reader)
{
	SkyKey key;
	key.sunColour = ReadColour(reader);
	key.sunTemperature = reader.Read<float>();
	key.sunIntensity = reader.Read<float>();
	key.moonColour = ReadColour(reader);
	key.moonTemperature = reader.Read<float>();
	key.moonIntensity = reader.Read<float>();
	key.reflectionIntensity = reader.Read<float>();
	key.ambientSky = ReadColour(reader);
	key.ambientEquator = ReadColour(reader);
	key.ambientGround = ReadColour(reader);
	key.fogColour = ReadColour(reader);
	key.exposure = reader.Read<float>();
	key.contrast = reader.Read<float>();
	key.saturation = reader.Read<float>();
	key.bloomThreshold = reader.Read<float>();
	key.bloomIntensity = reader.Read<float>();
	static_cast<void>(ReadColour(reader));
	return key;
}
} // namespace

Result<RenderSettings> ReadRenderSettings(std::span<const std::byte> data)
{
	if (auto checked = CheckSize(data, k_RenderSettingsSize, "RenderSettings"); !checked)
	{
		return checked.GetError();
	}
	BinaryReader reader(data);
	RenderSettings settings;
	settings.fog = ReadAlignedBool(reader);
	settings.fogColour = ReadColour(reader);
	settings.fogMode = static_cast<FogMode>(reader.Read<int32_t>());
	settings.fogDensity = reader.Read<float>();
	settings.linearFogStart = reader.Read<float>();
	settings.linearFogEnd = reader.Read<float>();
	settings.ambientSky = ReadColour(reader);
	settings.ambientEquator = ReadColour(reader);
	settings.ambientGround = ReadColour(reader);
	settings.ambientIntensity = reader.Read<float>();
	settings.ambientMode = static_cast<AmbientMode>(reader.Read<int32_t>());
	static_cast<void>(ReadColour(reader)); // The shadow colour of the subtractive light mode.
	settings.skybox = unityfs::ReadPPtr(reader);
	reader.Skip(3 * 4);                           // The strengths of the halo and the flares, and the fade speed.
	static_cast<void>(unityfs::ReadPPtr(reader)); // The halo texture.
	static_cast<void>(unityfs::ReadPPtr(reader)); // The spot cookie.
	settings.defaultReflectionMode = reader.Read<int32_t>();
	settings.reflectionResolution = reader.Read<int32_t>();
	settings.reflectionBounces = reader.Read<int32_t>();
	settings.reflectionIntensity = reader.Read<float>();
	settings.customReflection = unityfs::ReadPPtr(reader);
	for (auto& coefficient : settings.ambientProbe)
	{
		coefficient = reader.Read<float>();
	}
	static_cast<void>(unityfs::ReadPPtr(reader)); // The reflection that Unity made from the skybox.
	settings.sun = unityfs::ReadPPtr(reader);
	static_cast<void>(ReadColour(reader));     // The colour of the indirect specular light.
	static_cast<void>(reader.Read<uint8_t>()); // The radiance of the ambient probe.
	if (auto checked = CheckRead(reader, "RenderSettings"); !checked)
	{
		return checked.GetError();
	}
	return settings;
}

Result<LightData> ReadLight(std::span<const std::byte> data)
{
	if (auto checked = CheckSize(data, k_LightSize, "Light"); !checked)
	{
		return checked.GetError();
	}
	// The editor reads only some fields of the light, at their positions in the layout of Unity 6000.5.
	constexpr size_t k_ShadowsAt = 60;
	constexpr size_t k_BounceAt = 232;
	BinaryReader reader(data);
	LightData light;
	light.gameObject = unityfs::ReadPPtr(reader);
	light.enabled = ReadAlignedBool(reader);
	light.type = static_cast<LightType>(reader.Read<int32_t>());
	light.colour = ReadColour(reader);
	light.intensity = reader.Read<float>();
	light.range = reader.Read<float>();
	reader.Seek(k_ShadowsAt);
	light.shadows = reader.Read<int32_t>();
	reader.Skip(2 * 4); // The resolution of the shadow map, and the custom resolution.
	light.shadowStrength = reader.Read<float>();
	light.shadowBias = reader.Read<float>();
	light.shadowNormalBias = reader.Read<float>();
	reader.Seek(k_BounceAt);
	static_cast<void>(reader.Read<float>()); // The intensity of the bounced light.
	light.colourTemperature = reader.Read<float>();
	light.useColourTemperature = reader.Read<uint8_t>() != 0;
	if (reader.Failed())
	{
		return MakeError("the Light is shorter than its layout");
	}
	return light;
}

Result<SkyProfile> ReadSkyProfile(std::span<const std::byte> scriptData)
{
	if (auto checked = CheckSize(scriptData, k_SkyProfileSize, "procedural sky"); !checked)
	{
		return checked.GetError();
	}
	// The positions of the fields that the editor uses, in the order of the script.
	constexpr size_t k_CycleAt = 52;
	constexpr size_t k_ShadowStrengthAt = 76;
	constexpr size_t k_AnimateAt = 84;
	constexpr size_t k_RenderFogAt = 92;
	constexpr size_t k_MiddayAt = 724;
	constexpr size_t k_GlobalVolumeAt = 1216;

	BinaryReader reader(scriptData);
	SkyProfile profile;
	profile.reflectionDay = unityfs::ReadPPtr(reader);
	profile.reflectionSunset = unityfs::ReadPPtr(reader);
	profile.reflectionNight = unityfs::ReadPPtr(reader);
	reader.Seek(k_CycleAt);
	profile.dayNightCycle = reader.Read<float>();
	reader.Seek(k_ShadowStrengthAt);
	profile.shadowStrengthMax = reader.Read<float>();
	reader.Seek(k_AnimateAt);
	profile.animateDayNightCycle = ReadAlignedBool(reader);
	reader.Seek(k_RenderFogAt);
	profile.renderFog = ReadAlignedBool(reader);
	profile.maxFogDensity = reader.Read<float>();
	reader.Seek(k_MiddayAt);
	profile.midday = ReadSkyKey(reader);
	profile.sunset = ReadSkyKey(reader);
	profile.night = ReadSkyKey(reader);
	if (reader.Position() != k_MiddayAt + 3 * k_SkyKeySize)
	{
		return MakeError("the times of day of the procedural sky do not have the layout of this Unity version");
	}
	reader.Seek(k_GlobalVolumeAt);
	profile.globalVolume = unityfs::ReadPPtr(reader);
	profile.sunRotater = unityfs::ReadPPtr(reader);
	static_cast<void>(unityfs::ReadPPtr(reader)); // The object that shows the sun in the sky.
	profile.sunLight = unityfs::ReadPPtr(reader);
	static_cast<void>(unityfs::ReadPPtr(reader)); // The object that shows the moon in the sky.
	profile.moonLight = unityfs::ReadPPtr(reader);
	profile.skyboxMaterial = unityfs::ReadPPtr(reader);
	profile.earthAngle = unityfs::ReadPPtr(reader);
	if (auto checked = CheckRead(reader, "procedural sky"); !checked)
	{
		return checked.GetError();
	}
	return profile;
}

Result<VolumeData> ReadVolume(std::span<const std::byte> scriptData)
{
	if (auto checked = CheckSize(scriptData, k_VolumeSize, "Volume"); !checked)
	{
		return checked.GetError();
	}
	BinaryReader reader(scriptData);
	VolumeData volume;
	volume.isGlobal = ReadAlignedBool(reader);
	volume.priority = reader.Read<float>();
	volume.blendDistance = reader.Read<float>();
	volume.weight = reader.Read<float>();
	volume.profile = unityfs::ReadPPtr(reader);
	if (auto checked = CheckRead(reader, "Volume"); !checked)
	{
		return checked.GetError();
	}
	return volume;
}

Result<std::vector<unityfs::PPtr>> ReadVolumeProfile(std::span<const std::byte> scriptData)
{
	BinaryReader reader(scriptData);
	const auto count = reader.Read<int32_t>();
	if (count < 0 || static_cast<size_t>(count) * 12 > reader.Remaining())
	{
		return MakeError("the VolumeProfile has {} components, which do not fit its {} bytes", count, scriptData.size());
	}
	std::vector<unityfs::PPtr> components;
	components.reserve(static_cast<size_t>(count));
	for (int32_t i = 0; i < count; ++i)
	{
		components.push_back(unityfs::ReadPPtr(reader));
	}
	if (auto checked = CheckRead(reader, "VolumeProfile"); !checked)
	{
		return checked.GetError();
	}
	return components;
}

Result<ColourAdjustments> ReadColourAdjustments(std::span<const std::byte> scriptData)
{
	if (auto checked = CheckSize(scriptData, k_ColourAdjustmentsSize, "ColorAdjustments"); !checked)
	{
		return checked.GetError();
	}
	BinaryReader reader(scriptData);
	ColourAdjustments adjustments;
	adjustments.active = ReadAlignedBool(reader);
	adjustments.postExposure = ReadFloatParameter(reader);
	adjustments.contrast = ReadFloatParameter(reader);
	adjustments.colourFilter = ReadColourParameter(reader);
	adjustments.hueShift = ReadFloatParameter(reader);
	adjustments.saturation = ReadFloatParameter(reader);
	if (auto checked = CheckRead(reader, "ColorAdjustments"); !checked)
	{
		return checked.GetError();
	}
	return adjustments;
}

Result<BloomData> ReadBloom(std::span<const std::byte> scriptData)
{
	if (auto checked = CheckSize(scriptData, k_BloomSize, "Bloom"); !checked)
	{
		return checked.GetError();
	}
	BinaryReader reader(scriptData);
	BloomData bloom;
	bloom.active = ReadAlignedBool(reader);
	static_cast<void>(ReadIntParameter(reader)); // A parameter of this Unity version that the editor does not use.
	bloom.threshold = ReadFloatParameter(reader);
	bloom.intensity = ReadFloatParameter(reader);
	bloom.scatter = ReadFloatParameter(reader);
	bloom.clamp = ReadFloatParameter(reader);
	bloom.tint = ReadColourParameter(reader);
	bloom.highQualityFiltering = ReadBoolParameter(reader);
	static_cast<void>(ReadIntParameter(reader)); // The filter.
	static_cast<void>(ReadIntParameter(reader)); // The first downscale.
	bloom.maxIterations = ReadIntParameter(reader);
	static_cast<void>(ReadAlignedBool(reader)); // The dirt texture: its override, its reference and its dimension.
	static_cast<void>(unityfs::ReadPPtr(reader));
	static_cast<void>(reader.Read<int32_t>());
	static_cast<void>(ReadFloatParameter(reader)); // The dirt intensity.
	if (auto checked = CheckRead(reader, "Bloom"); !checked)
	{
		return checked.GetError();
	}
	return bloom;
}

Result<TonemappingData> ReadTonemapping(std::span<const std::byte> scriptData)
{
	if (auto checked = CheckSize(scriptData, k_TonemappingSize, "Tonemapping"); !checked)
	{
		return checked.GetError();
	}
	BinaryReader reader(scriptData);
	TonemappingData tonemapping;
	tonemapping.active = ReadAlignedBool(reader);
	const auto mode = ReadIntParameter(reader);
	tonemapping.mode = {.overrides = mode.overrides, .value = static_cast<TonemappingMode>(mode.value)};
	// The settings of the HDR output and of the ACES presets, which the editor does not use.
	reader.Skip(8 * 8);
	if (auto checked = CheckRead(reader, "Tonemapping"); !checked)
	{
		return checked.GetError();
	}
	return tonemapping;
}

Result<VignetteData> ReadVignette(std::span<const std::byte> scriptData)
{
	if (auto checked = CheckSize(scriptData, k_VignetteSize, "Vignette"); !checked)
	{
		return checked.GetError();
	}
	BinaryReader reader(scriptData);
	VignetteData vignette;
	vignette.active = ReadAlignedBool(reader);
	vignette.colour = ReadColourParameter(reader);
	vignette.centre.overrides = ReadAlignedBool(reader);
	vignette.centre.value = {reader.Read<float>(), reader.Read<float>()};
	vignette.intensity = ReadFloatParameter(reader);
	vignette.smoothness = ReadFloatParameter(reader);
	vignette.rounded = ReadBoolParameter(reader);
	if (auto checked = CheckRead(reader, "Vignette"); !checked)
	{
		return checked.GetError();
	}
	return vignette;
}

} // namespace moa::lighting
