/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "LightingPanel.h"

#include <cmath>

#include <array>

#include <glm/geometric.hpp>
#include <imgui.h>
#include <moa/lighting/LightingMath.h>

#include "ECS/Components/Lighting.h"
#include "ECS/Registry.h"

namespace moa::editor
{

namespace
{
using ecs::components::LightingSettings;
using ecs::components::SceneLighting;

constexpr std::array<const char*, 3> k_TonemapperNames {"None (clips at 1)", "Neutral (URP)", "ACES (fitted)"};

void ColourRow(const char* label, const lighting::Colour& colour)
{
	ImGui::TableNextRow();
	ImGui::TableNextColumn();
	ImGui::TextUnformatted(label);
	ImGui::TableNextColumn();
	ImGui::ColorButton(label, {std::min(colour[0], 1.0f), std::min(colour[1], 1.0f), std::min(colour[2], 1.0f), 1.0f},
	                   ImGuiColorEditFlags_NoTooltip, {14.0f, 14.0f});
	ImGui::SameLine();
	ImGui::Text("%.3f %.3f %.3f %.3f", static_cast<double>(colour[0]), static_cast<double>(colour[1]),
	            static_cast<double>(colour[2]), static_cast<double>(colour[3]));
}

void ValueRow(const char* label, const char* format, double value)
{
	ImGui::TableNextRow();
	ImGui::TableNextColumn();
	ImGui::TextUnformatted(label);
	ImGui::TableNextColumn();
	ImGui::Text(format, value);
}

void DrawSettings(LightingSettings& settings)
{
	ImGui::SliderFloat("Time of day", &settings.hour, 0.0f, 24.0f, "%.2f h");
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("The hour of the sky of the game. A new game gives the player the town at 11:00.");
	}
	ImGui::Checkbox("Override the sun direction", &settings.overrideSun);
	if (settings.overrideSun)
	{
		ImGui::SliderFloat("Sun turn", &settings.sunYaw, -180.0f, 180.0f, "%.0f deg");
		ImGui::SliderFloat("Sun altitude", &settings.sunAltitude, 0.0f, 90.0f, "%.0f deg");
	}
	ImGui::Checkbox("Sky", &settings.sky);
	ImGui::SameLine();
	ImGui::Checkbox("Fog", &settings.fog);
	ImGui::SameLine();
	ImGui::Checkbox("Post-processing", &settings.postProcess);
	ImGui::SameLine();
	ImGui::Checkbox("Bloom", &settings.bloom);
	ImGui::SameLine();
	ImGui::Checkbox("Vignette", &settings.vignette);
	ImGui::Checkbox("Tone mapper of the game", &settings.tonemapperFromGame);
	if (!settings.tonemapperFromGame)
	{
		int mapper = static_cast<int>(settings.tonemapper);
		if (ImGui::Combo("Tone mapper", &mapper, k_TonemapperNames.data(), static_cast<int>(k_TonemapperNames.size())))
		{
			settings.tonemapper = static_cast<lighting::Tonemapper>(mapper);
		}
	}
}

void DrawValues(const SceneLighting& lighting)
{
	const auto& sky = lighting.skyState;
	const auto& key = sky.mixed;
	if (!ImGui::BeginTable("light", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit))
	{
		return;
	}
	ValueRow("Day-night cycle", "%.3f", sky.dayNightCycle);
	ValueRow("Sun angle", "%.1f deg", sky.sunAngle);
	ValueRow("Sunset blend", "%.3f", sky.sunsetMix);
	ValueRow("Night blend", "%.3f", sky.nightMix);
	ImGui::TableNextRow();
	ImGui::TableNextColumn();
	ImGui::TextUnformatted("Light");
	ImGui::TableNextColumn();
	ImGui::TextUnformatted(sky.moonActive ? "the moon" : "the sun");
	if (sky.moonActive)
	{
		ColourRow("Moon colour", key.moonColour);
		ValueRow("Moon temperature", "%.0f K", key.moonTemperature);
		ValueRow("Moon intensity", "%.3f", key.moonIntensity);
	}
	else
	{
		ColourRow("Sun colour", key.sunColour);
		ValueRow("Sun temperature", "%.0f K", key.sunTemperature);
		ValueRow("Sun intensity", "%.3f", key.sunIntensity);
	}
	ImGui::TableNextRow();
	ImGui::TableNextColumn();
	ImGui::TextUnformatted("Linear light");
	ImGui::TableNextColumn();
	ImGui::Text("%.2f %.2f %.2f", static_cast<double>(lighting.lightColour.x), static_cast<double>(lighting.lightColour.y),
	            static_cast<double>(lighting.lightColour.z));
	ImGui::TableNextRow();
	ImGui::TableNextColumn();
	ImGui::TextUnformatted("To the light");
	ImGui::TableNextColumn();
	ImGui::Text("%.3f %.3f %.3f", static_cast<double>(lighting.toLight.x), static_cast<double>(lighting.toLight.y),
	            static_cast<double>(lighting.toLight.z));
	ValueRow("Light pitch", "%.1f deg", sky.lightPitch);
	ValueRow("Shadow strength", "%.2f", lighting.shadowStrength);
	ColourRow("Ambient sky", key.ambientSky);
	ColourRow("Ambient equator", key.ambientEquator);
	ColourRow("Ambient ground", key.ambientGround);
	ColourRow("Fog colour", key.fogColour);
	ValueRow("Fog density", "%.6f", lighting.fogDensity);
	ValueRow("Reflection intensity", "%.3f", lighting.reflectionIntensity);
	ImGui::TableNextRow();
	ImGui::TableNextColumn();
	ImGui::TextUnformatted("Reflection weights");
	ImGui::TableNextColumn();
	ImGui::Text("day %.2f, sunset %.2f, night %.2f", static_cast<double>(lighting.reflectionWeights[0]),
	            static_cast<double>(lighting.reflectionWeights[1]), static_cast<double>(lighting.reflectionWeights[2]));
	ValueRow("Post exposure", "%.3f EV", lighting.grading.exposure);
	ValueRow("Contrast", "%.2f", lighting.grading.contrast);
	ValueRow("Saturation", "%.2f", lighting.grading.saturation);
	ValueRow("Bloom threshold (linear)", "%.3f", lighting.bloom.threshold);
	ValueRow("Bloom intensity", "%.3f", lighting.bloom.intensity);
	ValueRow("Bloom scatter", "%.3f", lighting.bloom.scatter);
	ImGui::TableNextRow();
	ImGui::TableNextColumn();
	ImGui::TextUnformatted("Tone mapper");
	ImGui::TableNextColumn();
	ImGui::TextUnformatted(k_TonemapperNames[static_cast<size_t>(lighting.tonemapper)]);
	ValueRow("Vignette intensity", "%.2f", lighting.vignette.intensity);
	ValueRow("Vignette smoothness", "%.2f", lighting.vignette.smoothness);
	ImGui::EndTable();
}
} // namespace

void DrawLightingPanel(ecs::Registry& registry, bool& open)
{
	if (!open)
	{
		return;
	}
	ImGui::SetNextWindowSize({420.0f, 640.0f}, ImGuiCond_FirstUseEver);
	if (!ImGui::Begin("Lighting", &open))
	{
		ImGui::End();
		return;
	}
	auto& context = registry.Context();
	if (!context.contains<LightingSettings>())
	{
		context.emplace<LightingSettings>();
	}
	DrawSettings(context.get<LightingSettings>());
	ImGui::Separator();
	if (const auto* lighting = context.find<SceneLighting>(); lighting != nullptr)
	{
		ImGui::TextUnformatted(lighting->fromGame ? "The light of the game (the procedural sky of level1):"
		                                          : "The light of the editor (no light data of the game):");
		DrawValues(*lighting);
		for (const auto& note : lighting->notes)
		{
			ImGui::TextWrapped("%s", note.c_str());
		}
	}
	else
	{
		ImGui::TextUnformatted("Open the 3D view to calculate the light.");
	}
	ImGui::End();
}

} // namespace moa::editor
