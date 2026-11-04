/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "LightingRules.h"

#include <cmath>

#include <format>

#include <glm/geometric.hpp>
#include <glm/trigonometric.hpp>

#include "Resources/ResourceTypes.h"

namespace moa::ecs::systems
{

namespace
{
using components::LightingSettings;
using components::SceneLighting;
namespace lt = moa::lighting;

[[nodiscard]] glm::vec3 ToVec3(const lt::Rgb& colour)
{
	return {colour[0], colour[1], colour[2]};
}

/// The light that the editor used before it read the light of the game.
void SetEditorLight(SceneLighting& lighting)
{
	lighting.toLight = glm::normalize(glm::vec3(0.4f, 0.8f, -0.3f));
	lighting.lightColour = glm::vec3(1.0f, 0.96f, 0.88f) * 1.8f;
	lighting.ambient = lt::TrilightAmbient({0.42f, 0.50f, 0.62f}, {0.32f, 0.35f, 0.40f}, {0.22f, 0.20f, 0.17f});
	lighting.fogColour = {0.62f, 0.70f, 0.80f};
	lighting.fogDensity = 0.0008f;
	lighting.tonemapper = lt::Tonemapper::AcesFitted;
}

[[nodiscard]] lt::Tonemapper ToTonemapper(lt::TonemappingMode mode)
{
	switch (mode)
	{
	case lt::TonemappingMode::Neutral:
		return lt::Tonemapper::Neutral;
	case lt::TonemappingMode::Aces:
		return lt::Tonemapper::AcesFitted;
	case lt::TonemappingMode::None:
		break;
	}
	return lt::Tonemapper::None;
}

void SetPostProcess(const resources::GameLighting& game, const lt::SkyKey* key, const LightingSettings& settings,
                    SceneLighting& lighting)
{
	const auto& adjustments = game.colourAdjustments;
	const auto filter = lt::GammaToLinear(adjustments.colourFilter.value);
	lighting.grading = {.exposure = key != nullptr ? key->exposure : adjustments.postExposure.value,
	                    .contrast = key != nullptr ? key->contrast : adjustments.contrast.value,
	                    .saturation = key != nullptr ? key->saturation : adjustments.saturation.value,
	                    .colourFilter = filter};
	lighting.tonemapper = ToTonemapper(game.tonemapping.mode.value);

	const auto& bloom = game.bloom;
	auto& target = lighting.bloom;
	// URP changes the threshold to linear colour and the scatter to the range 0.05 to 0.95.
	target.threshold = lt::GammaToLinear(key != nullptr ? key->bloomThreshold : bloom.threshold.value);
	target.intensity = key != nullptr ? key->bloomIntensity : bloom.intensity.value;
	target.scatter = 0.05f + 0.9f * bloom.scatter.value;
	target.clamp = bloom.clamp.value;
	target.tint = ToVec3(lt::GammaToLinear(bloom.tint.value));
	target.maxIterations = bloom.maxIterations.value;
	target.enabled = settings.bloom && bloom.active && target.intensity > 0.0f;

	const auto& vignette = game.vignette;
	lighting.vignette = {.enabled = settings.vignette && vignette.active && vignette.intensity.value > 0.0f,
	                     .colour = ToVec3(lt::GammaToLinear(vignette.colour.value)),
	                     .centre = {vignette.centre.value[0], vignette.centre.value[1]},
	                     .intensity = vignette.intensity.value,
	                     .smoothness = vignette.smoothness.value,
	                     .rounded = vignette.rounded.value};
}
} // namespace

SceneLighting EvaluateSceneLighting(const resources::GameLighting* game, const LightingSettings& settings, float cameraHeight)
{
	SceneLighting lighting;
	SetEditorLight(lighting);
	lighting.shadows = settings.shadows;
	lighting.sky = settings.sky;
	lighting.postProcess = settings.postProcess;

	if (game == nullptr)
	{
		lighting.notes.emplace_back("No light data of the game is loaded. The view uses the light of the editor.");
	}
	else if (game->sky)
	{
		const auto& profile = *game->sky;
		lighting.fromGame = true;
		lighting.sky = settings.sky && game->skyboxes[0].has_value();
		lighting.skyState = lt::EvaluateSky(profile, lt::DayNightCycleOfHour(settings.hour));
		const auto& state = lighting.skyState;
		const auto& key = state.mixed;
		if (state.moonActive)
		{
			const bool temperature = !game->moon || game->moon->useColourTemperature;
			lighting.lightColour = ToVec3(lt::LightColour(key.moonColour, key.moonTemperature, temperature, key.moonIntensity));
		}
		else
		{
			const bool temperature = !game->sun || game->sun->useColourTemperature;
			lighting.lightColour = ToVec3(lt::LightColour(key.sunColour, key.sunTemperature, temperature, key.sunIntensity));
		}
		const auto earth = game->earthRotation.value_or(lt::Quaternion {0.0f, 0.0f, 0.0f, 1.0f});
		const auto travel = lt::LightTravelDirection(earth, state.lightPitch);
		lighting.toLight = -glm::normalize(glm::vec3(travel[0], travel[1], travel[2]));
		lighting.shadowStrength = state.shadowStrength;
		lighting.ambient = lt::TrilightAmbient(lt::GammaToLinear(key.ambientSky), lt::GammaToLinear(key.ambientEquator),
		                                       lt::GammaToLinear(key.ambientGround));
		lighting.fogColour = ToVec3(lt::GammaToLinear(key.fogColour));
		lighting.fogDensity = lt::FogDensity(profile, state, cameraHeight);
		lighting.reflectionIntensity = key.reflectionIntensity;
		lighting.reflectionWeights = lt::ReflectionWeights(state);
		lighting.skySunsetBlend = state.sunsetMix;
		lighting.skyNightBlend = state.nightMix;
		lighting.skyRotation = 360.0f - state.sunAngle;
		SetPostProcess(*game, &key, settings, lighting);
	}
	else if (game->renderSettings)
	{
		// The scene has no procedural sky: use the ambient light and the fog of its render settings.
		const auto& render = *game->renderSettings;
		lighting.ambient = lt::TrilightAmbient(lt::GammaToLinear(render.ambientSky), lt::GammaToLinear(render.ambientEquator),
		                                       lt::GammaToLinear(render.ambientGround));
		lighting.fogColour = ToVec3(lt::GammaToLinear(render.fogColour));
		lighting.fogDensity = render.fog ? render.fogDensity : 0.0f;
		SetPostProcess(*game, nullptr, settings, lighting);
		lighting.notes.emplace_back("The scene has no procedural sky. The sun is the light of the editor.");
	}
	if (game != nullptr)
	{
		lighting.notes.insert(lighting.notes.end(), game->notes.begin(), game->notes.end());
		if (!game->post)
		{
			lighting.notes.emplace_back("The post-processing of the game did not read.");
		}
	}

	if (settings.overrideSun)
	{
		const float yaw = glm::radians(settings.sunYaw);
		const float altitude = glm::radians(settings.sunAltitude);
		lighting.toLight = {std::cos(altitude) * std::sin(yaw), std::sin(altitude), std::cos(altitude) * std::cos(yaw)};
	}
	if (!settings.fog)
	{
		lighting.fogDensity = 0.0f;
	}
	if (!settings.tonemapperFromGame)
	{
		lighting.tonemapper = settings.tonemapper;
	}
	if (!settings.bloom)
	{
		lighting.bloom.enabled = false;
	}
	if (!settings.vignette)
	{
		lighting.vignette.enabled = false;
	}
	return lighting;
}

} // namespace moa::ecs::systems
