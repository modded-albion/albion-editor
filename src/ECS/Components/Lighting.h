/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <array>
#include <string>
#include <vector>

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <moa/lighting/LightingMath.h>

namespace moa::ecs::components
{

/// The settings of the light of the 3D view that the user changes in the Lighting panel. They are editor settings:
/// the map does not keep them, and the editor does not write them to the game. The registry context keeps one.
struct LightingSettings
{
	float hour = 11.0f; ///< The time of day of the sky. A new game gives the player the town at 11:00.
	bool overrideSun = false;
	float sunYaw = 30.0f;       ///< Degrees about the up axis, when the sun direction is overridden.
	float sunAltitude = 50.0f; ///< Degrees above the horizon, when the sun direction is overridden.
	bool fog = true;
	bool sky = true; ///< Draw the skybox of the game behind the scene.
	bool shadows = true;
	bool postProcess = true;
	bool bloom = true;
	bool vignette = true;
	lighting::Tonemapper tonemapper = lighting::Tonemapper::None;
	bool tonemapperFromGame = true; ///< Use the tone mapper of the game, not `tonemapper`.
};

/// The light of the map in this frame: the values of the game for the time of day of the settings. The registry
/// context keeps one, which the lighting system writes each frame.
struct SceneLighting
{
	bool fromGame = false;                 ///< False: the game data has no light, and the editor uses its own values.
	lighting::SkyState skyState;           ///< The procedural sky at the hour of the settings.
	glm::vec3 toLight {0.4f, 0.8f, -0.3f}; ///< The direction to the light of the scene (the sun or the moon).
	glm::vec3 lightColour {1.8f};          ///< Linear, with the intensity.
	float shadowStrength = 0.8f;
	lighting::AmbientGradient ambient;
	glm::vec3 fogColour {0.62f, 0.70f, 0.80f}; ///< Linear.
	float fogDensity = 0.0f;                   ///< Exponential squared, by the depth from the eye.
	float reflectionIntensity = 1.0f;
	std::array<float, 3> reflectionWeights {1.0f, 0.0f, 0.0f}; ///< Day, sunset and night.
	float skySunsetBlend = 0.0f;
	float skyNightBlend = 0.0f;
	float skyRotation = 0.0f; ///< Degrees about the up axis.

	lighting::ColourGrading grading;
	lighting::Tonemapper tonemapper = lighting::Tonemapper::None;
	bool postProcess = true;

	struct Bloom
	{
		bool enabled = false;
		float threshold = 0.9f; ///< Linear.
		float intensity = 0.0f;
		float scatter = 0.7f;
		float clamp = 65472.0f;
		glm::vec3 tint {1.0f};
		int maxIterations = 6;
	} bloom;

	struct Vignette
	{
		bool enabled = false;
		glm::vec3 colour {0.0f};
		glm::vec2 centre {0.5f};
		float intensity = 0.0f;
		float smoothness = 0.2f;
		bool rounded = false;
	} vignette;

	bool shadows = true;
	bool sky = true;                ///< Draw the skybox of the game behind the scene.
	std::vector<std::string> notes; ///< What came from the game, and what did not.
};

} // namespace moa::ecs::components
