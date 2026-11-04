/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "MapPanel.h"

#include <cmath>

#include <algorithm>
#include <array>
#include <format>
#include <iterator>
#include <limits>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <glm/common.hpp>
#include <imgui.h>
#include <spdlog/spdlog.h>

#include "ECS/Commands/Commands.h"
#include "ECS/Commands/DistrictCommands.h"
#include "ECS/Components/DistrictEntities.h"
#include "ECS/Components/Districts.h"
#include "ECS/Components/Editing.h"
#include "ECS/Components/MapObject.h"
#include "ECS/Components/MapObjects.h"
#include "ECS/Components/MapPaths.h"
#include "ECS/Components/Regions.h"
#include "ECS/Components/Transform.h"
#include "ECS/Registry.h"
#include "ECS/Systems/CommandSystemInterface.h"
#include "PopulationLayer.h"
#include "RegionLayer.h"

namespace moa::editor
{

namespace
{
using ecs::components::DistrictEdge;
using ecs::components::DistrictPolygon;
using ecs::components::DistrictVertex;
using ecs::components::MapObject;
using ecs::components::MapObjectKind;
using ecs::components::Removed;
using ecs::components::Selected;
using ecs::components::SelectedDistrict;
using ecs::components::SelectedVertex;
using ecs::components::Transform;

constexpr float k_MinPixelsPerMetre = 0.05f;
constexpr float k_MaxPixelsPerMetre = 50.0f;
constexpr float k_ZoomStep = 1.15f;
constexpr float k_MarkerRadius = 3.0f;
constexpr float k_HoverRadius = 6.0f;
constexpr ImU32 k_Background = IM_COL32(24, 28, 34, 255);
constexpr ImU32 k_DistrictColour = IM_COL32(120, 160, 220, 160);
constexpr ImU32 k_SelectedColour = IM_COL32(255, 255, 255, 255);
constexpr float k_SelectedRadius = 6.0f;
constexpr ImU32 k_SelectedDistrictColour = IM_COL32(255, 220, 120, 255);
constexpr ImU32 k_VertexColour = IM_COL32(150, 190, 255, 255);
constexpr float k_VertexSize = 3.0f;
constexpr size_t k_MaxListedChanges = 20;

constexpr std::array<ImU32, static_cast<size_t>(MapObjectKind::Count)> k_KindColours {
    IM_COL32(240, 180, 60, 255),  // Building
    IM_COL32(120, 210, 120, 255), // Decoration
    IM_COL32(230, 90, 230, 255),  // Named point
    IM_COL32(200, 140, 90, 255),  // Treasure pit
    IM_COL32(255, 230, 80, 255),  // Treasure chest
    IM_COL32(230, 70, 70, 255),   // Grotesque
    IM_COL32(150, 150, 150, 255), // Wild block
    IM_COL32(110, 200, 230, 120), // Farm
};

[[nodiscard]] ImU32 KindColour(MapObjectKind kind)
{
	return kind < MapObjectKind::Count ? k_KindColours[static_cast<size_t>(kind)] : IM_COL32_WHITE;
}
} // namespace

void MapPanel::Frame(const ecs::Registry& registry, glm::vec2 canvasSize)
{
	glm::vec2 low {std::numeric_limits<float>::max()};
	glm::vec2 high {std::numeric_limits<float>::lowest()};
	for (const auto& [entity, transform] : registry.View<const Transform>(entt::exclude<Removed>).each())
	{
		low = glm::min(low, glm::vec2 {transform.position.x, transform.position.z});
		high = glm::max(high, glm::vec2 {transform.position.x, transform.position.z});
	}
	for (const auto& [entity, vertex] : registry.View<const DistrictVertex>(entt::exclude<Removed>).each())
	{
		low = glm::min(low, vertex.position);
		high = glm::max(high, vertex.position);
	}
	for (const auto& [entity, path] : registry.View<const ecs::components::MapPath>(entt::exclude<Removed>).each())
	{
		for (const auto& point : path.points)
		{
			low = glm::min(low, glm::vec2 {point.x, point.z});
			high = glm::max(high, glm::vec2 {point.x, point.z});
		}
	}
	if (low.x > high.x)
	{
		return;
	}
	const auto size = glm::max(high - low, glm::vec2 {1.0f});
	_center = (low + high) * 0.5f;
	_pixelsPerMetre =
	    std::clamp(0.9f * std::min(canvasSize.x / size.x, canvasSize.y / size.y), k_MinPixelsPerMetre, k_MaxPixelsPerMetre);
	_framed = true;
}

void MapPanel::Draw(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands, bool& open)
{
	if (!open)
	{
		return;
	}
	// The first layout fits a 1600 x 900 window: the Map panel under the Game data panel, left of the 3D view.
	ImGui::SetNextWindowPos({20.0f, 420.0f}, ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize({500.0f, 470.0f}, ImGuiCond_FirstUseEver);
	if (!ImGui::Begin("Map", &open))
	{
		ImGui::End();
		return;
	}
	if (ImGui::Button("Frame all"))
	{
		_framed = false;
	}
	ImGui::SameLine();
	if (ImGui::Checkbox("Edit districts", &_editDistricts))
	{
		ClearSelection(registry);
		ClearDistrictSelection(registry);
		_districtMessage.clear();
		_districtChanges.clear();
		_objectDistricts.clear();
		_editPaths = false;
		_paths.ClearSelection(registry);
		if (_editDistricts)
		{
			CheckObjectDistricts(registry);
		}
	}
	ImGui::SameLine();
	const bool editPathsClicked = ImGui::Checkbox("Edit paths", &_editPaths);
	SetItemTarget(registry, "map.edit-paths");
	if (editPathsClicked)
	{
		ClearSelection(registry);
		ClearDistrictSelection(registry);
		_paths.ClearSelection(registry);
		_editDistricts = false;
		if (auto* newPath = registry.Context().find<ecs::components::PathDrawing>(); newPath != nullptr && !_editPaths)
		{
			newPath->active = false;
			newPath->points.clear();
		}
	}
	ImGui::SameLine();
	ImGui::Checkbox("Trees", &_showTrees);
	if (ImGui::IsItemHovered())
	{
		ImGui::BeginTooltip();
		DrawPopulationSummary(registry);
		ImGui::EndTooltip();
	}
	ImGui::SameLine();
	if (const auto* drawing = registry.Context().find<ecs::components::DistrictDrawing>();
	    drawing != nullptr && drawing->active)
	{
		ImGui::TextDisabled("New district: click to add corners, click the first corner or press Enter to finish, "
		                    "Backspace to remove a corner, Escape to stop.");
	}
	else if (const auto* newPath = registry.Context().find<ecs::components::PathDrawing>();
	         _editPaths && newPath != nullptr && newPath->active)
	{
		ImGui::TextDisabled("New path: click the land to add points, Enter to add the path, Backspace to remove a point, "
		                    "Escape to stop.");
	}
	else if (_editPaths)
	{
		ImGui::TextDisabled("Click a path to select it, drag a point to move it, double-click the path to add a point, "
		                    "Delete to remove the selected point or path.");
	}
	else if (_editDistricts)
	{
		ImGui::TextDisabled("Click a vertex to select it, drag it to move it, double-click an edge to add a vertex, "
		                    "Delete to remove one. Click in a district to select it.");
	}
	else
	{
		ImGui::TextDisabled("Click to select, drag a selected object to move it. Drag elsewhere to move the view, wheel to "
		                    "zoom. %.2f pixels for each metre.",
		                    static_cast<double>(_pixelsPerMetre));
	}
	// The message line is always there while the user edits the districts or the paths, so that the map does not move
	// under the pointer when a message comes or goes.
	if (_editPaths)
	{
		DrawNewPathControls(registry, commands, "map");
		ImGui::SameLine();
		const auto* newPath = registry.Context().find<ecs::components::PathDrawing>();
		const auto& message =
		    newPath != nullptr && (newPath->active || _paths.Message().empty()) ? newPath->message : _paths.Message();
		ImGui::TextUnformatted(message.empty() ? " " : message.c_str());
	}
	else if (_editDistricts)
	{
		ImGui::TextUnformatted(_districtMessage.empty() ? " " : _districtMessage.c_str());
		if (!_districtChanges.empty() && ImGui::IsItemHovered())
		{
			ImGui::BeginTooltip();
			for (size_t i = 0; i < std::min(_districtChanges.size(), k_MaxListedChanges); ++i)
			{
				ImGui::TextUnformatted(_districtChanges[i].c_str());
			}
			if (_districtChanges.size() > k_MaxListedChanges)
			{
				ImGui::TextUnformatted("...");
			}
			ImGui::EndTooltip();
		}
	}

	const auto origin = ImGui::GetCursorScreenPos();
	const auto canvas = ImGui::GetContentRegionAvail();
	if (canvas.x < 50.0f || canvas.y < 50.0f)
	{
		ImGui::End();
		return;
	}
	if (!_framed)
	{
		Frame(registry, {canvas.x, canvas.y});
	}
	ImGui::InvisibleButton("map canvas", canvas, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
	const bool hovered = ImGui::IsItemHovered();
	const auto& io = ImGui::GetIO();
	const glm::vec2 middle {origin.x + canvas.x * 0.5f, origin.y + canvas.y * 0.5f};

	// The world x goes to the right, and the world z goes up the screen.
	const auto toScreen = [&](float x, float z) {
		return ImVec2 {middle.x + (x - _center.x) * _pixelsPerMetre, middle.y - (z - _center.y) * _pixelsPerMetre};
	};
	const auto toWorld = [&](ImVec2 screen) {
		return glm::vec2 {_center.x + (screen.x - middle.x) / _pixelsPerMetre,
		                  _center.y - (screen.y - middle.y) / _pixelsPerMetre};
	};
	const auto mapView = [&] { return MapView {.middle = middle, .center = _center, .pixelsPerMetre = _pixelsPerMetre}; };

	const bool active = ImGui::IsItemActive();
	const bool activated = ImGui::IsItemActivated();
	const bool deactivated = ImGui::IsItemDeactivated();
	if (hovered && io.MouseWheel != 0.0f)
	{
		// Keep the world point under the pointer at the same place on the screen.
		const auto before = toWorld(io.MousePos);
		_pixelsPerMetre =
		    std::clamp(_pixelsPerMetre * std::pow(k_ZoomStep, io.MouseWheel), k_MinPixelsPerMetre, k_MaxPixelsPerMetre);
		const auto after = toWorld(io.MousePos);
		_center += before - after;
	}

	auto* drawList = ImGui::GetWindowDrawList();
	drawList->PushClipRect(origin, {origin.x + canvas.x, origin.y + canvas.y}, true);
	drawList->AddRectFilled(origin, {origin.x + canvas.x, origin.y + canvas.y}, k_Background);
	if (_showTrees)
	{
		DrawPopulation(*drawList, registry, mapView(), origin, {origin.x + canvas.x, origin.y + canvas.y});
	}

	_regionFills.Draw(registry, *drawList, mapView());

	// The districts. While the user edits them, the pointer finds the nearest vertex, else the nearest edge.
	entt::entity hoveredVertex = entt::null;
	entt::entity hoveredEdge = entt::null;
	{
		float vertexDistance = k_HoverRadius * k_HoverRadius;
		float edgeDistance = k_HoverRadius;
		const glm::vec2 pointer {io.MousePos.x, io.MousePos.y};
		for (const auto& [entity, edge] : registry.View<const DistrictEdge>(entt::exclude<Removed>).each())
		{
			const auto& a = registry.Get<DistrictVertex>(edge.vertex1).position;
			const auto& b = registry.Get<DistrictVertex>(edge.vertex2).position;
			const auto screenA = toScreen(a.x, a.y);
			const auto screenB = toScreen(b.x, b.y);
			const bool selected = (edge.district1 != entt::null && registry.Has<SelectedDistrict>(edge.district1)) ||
			                      (edge.district2 != entt::null && registry.Has<SelectedDistrict>(edge.district2));
			drawList->AddLine(screenA, screenB, selected ? k_SelectedDistrictColour : k_DistrictColour, selected ? 2.5f : 1.5f);
			if (_editDistricts && hovered)
			{
				float distance = 0.0f;
				static_cast<void>(
				    editor::geometry::NearestPointOnSegment({screenA.x, screenA.y}, {screenB.x, screenB.y}, pointer, distance));
				if (distance < edgeDistance)
				{
					edgeDistance = distance;
					hoveredEdge = entity;
				}
			}
		}
		if (_editDistricts)
		{
			for (const auto& [entity, vertex] : registry.View<const DistrictVertex>(entt::exclude<Removed>).each())
			{
				const auto point = toScreen(vertex.position.x, vertex.position.y);
				const bool selected = registry.Has<SelectedVertex>(entity);
				const auto size = selected ? k_VertexSize + 1.5f : k_VertexSize;
				drawList->AddRectFilled({point.x - size, point.y - size}, {point.x + size, point.y + size},
				                        selected ? k_SelectedColour : k_VertexColour);
				const auto dx = point.x - io.MousePos.x;
				const auto dy = point.y - io.MousePos.y;
				if (hovered && dx * dx + dy * dy < vertexDistance)
				{
					vertexDistance = dx * dx + dy * dy;
					hoveredVertex = entity;
				}
			}
		}
	}

	_paths.Draw(registry, *drawList, mapView(), io.MousePos, hovered, _editPaths);

	const MapObject* hoveredObject = nullptr;
	const Transform* hoveredTransform = nullptr;
	entt::entity hoveredEntity = entt::null;
	float hoveredDistance = k_HoverRadius * k_HoverRadius;
	for (const auto& [entity, object, transform] :
	     registry.View<const MapObject, const Transform>(entt::exclude<Removed>).each())
	{
		const auto point = toScreen(transform.position.x, transform.position.z);
		if (object.kind == MapObjectKind::Farm)
		{
			if (const auto* farm = registry.Raw().try_get<ecs::components::Farm>(entity); farm != nullptr)
			{
				drawList->AddCircle(point, farm->radius * _pixelsPerMetre, KindColour(object.kind), 0, 1.5f);
			}
		}
		drawList->AddCircleFilled(point, k_MarkerRadius, KindColour(object.kind));
		if (registry.Has<Selected>(entity))
		{
			drawList->AddCircle(point, k_SelectedRadius, k_SelectedColour, 0, 2.0f);
		}
		const auto dx = point.x - io.MousePos.x;
		const auto dy = point.y - io.MousePos.y;
		if (hovered && !_editDistricts && !_editPaths && dx * dx + dy * dy < hoveredDistance)
		{
			hoveredDistance = dx * dx + dy * dy;
			hoveredObject = &object;
			hoveredTransform = &transform;
			hoveredEntity = entity;
		}
	}
	_paths.DrawLegend(*drawList, origin);
	const bool keys = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !io.WantTextInput;
	bool drawingDistrict = EditDistrictDrawing(registry, commands, *drawList, mapView(), io.MousePos, hovered,
	                                           activated && ImGui::IsMouseClicked(ImGuiMouseButton_Left), keys);
	// The draw mode of a new path takes the clicks and the keys like the draw mode of a district.
	const bool drawingPath = _editPaths && !drawingDistrict &&
	                         EditPathDrawing(registry, commands, *drawList, mapView(), io.MousePos, hovered,
	                                         activated && ImGui::IsMouseClicked(ImGuiMouseButton_Left), keys);
	drawingDistrict = drawingDistrict || drawingPath;
	drawList->PopClipRect();

	const bool movingPoint =
	    _editPaths && !drawingPath && _paths.Edit(registry, commands, mapView(), io.MousePos, activated, active, deactivated);

	if (_editDistricts && !drawingDistrict)
	{
		if (activated && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
		{
			_movingVertices = false;
			if (hoveredVertex != entt::null)
			{
				const bool selected = registry.Has<SelectedVertex>(hoveredVertex);
				if (io.KeyShift)
				{
					if (selected)
					{
						registry.Remove<SelectedVertex>(hoveredVertex);
					}
					else
					{
						registry.Assign<SelectedVertex>(hoveredVertex);
					}
				}
				else if (!selected)
				{
					ClearDistrictSelection(registry);
					registry.Assign<SelectedVertex>(hoveredVertex);
				}
				_movingVertices = registry.Has<SelectedVertex>(hoveredVertex);
				_lastDragWorld = toWorld(io.MousePos);
				++_dragMergeKey;
			}
			else if (!io.KeyShift)
			{
				ClearDistrictSelection(registry);
				if (const auto district = ecs::commands::DistrictAt(registry, toWorld(io.MousePos)); district != entt::null)
				{
					registry.Assign<SelectedDistrict>(district);
				}
			}
		}
		if (hovered && hoveredVertex == entt::null && hoveredEdge != entt::null &&
		    ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
		{
			if (auto insert = ecs::commands::MakeInsertVertex(registry, hoveredEdge, toWorld(io.MousePos)); insert)
			{
				const auto added = (*insert)->After()[(*insert)->After().size() - 2].entity;
				commands.Execute(std::move(*insert));
				commands.EndMerge();
				ClearDistrictSelection(registry);
				registry.Assign<SelectedVertex>(added);
				_districtMessage = "Added a district vertex.";
				CheckObjectDistricts(registry);
			}
			else
			{
				_districtMessage = "Not added: " + insert.GetError().message;
			}
		}
		if (active && _movingVertices && ImGui::IsMouseDragging(ImGuiMouseButton_Left))
		{
			const auto world = toWorld(io.MousePos);
			const auto delta = world - _lastDragWorld;
			if (delta.x != 0.0f || delta.y != 0.0f)
			{
				const auto selection = SelectedVertices(registry);
				// The frames of one drag join into one command, so one undo puts the vertices back. A move that the
				// rules refuse keeps the vertices where they are, so the user can drag them back.
				if (auto move = ecs::commands::MakeMoveVertices(registry, selection, delta, _dragMergeKey); move)
				{
					commands.Execute(std::move(*move));
					_lastDragWorld = world;
					_districtMessage.clear();
				}
				else
				{
					_districtMessage = "Not moved: " + move.GetError().message;
				}
			}
		}
	}

	// A press on an object selects it. A press on a selected object starts a move of the selection.
	if (!_editDistricts && !_editPaths && !drawingDistrict && activated && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
	{
		_movingObjects = false;
		if (hoveredEntity != entt::null)
		{
			const bool selected = registry.Has<Selected>(hoveredEntity);
			if (io.KeyShift)
			{
				if (selected)
				{
					registry.Remove<Selected>(hoveredEntity);
				}
				else
				{
					registry.Assign<Selected>(hoveredEntity);
				}
			}
			else if (!selected)
			{
				ClearSelection(registry);
				registry.Assign<Selected>(hoveredEntity);
			}
			_movingObjects = registry.Has<Selected>(hoveredEntity);
			_lastDragWorld = toWorld(io.MousePos);
			++_dragMergeKey;
		}
		else if (!io.KeyShift)
		{
			ClearSelection(registry);
		}
	}
	if (active && ImGui::IsMouseDragging(ImGuiMouseButton_Left) && _movingObjects)
	{
		const auto world = toWorld(io.MousePos);
		const auto delta = world - _lastDragWorld;
		if (delta.x != 0.0f || delta.y != 0.0f)
		{
			const auto selection = SelectedObjects(registry);
			// The frames of one drag join into one command, so one undo puts the objects back.
			commands.Execute(ecs::commands::MakeMove(registry, selection, {delta.x, 0.0f, delta.y}, _dragMergeKey));
			_lastDragWorld = world;
		}
	}
	else if (active && !_movingVertices && !movingPoint &&
	         (ImGui::IsMouseDragging(ImGuiMouseButton_Left) || ImGui::IsMouseDragging(ImGuiMouseButton_Right)))
	{
		_center.x -= io.MouseDelta.x / _pixelsPerMetre;
		_center.y += io.MouseDelta.y / _pixelsPerMetre;
	}
	if (deactivated)
	{
		if (_movingObjects)
		{
			commands.EndMerge();
		}
		if (_movingVertices)
		{
			commands.EndMerge();
			CheckObjectDistricts(registry);
		}
		_movingObjects = false;
		_movingVertices = false;
	}
	if (keys && !drawingDistrict)
	{
		if (ImGui::IsKeyPressed(ImGuiKey_Escape))
		{
			ClearSelection(registry);
			ClearDistrictSelection(registry);
			_paths.ClearSelection(registry);
		}
		if (_editPaths && ImGui::IsKeyPressed(ImGuiKey_Delete))
		{
			_paths.DeleteSelection(registry, commands);
		}
		else if (_editDistricts && ImGui::IsKeyPressed(ImGuiKey_Delete))
		{
			const auto vertices = SelectedVertices(registry);
			if (vertices.size() != 1)
			{
				_districtMessage = "Select one district vertex to delete.";
			}
			else if (auto remove = ecs::commands::MakeDeleteVertex(registry, vertices.front()); remove)
			{
				commands.Execute(std::move(*remove));
				commands.EndMerge();
				_districtMessage = "Deleted a district vertex.";
				CheckObjectDistricts(registry);
			}
			else
			{
				_districtMessage = "Not deleted: " + remove.GetError().message;
			}
		}
		else if (ImGui::IsKeyPressed(ImGuiKey_Delete))
		{
			if (auto selection = SelectedObjects(registry); !selection.empty())
			{
				commands.Execute(std::make_unique<ecs::commands::RemoveObjects>(std::move(selection)));
				commands.EndMerge();
			}
		}
	}

	if (hoveredObject != nullptr)
	{
		ImGui::BeginTooltip();
		ImGui::TextUnformatted(hoveredObject->name.empty() ? "(no name)" : hoveredObject->name.c_str());
		ImGui::TextDisabled("%s at (%.1f, %.1f, %.1f)", std::string(ToString(hoveredObject->kind)).c_str(),
		                    static_cast<double>(hoveredTransform->position.x),
		                    static_cast<double>(hoveredTransform->position.y),
		                    static_cast<double>(hoveredTransform->position.z));
		ImGui::EndTooltip();
	}
	else
	{
		static_cast<void>(_paths.DrawTooltip(registry));
	}
	ImGui::End();
}

void MapPanel::CheckObjectDistricts(const ecs::Registry& registry)
{
	std::unordered_map<entt::entity, entt::entity> districts;
	for (const auto& [entity, object, transform] :
	     registry.View<const MapObject, const Transform>(entt::exclude<Removed>).each())
	{
		districts[entity] = ecs::commands::DistrictAt(registry, {transform.position.x, transform.position.z});
	}
	const auto nameOf = [&](entt::entity district) -> std::string {
		if (district == entt::null || !registry.Valid(district))
		{
			return "no district";
		}
		const auto* polygon = registry.TryGet<DistrictPolygon>(district);
		return polygon != nullptr ? polygon->name : "no district";
	};
	if (!_objectDistricts.empty())
	{
		_districtChanges.clear();
		for (const auto& [entity, district] : districts)
		{
			const auto before = _objectDistricts.find(entity);
			if (before != _objectDistricts.end() && before->second != district)
			{
				const auto& object = registry.Get<MapObject>(entity);
				_districtChanges.push_back(std::format("{} {}: {} -> {}", ToString(object.kind), object.name,
				                                       nameOf(before->second), nameOf(district)));
			}
		}
		std::ranges::sort(_districtChanges);
		if (!_districtChanges.empty())
		{
			_districtMessage += std::format(" {} map objects are now in a different district (point here for the list).",
			                                _districtChanges.size());
			for (const auto& change : _districtChanges)
			{
				spdlog::info("district change: {}", change);
			}
		}
	}
	_objectDistricts = std::move(districts);
}

std::vector<entt::entity> SelectedVertices(ecs::Registry& registry)
{
	const auto view = registry.View<SelectedVertex>(entt::exclude<Removed>);
	return {view.begin(), view.end()};
}

void ClearDistrictSelection(ecs::Registry& registry)
{
	registry.Raw().clear<SelectedVertex>();
	registry.Raw().clear<SelectedDistrict>();
}

uint32_t MapObjectColour(MapObjectKind kind)
{
	return KindColour(kind);
}

std::vector<entt::entity> SelectedObjects(ecs::Registry& registry)
{
	const auto view = registry.View<Selected>(entt::exclude<Removed>);
	return {view.begin(), view.end()};
}

void ClearSelection(ecs::Registry& registry)
{
	registry.Raw().clear<Selected>();
}

size_t CountMapObjects(const ecs::Registry& registry)
{
	const auto view = registry.View<const MapObject>(entt::exclude<Removed>);
	return static_cast<size_t>(std::distance(view.begin(), view.end()));
}

void DrawObjectsPanel(const ecs::Registry& registry, bool& open)
{
	if (!open)
	{
		return;
	}
	ImGui::SetNextWindowPos({1040.0f, 40.0f}, ImGuiCond_FirstUseEver);
	if (ImGui::Begin("Objects", &open))
	{
		std::array<size_t, static_cast<size_t>(MapObjectKind::Count)> counts {};
		for (const auto& [entity, object] : registry.View<const MapObject>(entt::exclude<Removed>).each())
		{
			if (object.kind < MapObjectKind::Count)
			{
				++counts[static_cast<size_t>(object.kind)];
			}
		}
		for (size_t i = 0; i < counts.size(); ++i)
		{
			ImGui::ColorButton(std::string(ecs::components::k_MapObjectKindNames[i]).c_str(),
			                   ImGui::ColorConvertU32ToFloat4(k_KindColours[i]), ImGuiColorEditFlags_NoTooltip, {12.0f, 12.0f});
			ImGui::SameLine();
			ImGui::Text("%-15s %zu", std::string(ecs::components::k_MapObjectKindNames[i]).c_str(), counts[i]);
		}
		const auto count = [&]<typename Component>() {
			const auto view = registry.View<const Component>(entt::exclude<Removed>);
			return static_cast<size_t>(std::distance(view.begin(), view.end()));
		};
		ImGui::Separator();
		ImGui::Text("Districts: %zu (%zu edges, %zu vertices)", count.template operator()<DistrictPolygon>(),
		            count.template operator()<DistrictEdge>(), count.template operator()<DistrictVertex>());
	}
	ImGui::End();
}

} // namespace moa::editor
