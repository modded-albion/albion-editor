/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <cmath>
#include <cstring>

#include <array>
#include <numbers>
#include <string_view>
#include <vector>

#include <glm/geometric.hpp>
#include <glm/vec4.hpp>
#include <gtest/gtest.h>
#include <moa/lighting/LightingData.h>
#include <moa/lighting/LightingMath.h>
#include <moa/unitymesh/UnityTexture.h>

#include "ECS/Systems/LightingRules.h"
#include "Graphics/ShadowMap.h"
#include "Resources/ResourceTypes.h"

using namespace moa::lighting;

namespace
{
/// Write the fields of a fixture in the little-endian layout of Unity.
class Writer
{
public:
	template <typename T>
	void Put(T value)
	{
		const auto at = _bytes.size();
		_bytes.resize(at + sizeof(T));
		std::memcpy(_bytes.data() + at, &value, sizeof(T));
	}
	void Float(float value) { Put(value); }
	void Int(int32_t value) { Put(value); }
	void Bool(bool value)
	{
		Put(static_cast<uint8_t>(value ? 1 : 0));
		Align();
	}
	void Colour(std::array<float, 4> colour)
	{
		for (const float channel : colour)
		{
			Float(channel);
		}
	}
	void PPtr(int32_t file, int64_t path)
	{
		Int(file);
		Put(path);
	}
	void String(std::string_view text)
	{
		Int(static_cast<int32_t>(text.size()));
		for (const char c : text)
		{
			Put(c);
		}
		Align();
	}
	void Zeros(size_t count) { _bytes.resize(_bytes.size() + count); }
	void PadTo(size_t size) { _bytes.resize(size); }
	void Align() { _bytes.resize((_bytes.size() + 3) / 4 * 4); }
	[[nodiscard]] size_t Size() const { return _bytes.size(); }
	[[nodiscard]] const std::vector<std::byte>& Bytes() const { return _bytes; }

private:
	std::vector<std::byte> _bytes;
};

/// Write one time of day of the procedural sky. Each field gets a value from `base` so that the test can find it.
void WriteSkyKey(Writer& writer, float base)
{
	writer.Colour({base, base + 0.01f, base + 0.02f, 1.0f}); // The sun colour.
	writer.Float(6000.0f + base);                            // The sun temperature.
	writer.Float(8.0f + base);                               // The sun intensity.
	writer.Colour({0.1f, 0.2f, 0.3f, 0.0f});                 // The moon colour.
	writer.Float(7000.0f);
	writer.Float(12.0f + base);
	writer.Float(1.0f);                                 // The reflection intensity.
	writer.Colour({0.0f, 0.9f, 2.0f + base, 0.0f});     // The ambient sky.
	writer.Colour({0.2f, 0.8f, 1.2f, 0.0f});            // The ambient equator.
	writer.Colour({0.5f, 1.0f, 0.7f, 0.0f});            // The ambient ground.
	writer.Colour({0.67f, 0.91f, 0.96f, 0.15f + base}); // The fog.
	writer.Float(-0.35f - base);                        // The exposure.
	writer.Float(base * 10.0f);                         // The contrast.
	writer.Float(10.0f);                                // The saturation.
	writer.Float(0.5f);                                 // The bloom threshold.
	writer.Float(0.3f + base);                          // The bloom intensity.
	writer.Colour({0.25f, 0.25f, 0.25f, 0.09f});        // The colour of the districts.
}

[[nodiscard]] SkyProfile MakeProfile()
{
	SkyProfile profile;
	profile.renderFog = true;
	profile.maxFogDensity = 0.0133f;
	profile.midday.sunIntensity = 8.0f;
	profile.midday.fogColour = {0.67f, 0.91f, 0.96f, 0.149f};
	profile.midday.exposure = -0.35f;
	profile.sunset.sunIntensity = 12.0f;
	profile.sunset.fogColour = {0.5f, 0.26f, 0.18f, 0.72f};
	profile.sunset.exposure = -0.5f;
	profile.night.sunIntensity = 0.0f;
	profile.night.moonIntensity = 12.0f;
	profile.night.exposure = 0.0f;
	return profile;
}
} // namespace

TEST(LightingData, ReadsRenderSettings)
{
	Writer writer;
	writer.Bool(true);
	writer.Colour({0.69f, 0.63f, 0.64f, 0.12f});
	writer.Int(3);
	writer.Float(0.0015f);
	writer.Float(0.0f);
	writer.Float(300.0f);
	writer.Colour({0.0f, 0.45f, 1.0f, 0.0f});
	writer.Colour({0.09f, 0.44f, 0.6f, 0.0f});
	writer.Colour({0.25f, 0.52f, 0.34f, 0.0f});
	writer.Float(1.0f);
	writer.Int(1);
	writer.Colour({0.42f, 0.48f, 0.63f, 1.0f});
	writer.PPtr(0, 0); // The skybox.
	writer.Zeros(3 * 4);
	writer.PPtr(0, 0);
	writer.PPtr(4, 10001);
	writer.Int(1);
	writer.Int(128);
	writer.Int(1);
	writer.Float(1.0f);
	writer.PPtr(0, 7);
	writer.Zeros(27 * 4);
	writer.PPtr(0, 0);
	writer.PPtr(0, 142766);
	writer.Colour({0.0f, 0.0f, 0.0f, 1.0f});
	writer.Put(uint8_t {0});
	ASSERT_EQ(writer.Size(), 333u);

	auto settings = ReadRenderSettings(writer.Bytes());
	ASSERT_TRUE(settings) << settings.GetError().message;
	EXPECT_TRUE(settings->fog);
	EXPECT_EQ(settings->fogMode, FogMode::ExponentialSquared);
	EXPECT_FLOAT_EQ(settings->fogDensity, 0.0015f);
	EXPECT_EQ(settings->ambientMode, AmbientMode::Trilight);
	EXPECT_FLOAT_EQ(settings->ambientSky[2], 1.0f);
	EXPECT_FLOAT_EQ(settings->ambientGround[1], 0.52f);
	EXPECT_EQ(settings->defaultReflectionMode, 1);
	EXPECT_EQ(settings->customReflection.pathId, 7);
	EXPECT_EQ(settings->sun.pathId, 142766);

	auto shorter = writer.Bytes();
	shorter.pop_back();
	EXPECT_FALSE(ReadRenderSettings(shorter));
}

TEST(LightingData, ReadsTheLightOfTheSun)
{
	Writer writer;
	writer.PPtr(0, 17485);
	writer.Bool(true);
	writer.Int(1);
	writer.Colour({1.0f, 0.96f, 0.86f, 1.0f});
	writer.Float(7.97f);
	writer.Float(10.0f);
	writer.PadTo(60);
	writer.Int(2);
	writer.Int(-1);
	writer.Int(-1);
	writer.Float(0.8f);
	writer.Float(0.05f);
	writer.Float(0.4f);
	writer.PadTo(232);
	writer.Float(1.0f);
	writer.Float(7027.0f);
	writer.Put(uint8_t {1});
	writer.PadTo(280);

	auto light = ReadLight(writer.Bytes());
	ASSERT_TRUE(light) << light.GetError().message;
	EXPECT_EQ(light->gameObject.pathId, 17485);
	EXPECT_TRUE(light->enabled);
	EXPECT_EQ(light->type, LightType::Directional);
	EXPECT_FLOAT_EQ(light->intensity, 7.97f);
	EXPECT_EQ(light->shadows, 2);
	EXPECT_FLOAT_EQ(light->shadowStrength, 0.8f);
	EXPECT_FLOAT_EQ(light->colourTemperature, 7027.0f);
	EXPECT_TRUE(light->useColourTemperature);

	writer.PadTo(284);
	EXPECT_FALSE(ReadLight(writer.Bytes()));
}

TEST(LightingData, ReadsTheProceduralSky)
{
	Writer writer;
	writer.PPtr(2, 3925);
	writer.PPtr(2, 3926);
	writer.PPtr(2, 3927);
	writer.PadTo(52);
	writer.Float(0.38f); // The day-night cycle.
	writer.PadTo(76);
	writer.Float(0.93f); // The largest shadow strength.
	writer.Bool(false);  // The override of the cycle.
	writer.Bool(true);   // The cycle animates.
	writer.Float(0.315f);
	writer.Bool(true); // The sky draws fog.
	writer.Float(0.0133f);
	writer.PadTo(724);
	WriteSkyKey(writer, 0.0f);
	WriteSkyKey(writer, 0.2f);
	WriteSkyKey(writer, 0.4f);
	writer.PadTo(1216);
	writer.PPtr(0, 162161); // The global volume.
	writer.PPtr(0, 12207);  // The object that turns the sun.
	writer.PPtr(0, 43407);
	writer.PPtr(0, 142766); // The sun light.
	writer.PPtr(0, 42493);
	writer.PPtr(0, 142846); // The moon light.
	writer.PPtr(2, 395);    // The skybox material.
	writer.PPtr(0, 30349);  // The earth angle.
	ASSERT_EQ(writer.Size(), 1312u);

	auto profile = ReadSkyProfile(writer.Bytes());
	ASSERT_TRUE(profile) << profile.GetError().message;
	EXPECT_EQ(profile->reflectionSunset.pathId, 3926);
	EXPECT_FLOAT_EQ(profile->dayNightCycle, 0.38f);
	EXPECT_FLOAT_EQ(profile->shadowStrengthMax, 0.93f);
	EXPECT_TRUE(profile->animateDayNightCycle);
	EXPECT_TRUE(profile->renderFog);
	EXPECT_FLOAT_EQ(profile->maxFogDensity, 0.0133f);
	EXPECT_FLOAT_EQ(profile->midday.sunIntensity, 8.0f);
	EXPECT_FLOAT_EQ(profile->sunset.sunIntensity, 8.2f);
	EXPECT_FLOAT_EQ(profile->night.moonIntensity, 12.4f);
	EXPECT_FLOAT_EQ(profile->night.ambientSky[2], 2.4f);
	EXPECT_FLOAT_EQ(profile->sunset.fogColour[3], 0.35f);
	EXPECT_FLOAT_EQ(profile->midday.exposure, -0.35f);
	EXPECT_FLOAT_EQ(profile->sunset.bloomIntensity, 0.5f);
	EXPECT_EQ(profile->globalVolume.pathId, 162161);
	EXPECT_EQ(profile->sunLight.pathId, 142766);
	EXPECT_EQ(profile->moonLight.pathId, 142846);
	EXPECT_EQ(profile->skyboxMaterial.fileId, 2);
	EXPECT_EQ(profile->earthAngle.pathId, 30349);

	writer.PadTo(1308);
	EXPECT_FALSE(ReadSkyProfile(writer.Bytes()));
}

TEST(LightingData, ReadsVolumesAndTheirComponents)
{
	Writer volume;
	volume.Bool(false);
	volume.Float(2.0f);
	volume.Float(0.0f);
	volume.Float(1.0f);
	volume.PPtr(2, 21438);
	auto read = ReadVolume(volume.Bytes());
	ASSERT_TRUE(read) << read.GetError().message;
	EXPECT_FALSE(read->isGlobal);
	EXPECT_FLOAT_EQ(read->priority, 2.0f);
	EXPECT_EQ(read->profile.pathId, 21438);

	Writer profile;
	profile.Int(2);
	profile.PPtr(0, 21414);
	profile.PPtr(0, 21415);
	auto components = ReadVolumeProfile(profile.Bytes());
	ASSERT_TRUE(components) << components.GetError().message;
	ASSERT_EQ(components->size(), 2u);
	EXPECT_EQ((*components)[1].pathId, 21415);
	Writer wrongCount;
	wrongCount.Int(3);
	wrongCount.PPtr(0, 1);
	EXPECT_FALSE(ReadVolumeProfile(wrongCount.Bytes()));

	Writer adjustments;
	adjustments.Bool(true);
	adjustments.Bool(true);
	adjustments.Float(-0.35f);
	adjustments.Bool(true);
	adjustments.Float(5.0f);
	adjustments.Bool(false);
	adjustments.Colour({1.0f, 1.0f, 1.0f, 1.0f});
	adjustments.Bool(false);
	adjustments.Float(0.0f);
	adjustments.Bool(true);
	adjustments.Float(10.0f);
	auto colour = ReadColourAdjustments(adjustments.Bytes());
	ASSERT_TRUE(colour) << colour.GetError().message;
	EXPECT_TRUE(colour->postExposure.overrides);
	EXPECT_FLOAT_EQ(colour->postExposure.value, -0.35f);
	EXPECT_FLOAT_EQ(colour->contrast.value, 5.0f);
	EXPECT_FALSE(colour->colourFilter.overrides);
	EXPECT_FLOAT_EQ(colour->saturation.value, 10.0f);

	Writer bloom;
	bloom.Bool(true);
	bloom.Bool(false); // A parameter that the editor does not use.
	bloom.Int(1);
	bloom.Bool(true);
	bloom.Float(0.9f);
	bloom.Bool(true);
	bloom.Float(0.325f);
	bloom.Bool(true);
	bloom.Float(0.7f);
	bloom.Bool(false);
	bloom.Float(65472.0f);
	bloom.Bool(false);
	bloom.Colour({1.0f, 1.0f, 1.0f, 1.0f});
	bloom.Bool(false);
	bloom.Bool(false);
	bloom.Bool(false);
	bloom.Int(0);
	bloom.Bool(false);
	bloom.Int(0);
	bloom.Bool(false);
	bloom.Int(6);
	bloom.Bool(false);
	bloom.PPtr(0, 0);
	bloom.Int(1);
	bloom.Bool(false);
	bloom.Float(0.0f);
	auto bloomData = ReadBloom(bloom.Bytes());
	ASSERT_TRUE(bloomData) << bloomData.GetError().message;
	EXPECT_FLOAT_EQ(bloomData->threshold.value, 0.9f);
	EXPECT_FLOAT_EQ(bloomData->intensity.value, 0.325f);
	EXPECT_FLOAT_EQ(bloomData->scatter.value, 0.7f);
	EXPECT_EQ(bloomData->maxIterations.value, 6);

	Writer tonemapping;
	tonemapping.Bool(true);
	tonemapping.Bool(true);
	tonemapping.Int(2);
	tonemapping.Zeros(8 * 8);
	auto mapper = ReadTonemapping(tonemapping.Bytes());
	ASSERT_TRUE(mapper) << mapper.GetError().message;
	EXPECT_TRUE(mapper->mode.overrides);
	EXPECT_EQ(mapper->mode.value, TonemappingMode::Aces);

	Writer vignette;
	vignette.Bool(true);
	vignette.Bool(true);
	vignette.Colour({0.0f, 0.0f, 0.0f, 1.0f});
	vignette.Bool(true);
	vignette.Float(0.5f);
	vignette.Float(0.5f);
	vignette.Bool(true);
	vignette.Float(0.4f);
	vignette.Bool(true);
	vignette.Float(0.6f);
	vignette.Bool(true);
	vignette.Bool(false);
	auto vignetteData = ReadVignette(vignette.Bytes());
	ASSERT_TRUE(vignetteData) << vignetteData.GetError().message;
	EXPECT_FLOAT_EQ(vignetteData->intensity.value, 0.4f);
	EXPECT_FLOAT_EQ(vignetteData->smoothness.value, 0.6f);
	EXPECT_FALSE(vignetteData->rounded.value);
}

TEST(LightingMath, ChangesColoursToLinear)
{
	EXPECT_FLOAT_EQ(GammaToLinear(0.0f), 0.0f);
	EXPECT_NEAR(GammaToLinear(0.5f), 0.214f, 0.001f);
	EXPECT_NEAR(GammaToLinear(1.0f), 1.0f, 1e-6f);
	EXPECT_NEAR(GammaToLinear(2.0f), std::pow(2.0f, 2.2f), 1e-4f); // HDR colours use a power of 2.2.
	EXPECT_NEAR(LinearToSrgb(GammaToLinear(0.3f)), 0.3f, 1e-5f);
}

TEST(LightingMath, GivesTheColourOfATemperature)
{
	const auto white = ColourTemperatureToRgb(6570.0f);
	EXPECT_FLOAT_EQ(white[0], 1.0f);
	EXPECT_NEAR(white[1], 0.95f, 0.01f);
	EXPECT_NEAR(white[2], 1.0f, 0.01f);

	const auto warm = ColourTemperatureToRgb(2000.0f);
	EXPECT_FLOAT_EQ(warm[0], 1.0f);
	EXPECT_LT(warm[2], warm[1]);
	EXPECT_LT(warm[2], 0.3f);

	const auto cool = ColourTemperatureToRgb(7031.0f);
	EXPECT_NEAR(cool[0], 0.904f, 0.002f);
	EXPECT_NEAR(cool[1], 0.897f, 0.002f);
	EXPECT_FLOAT_EQ(cool[2], 1.0f);

	// Temperatures outside the curve use its ends.
	EXPECT_EQ(ColourTemperatureToRgb(500.0f), ColourTemperatureToRgb(1000.0f));

	const auto light = LightColour({1.0f, 1.0f, 1.0f, 1.0f}, 7031.0f, true, 8.0f);
	EXPECT_NEAR(light[0], 8.0f * cool[0], 1e-4f);
	const auto plain = LightColour({0.5f, 0.5f, 0.5f, 1.0f}, 2000.0f, false, 2.0f);
	EXPECT_NEAR(plain[2], 2.0f * GammaToLinear(0.5f), 1e-5f);
}

TEST(LightingMath, TurnsTheSkyWithTheHour)
{
	EXPECT_FLOAT_EQ(DayNightCycleOfHour(12.0f), 0.5f);
	EXPECT_NEAR(DayNightCycleOfHour(11.0f), 11.0f / 24.0f, 1e-6f);
	EXPECT_FLOAT_EQ(DayNightCycleOfHour(36.0f), 0.5f);
	EXPECT_FLOAT_EQ(DayNightCycleOfHour(-6.0f), 0.75f);

	const auto profile = MakeProfile();
	const auto midday = EvaluateSky(profile, 0.5f);
	EXPECT_FLOAT_EQ(midday.sunAngle, 90.0f);
	EXPECT_NEAR(midday.sunsetMix, 0.0f, 1e-6f);
	EXPECT_FLOAT_EQ(midday.mixed.sunIntensity, 8.0f);
	EXPECT_FLOAT_EQ(midday.mixed.exposure, -0.35f);
	EXPECT_FALSE(midday.moonActive);
	EXPECT_FLOAT_EQ(midday.lightPitch, 90.0f);
	EXPECT_NEAR(midday.dayAmount, 1.0f, 1e-6f);

	// Just after sunrise the sky has nearly the values of the sunset. At sunrise itself the sun has no light yet.
	const auto sunrise = EvaluateSky(profile, 0.26f);
	EXPECT_NEAR(sunrise.sunAngle, 3.6f, 1e-3f);
	EXPECT_FALSE(sunrise.moonActive);
	EXPECT_NEAR(sunrise.mixed.sunIntensity, 8.0f + 4.0f * (1.0f - std::sin(3.6f * std::numbers::pi_v<float> / 180.0f)), 1e-3f);
	EXPECT_GT(sunrise.sunsetAmount, 0.9f);
	EXPECT_TRUE(EvaluateSky(profile, 0.25f).moonActive);

	// At midnight the moon is the light, and the sky has the values of the night.
	const auto midnight = EvaluateSky(profile, 0.0f);
	EXPECT_TRUE(midnight.moonActive);
	EXPECT_FLOAT_EQ(midnight.mixed.sunIntensity, 0.0f);
	EXPECT_NEAR(midnight.mixed.moonIntensity, 12.0f, 1e-4f);
	EXPECT_NEAR(midnight.nightAmount, 1.0f, 1e-4f);
	EXPECT_NEAR(midnight.mixed.exposure, 0.0f, 1e-4f);
	// The fog keeps the alpha of midday at all times.
	EXPECT_FLOAT_EQ(midnight.mixed.fogColour[3], 0.149f);

	// Near sunrise the game turns the light up from the horizon.
	const auto dawn = EvaluateSky(profile, 0.28f);
	EXPECT_GT(dawn.lightPitch, dawn.sunAngle);
	const auto dusk = EvaluateSky(profile, 0.72f);
	EXPECT_LT(dusk.lightPitch, dusk.sunAngle);

	const auto weights = ReflectionWeights(EvaluateSky(profile, 11.0f / 24.0f));
	EXPECT_NEAR(weights[0] + weights[1] + weights[2], 1.0f, 1e-5f);
	EXPECT_GT(weights[0], 0.9f);
}

TEST(LightingMath, MakesTheFogThinnerHigherUp)
{
	EXPECT_FLOAT_EQ(FogHeightScale(0.0f), 0.8f);
	EXPECT_FLOAT_EQ(FogHeightScale(400.0f), 0.5f);
	EXPECT_FLOAT_EQ(FogHeightScale(2000.0f), 0.04f);
	const auto profile = MakeProfile();
	const auto state = EvaluateSky(profile, 0.5f);
	EXPECT_NEAR(FogDensity(profile, state, 400.0f), 0.149f * 0.0133f * 0.5f, 1e-7f);
	EXPECT_FLOAT_EQ(FogVisibility(0.0f, 1000.0f), 1.0f);
	EXPECT_NEAR(FogVisibility(0.0016f, 300.0f), std::exp(-0.48f * 0.48f), 1e-5f);
}

TEST(LightingMath, TurnsTheLightAboutTheSunPath)
{
	const Quaternion identity {0.0f, 0.0f, 0.0f, 1.0f};
	const auto down = LightTravelDirection(identity, 90.0f);
	EXPECT_NEAR(down[0], 0.0f, 1e-6f);
	EXPECT_NEAR(down[1], -1.0f, 1e-6f);
	EXPECT_NEAR(down[2], 0.0f, 1e-6f);
	const auto level = LightTravelDirection(identity, 0.0f);
	EXPECT_NEAR(level[2], 1.0f, 1e-6f);

	// A half turn about the y axis takes +z to -z.
	const Quaternion halfTurn {0.0f, 1.0f, 0.0f, 0.0f};
	EXPECT_NEAR(LightTravelDirection(halfTurn, 0.0f)[2], -1.0f, 1e-6f);
}

TEST(LightingMath, LightsSurfacesWithTheAmbientGradient)
{
	const Rgb grey {0.5f, 0.5f, 0.5f};
	const auto constant = TrilightAmbient(grey, grey, grey);
	for (const float y : {-1.0f, -0.3f, 0.0f, 0.6f, 1.0f})
	{
		EXPECT_NEAR(EvaluateAmbient(constant, y)[0], 0.5f, 1e-3f);
	}

	// A sky light only from above: an up surface gets two thirds of it, a down surface almost none. The second order
	// harmonics give these values to a few percent.
	const auto sky = TrilightAmbient({1.0f, 1.0f, 1.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f});
	EXPECT_NEAR(EvaluateAmbient(sky, 1.0f)[1], 2.0f / 3.0f, 0.04f);
	EXPECT_NEAR(EvaluateAmbient(sky, -1.0f)[1], 0.0f, 0.04f);
	EXPECT_GT(EvaluateAmbient(sky, 0.0f)[1], EvaluateAmbient(sky, -1.0f)[1]);
}

TEST(LightingMath, MapsAndGradesColours)
{
	const Rgb bright {2.0f, 0.5f, 0.0f};
	EXPECT_EQ(Tonemap(Tonemapper::None, bright), (Rgb {1.0f, 0.5f, 0.0f}));
	const auto neutral = Tonemap(Tonemapper::Neutral, bright);
	EXPECT_LT(neutral[0], 1.0f);
	EXPECT_GT(neutral[0], neutral[1]);
	EXPECT_NEAR(Tonemap(Tonemapper::Neutral, {0.0f, 0.0f, 0.0f})[0], 0.0f, 1e-6f);
	EXPECT_NEAR(Tonemap(Tonemapper::AcesFitted, {1.0f, 1.0f, 1.0f})[0], 0.8038f, 1e-3f);

	const Rgb colour {0.2f, 0.4f, 0.1f};
	const auto same = GradeColour({}, colour);
	for (size_t i = 0; i < 3; ++i)
	{
		EXPECT_NEAR(same[i], colour[i], 1e-4f);
	}
	const auto brighter = GradeColour({.exposure = 1.0f}, colour);
	EXPECT_NEAR(brighter[1], 0.8f, 1e-3f);
	const auto grey = GradeColour({.saturation = -100.0f}, colour);
	EXPECT_NEAR(grey[0], grey[1], 1e-5f);
	EXPECT_NEAR(grey[1], grey[2], 1e-5f);
	const auto contrast = GradeColour({.contrast = 50.0f}, colour);
	EXPECT_LT(contrast[2], colour[2]); // Dark colours become darker.

	VignetteData vignette;
	vignette.intensity.value = 0.4f;
	vignette.smoothness.value = 0.6f;
	EXPECT_FLOAT_EQ(VignetteFactor(vignette, 0.5f, 0.5f, 1.6f), 1.0f);
	EXPECT_LT(VignetteFactor(vignette, 0.0f, 0.0f, 1.6f), 0.7f);
}

TEST(UnityTexture, ReadsACubemap)
{
	Writer writer;
	writer.String("Sky");
	writer.Int(0);       // The fallback format.
	writer.Int(2);       // The width.
	writer.Int(2);       // The height.
	writer.Int(16);      // The bytes of one face.
	writer.Int(0);       // The mip levels that the build removed.
	writer.Int(4);       // RGBA32.
	writer.Int(1);       // The mip levels.
	writer.Int(0);       // The flags.
	writer.String("");   // The group of the mip limit.
	writer.Int(0);       // The mip streaming flag.
	writer.Int(0);       // The mip streaming priority.
	writer.Int(6);       // The faces.
	writer.Int(4);       // A cube.
	writer.Zeros(6 * 4); // The sampler.
	writer.Int(0);       // The usage.
	writer.Int(1);       // The colour space.
	writer.Int(0);       // No platform data.
	writer.Int(6 * 16);  // The image data.
	for (int face = 0; face < 6; ++face)
	{
		for (int i = 0; i < 16; ++i)
		{
			writer.Put(static_cast<uint8_t>(face * 10 + i));
		}
	}
	writer.Put(uint64_t {0});
	writer.Int(0);
	writer.String("");
	writer.Int(0); // No source textures.

	auto cubemap = moa::unitymesh::ReadCubemapAsset(writer.Bytes());
	ASSERT_TRUE(cubemap) << cubemap.GetError().message;
	EXPECT_EQ(cubemap->name, "Sky");
	EXPECT_EQ(cubemap->imageCount, 6);
	EXPECT_EQ(cubemap->imageData.size(), 96u);

	auto pixels = moa::unitymesh::DecodeMipToFloat(cubemap->format, 2, 2, std::span(cubemap->imageData).subspan(16, 16));
	ASSERT_TRUE(pixels) << pixels.GetError().message;
	EXPECT_NEAR((*pixels)[0], 10.0f / 255.0f, 1e-5f);

	writer.Int(0);
	EXPECT_FALSE(moa::unitymesh::ReadCubemapAsset(writer.Bytes()));
}

TEST(LightingRules, UsesTheLightOfTheEditorWithoutGameData)
{
	const moa::ecs::components::LightingSettings settings;
	const auto lighting = moa::ecs::systems::EvaluateSceneLighting(nullptr, settings, 100.0f);
	EXPECT_FALSE(lighting.fromGame);
	EXPECT_FALSE(lighting.notes.empty());
	EXPECT_EQ(lighting.tonemapper, Tonemapper::AcesFitted);
	EXPECT_GT(lighting.toLight.y, 0.0f);
}

TEST(LightingRules, LightsTheSceneAtTheHourOfTheSettings)
{
	moa::resources::GameLighting game;
	game.sky = MakeProfile();
	game.sky->midday.sunColour = {1.0f, 1.0f, 1.0f, 1.0f};
	game.sky->midday.ambientSky = {0.0f, 0.9f, 2.0f, 0.0f};
	game.earthRotation = Quaternion {0.0f, 0.0f, 0.0f, 1.0f};
	game.sky->midday.bloomIntensity = 0.3f; // The sky gives the bloom intensity for the time of day.

	moa::ecs::components::LightingSettings settings;
	settings.hour = 12.0f;
	auto lighting = moa::ecs::systems::EvaluateSceneLighting(&game, settings, 100.0f);
	EXPECT_TRUE(lighting.fromGame);
	EXPECT_NEAR(lighting.toLight.y, 1.0f, 1e-5f);
	EXPECT_NEAR(lighting.lightColour.x, 8.0f * ColourTemperatureToRgb(6570.0f)[0], 1e-3f);
	EXPECT_NEAR(lighting.fogDensity, 0.149f * 0.0133f * FogHeightScale(100.0f), 1e-7f);
	EXPECT_FLOAT_EQ(lighting.grading.exposure, -0.35f);
	EXPECT_GT(EvaluateAmbient(lighting.ambient, 1.0f)[2], 2.0f); // An HDR colour of 2 is approximately 4.6 linear.
	EXPECT_TRUE(lighting.bloom.enabled);

	// At 11:00 the sun is 75 degrees up the sun path.
	settings.hour = 11.0f;
	lighting = moa::ecs::systems::EvaluateSceneLighting(&game, settings, 100.0f);
	EXPECT_NEAR(lighting.toLight.y, std::sin(75.0f * std::numbers::pi_v<float> / 180.0f), 1e-4f);

	settings.fog = false;
	settings.bloom = false;
	settings.overrideSun = true;
	settings.sunAltitude = 90.0f;
	lighting = moa::ecs::systems::EvaluateSceneLighting(&game, settings, 100.0f);
	EXPECT_FLOAT_EQ(lighting.fogDensity, 0.0f);
	EXPECT_FALSE(lighting.bloom.enabled);
	EXPECT_NEAR(lighting.toLight.y, 1.0f, 1e-5f);
}

TEST(UnityTexture, DecodesUnsignedBc6h)
{
	// One block in the mode with 10-bit end points and no partition: every end point is 495, which is 1.0 after the
	// unquantization of the unsigned format. All the indices are 0.
	std::array<std::byte, 16> block {};
	const auto setBits = [&](uint32_t first, uint32_t count, uint32_t value) {
		for (uint32_t bit = 0; bit < count; ++bit)
		{
			if (((value >> bit) & 1u) != 0)
			{
				const uint32_t position = first + bit;
				block[position / 8] |= std::byte {static_cast<uint8_t>(1u << (position % 8))};
			}
		}
	};
	setBits(0, 5, 0b00011);
	for (uint32_t endpoint = 0; endpoint < 6; ++endpoint)
	{
		setBits(5 + endpoint * 10, 10, 495);
	}
	auto pixels = moa::unitymesh::DecodeMipToFloat(static_cast<int32_t>(moa::unitymesh::TextureFormat::BC6H), 4, 4, block);
	ASSERT_TRUE(pixels) << pixels.GetError().message;
	ASSERT_EQ(pixels->size(), 64u);
	for (const float value : *pixels)
	{
		EXPECT_FLOAT_EQ(value, 1.0f);
	}
}

TEST(ShadowMap, FitsTheViewOfTheLightToTheShadowedPartOfTheView)
{
	const moa::graphics::ShadowCamera camera {.eye = {0.0f, 100.0f, 0.0f},
	                                          .forward = glm::normalize(glm::vec3(0.0f, -0.5f, 1.0f)),
	                                          .tanHalfWidth = 0.8f,
	                                          .tanHalfHeight = 0.5f,
	                                          .nearPlane = 1.0f,
	                                          .shadowDistance = 300.0f};
	const glm::vec3 toLight = glm::normalize(glm::vec3(0.5f, 0.8f, 0.3f));
	for (const bool homogeneous : {false, true})
	{
		const auto view = moa::graphics::FitShadowView(camera, toLight, 2048, 400.0f, homogeneous, false);
		EXPECT_NEAR(view.texelMetres, 2.0f * view.radius / 2048.0f, 1e-4f);
		// A point on the axis of the view inside the shadow distance falls inside the map, with a depth from 0 to 1.
		for (const float depth : {2.0f, 150.0f, 299.0f})
		{
			const glm::vec3 point = camera.eye + camera.forward * depth;
			const glm::vec4 mapped = view.worldToMap * glm::vec4(point, 1.0f);
			EXPECT_GT(mapped.x, 0.0f);
			EXPECT_LT(mapped.x, 1.0f);
			EXPECT_GT(mapped.y, 0.0f);
			EXPECT_LT(mapped.y, 1.0f);
			EXPECT_GT(mapped.z, 0.0f);
			EXPECT_LT(mapped.z, 1.0f);
		}
		// A point nearer the light has a smaller depth in the map.
		const glm::vec3 point = camera.eye + camera.forward * 100.0f;
		const float lower = (view.worldToMap * glm::vec4(point, 1.0f)).z;
		const float upper = (view.worldToMap * glm::vec4(point + toLight * 10.0f, 1.0f)).z;
		EXPECT_LT(upper, lower);
	}
}
