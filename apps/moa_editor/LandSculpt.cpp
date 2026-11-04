/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "LandSculpt.h"

#include <cmath>

#include <array>
#include <chrono>
#include <format>
#include <memory>
#include <utility>
#include <vector>

#include <glm/gtc/constants.hpp>
#include <imgui.h>
#include <spdlog/spdlog.h>

#include "ECS/Commands/LandCommands.h"
#include "ECS/Components/Editing.h"
#include "ECS/Components/Land.h"
#include "ECS/Components/ScriptTargets.h"
#include "ECS/Registry.h"
#include "ECS/Systems/CommandSystemInterface.h"
#include "Editor/Gizmo.h"
#include "Locator.h"

namespace moa::editor
{

namespace
{
using terrain::BrushMode;

constexpr float k_RayLength = 20000.0f;
constexpr int k_RingSegments = 64;
constexpr ImU32 k_RingColour = IM_COL32(255, 230, 120, 230);
constexpr ImU32 k_InnerRingColour = IM_COL32(255, 230, 120, 110);
/// An object stays on the land when its height was this near to the land before the stroke, in metres.
constexpr float k_OnLandTolerance = 0.5f;

constexpr std::array<std::pair<BrushMode, const char*>, 4> k_Modes {{
    {BrushMode::Raise, "Raise"},
    {BrushMode::Lower, "Lower"},
    {BrushMode::Flatten, "Flatten"},
    {BrushMode::Smooth, "Smooth"},
}};

[[nodiscard]] const char* ModeName(BrushMode mode)
{
	for (const auto& [value, name] : k_Modes)
	{
		if (value == mode)
		{
			return name;
		}
	}
	return "Change";
}

void SetItemTarget(ecs::components::ScriptTargets* targets, const std::string& name)
{
	if (targets != nullptr)
	{
		const auto low = ImGui::GetItemRectMin();
		const auto high = ImGui::GetItemRectMax();
		targets->points.insert_or_assign(name, glm::vec2((low.x + high.x) * 0.5f, (low.y + high.y) * 0.5f));
	}
}

/// Find the point where the ray meets the land. During a stroke, the ray meets the land as it was before the stroke,
/// so that the brush does not move towards the camera while it raises the land.
[[nodiscard]] std::optional<glm::vec3> HitLand(const terrain::Heightfield& heights, const terrain::StrokeRecorder& stroke,
                                               const Ray& ray)
{
	const HeightAt land = [&](float x, float z) -> std::optional<float> {
		if (!heights.Contains(x, z))
		{
			return std::nullopt;
		}
		return stroke.HeightAtStart(heights, x, z);
	};
	return RayLand(ray, land, k_RayLength);
}
} // namespace

void LandSculpt::DrawSettings(ecs::components::ScriptTargets* targets)
{
	ImGui::Checkbox("Sculpt", &_active);
	SetItemTarget(targets, "3d.sculpt");
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("Change the land with a brush. Left: paint. Shift and left: the opposite of raise or lower.");
	}
	if (!_active)
	{
		return;
	}
	for (const auto& [mode, name] : k_Modes)
	{
		ImGui::SameLine();
		if (ImGui::RadioButton(name, _brush.mode == mode))
		{
			_brush.mode = mode;
		}
		SetItemTarget(targets, std::format("sculpt.{}", name));
	}
	ImGui::SetNextItemWidth(110.0f);
	ImGui::SliderFloat("##radius", &_brush.radius, 1.0f, 150.0f, "radius %.1f m", ImGuiSliderFlags_Logarithmic);
	ImGui::SameLine();
	ImGui::SetNextItemWidth(110.0f);
	ImGui::SliderFloat("##strength", &_brush.strength, 0.01f, 1.0f, "strength %.2f");
	ImGui::SameLine();
	ImGui::SetNextItemWidth(110.0f);
	ImGui::SliderFloat("##falloff", &_brush.falloff, 0.0f, 1.0f, "falloff %.2f");
	ImGui::SameLine();
	ImGui::Checkbox("Keep objects on the land", &_keepObjects);
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("Move the decorations, chests and other objects that stand on the changed land up or down with "
		                  "it. Buildings always stand on the land.");
	}
}

void LandSculpt::Update(ecs::Registry& registry, const Ray& ray, bool hovered, float seconds, bool opposite)
{
	auto* land = registry.Context().find<ecs::components::LandHeights>();
	if (land == nullptr || land->heights.Empty())
	{
		_hit.reset();
		_painting = false;
		registry.Context().erase<ecs::components::ActionInProgress>();
		return;
	}
	_hit = hovered || _painting ? HitLand(land->heights, _stroke, ray) : std::nullopt;
	if (!_active)
	{
		if (_painting)
		{
			EndStroke(registry);
		}
		return;
	}

	if (!_painting && hovered && _hit && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
	{
		_painting = true;
		_stroke.Begin(land->heights);
		// The history does not undo or redo until the stroke ends.
		registry.Context().insert_or_assign(ecs::components::ActionInProgress {});
		_strokeMode = _brush.mode;
		if (opposite && _strokeMode == BrushMode::Raise)
		{
			_strokeMode = BrushMode::Lower;
		}
		else if (opposite && _strokeMode == BrushMode::Lower)
		{
			_strokeMode = BrushMode::Raise;
		}
		// The flatten brush keeps the height where the stroke started.
		_brush.targetHeight = _hit->y;
		_strokeMilliseconds = 0.0;
		_strokeFrames = 0;
	}
	if (!_painting)
	{
		return;
	}
	if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
	{
		EndStroke(registry);
		return;
	}
	if (!_hit)
	{
		return;
	}
	const auto start = std::chrono::steady_clock::now();
	auto brush = _brush;
	brush.mode = _strokeMode;
	brush.limits = {land->baseHeight, land->baseHeight + land->heightScale};
	const auto rect = terrain::BrushRect(land->heights, _hit->x, _hit->z, brush.radius);
	_stroke.Save(land->heights, rect);
	terrain::ApplyBrush(land->heights, brush, _hit->x, _hit->z, seconds);
	land->MarkChanged(rect);
	_strokeMilliseconds += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
	++_strokeFrames;
}

void LandSculpt::EndStroke(ecs::Registry& registry)
{
	_painting = false;
	registry.Context().erase<ecs::components::ActionInProgress>();
	auto* land = registry.Context().find<ecs::components::LandHeights>();
	if (land == nullptr)
	{
		return;
	}
	auto change = _stroke.Finish(land->heights);
	_brushMilliseconds = _strokeFrames > 0 ? static_cast<float>(_strokeMilliseconds / _strokeFrames) : 0.0f;
	if (!change)
	{
		return;
	}
	auto objects = _keepObjects ? ecs::commands::KeepObjectsOnLand(registry, land->heights, change->before, k_OnLandTolerance)
	                            : std::vector<ecs::commands::ObjectChange> {};
	const auto rect = change->after.rect;
	const auto moved = objects.size();
	auto& commands = Locator::commandSystem::value();
	commands.Execute(std::make_unique<ecs::commands::ChangeLand>(std::format("{} the land", ModeName(_strokeMode)),
	                                                             std::move(*change), std::move(objects)));
	commands.EndMerge();
	_message = std::format("{} the land: {} x {} samples, {} objects moved, {:.2f} ms for each frame of the brush.",
	                       ModeName(_strokeMode), rect.width, rect.height, moved, static_cast<double>(_brushMilliseconds));
	spdlog::info("{}", _message);
}

void LandSculpt::DrawRing(ImDrawList& drawList, const ecs::Registry& registry, const glm::mat4& viewProjection,
                          glm::vec2 origin, glm::vec2 size) const
{
	const auto* land = registry.Context().find<ecs::components::LandHeights>();
	if (!_active || !_hit || land == nullptr)
	{
		return;
	}
	const auto drawCircle = [&](float radius, ImU32 colour, float thickness) {
		std::vector<ImVec2> points;
		points.reserve(k_RingSegments);
		for (int i = 0; i < k_RingSegments; ++i)
		{
			const float angle = glm::two_pi<float>() * static_cast<float>(i) / static_cast<float>(k_RingSegments);
			const float x = _hit->x + std::sin(angle) * radius;
			const float z = _hit->z + std::cos(angle) * radius;
			const auto point = ProjectToView(viewProjection, {x, land->heights.HeightAt(x, z), z}, size);
			if (!point)
			{
				return;
			}
			points.emplace_back(origin.x + point->x, origin.y + point->y);
		}
		drawList.AddPolyline(points.data(), static_cast<int>(points.size()), colour, ImDrawFlags_Closed, thickness);
	};
	drawCircle(_brush.radius, k_RingColour, 2.0f);
	const float inner = _brush.radius * (1.0f - _brush.falloff);
	if (inner > 0.05f * _brush.radius && inner < 0.95f * _brush.radius)
	{
		drawCircle(inner, k_InnerRingColour, 1.0f);
	}
}

std::string LandSculpt::TakeMessage()
{
	return std::exchange(_message, {});
}

} // namespace moa::editor
