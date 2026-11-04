/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "PathLayer.h"

#include <algorithm>
#include <array>
#include <format>
#include <initializer_list>
#include <utility>
#include <vector>

#include "ECS/Commands/PathCommands.h"
#include "ECS/Components/Editing.h"
#include "ECS/Components/Land.h"
#include "ECS/Components/MapPaths.h"
#include "ECS/Components/ScriptTargets.h"
#include "ECS/Registry.h"
#include "ECS/Systems/CommandSystemInterface.h"
#include "Editor/PathGeometry.h"
#include "Locator.h"

namespace moa::editor
{

namespace
{
using ecs::components::MapPath;
using ecs::components::PathDrawing;
using ecs::components::Removed;
using ecs::components::RoadTypes;
using ecs::components::SelectedPath;

constexpr float k_HoverRadius = 6.0f;
constexpr float k_LineWidth = 2.0f;
constexpr float k_SelectedLineWidth = 3.5f;
constexpr float k_PointSize = 3.0f;
constexpr ImU32 k_SelectedColour = IM_COL32(255, 255, 255, 255);
constexpr ImU32 k_PointColour = IM_COL32(255, 220, 120, 255);
constexpr ImU32 k_LegendBackground = IM_COL32(24, 28, 34, 200);

struct CategoryStyle
{
	const char* name;
	ImU32 colour;
};

constexpr std::array<CategoryStyle, static_cast<size_t>(RoadCategory::Count)> k_Categories {{
    {.name = "Water", .colour = IM_COL32(70, 150, 255, 230)},
    {.name = "Wall, fence or palisade", .colour = IM_COL32(170, 130, 100, 230)},
    {.name = "Road", .colour = IM_COL32(225, 190, 120, 230)},
    {.name = "Footpath", .colour = IM_COL32(235, 230, 200, 200)},
    {.name = "Other", .colour = IM_COL32(200, 120, 200, 230)},
}};

[[nodiscard]] bool HasAny(std::string_view text, std::initializer_list<std::string_view> parts)
{
	for (const auto part : parts)
	{
		if (text.find(part) != std::string_view::npos)
		{
			return true;
		}
	}
	return false;
}

[[nodiscard]] ImU32 PathColour(const ecs::Registry& registry, int32_t roadType)
{
	const auto* types = registry.Context().find<RoadTypes>();
	if (types == nullptr || roadType < 0 || static_cast<size_t>(roadType) >= types->names.size())
	{
		return k_Categories[static_cast<size_t>(RoadCategory::Other)].colour;
	}
	return k_Categories[static_cast<size_t>(CategoryOf(types->names[static_cast<size_t>(roadType)]))].colour;
}

/// The height of the land at a ground position, if the land loaded.
[[nodiscard]] std::optional<float> HeightOfLand(glm::vec2 ground)
{
	if (!Locator::entitiesRegistry::has_value())
	{
		return std::nullopt;
	}
	const auto* land = Locator::entitiesRegistry::value().Context().find<ecs::components::LandHeights>();
	if (land == nullptr || !land->heights.Contains(ground.x, ground.y))
	{
		return std::nullopt;
	}
	return land->heights.HeightAt(ground.x, ground.y);
}

[[nodiscard]] entt::entity SelectedPathEntity(const ecs::Registry& registry)
{
	const auto view = registry.View<const MapPath, const SelectedPath>(entt::exclude<Removed>);
	return view.begin() == view.end() ? entt::null : *view.begin();
}

} // namespace

void SetItemTarget(ecs::Registry& registry, const std::string& name)
{
	if (auto* targets = registry.Context().find<ecs::components::ScriptTargets>(); targets != nullptr)
	{
		const auto low = ImGui::GetItemRectMin();
		const auto high = ImGui::GetItemRectMax();
		targets->points.insert_or_assign(name, glm::vec2((low.x + high.x) * 0.5f, (low.y + high.y) * 0.5f));
	}
}

ImU32 RoadColour(const ecs::Registry& registry, int32_t roadType)
{
	return PathColour(registry, roadType);
}

RoadCategory CategoryOf(std::string_view roadSetName)
{
	if (HasAny(roadSetName, {"Stream", "Pond", "Lake", "Waterfall"}))
	{
		return RoadCategory::Water;
	}
	if (HasAny(roadSetName, {"Wall", "Fence", "Palisade"}))
	{
		return RoadCategory::Wall;
	}
	if (HasAny(roadSetName, {"Road", "Cart", "Conveyor"}))
	{
		return RoadCategory::Road;
	}
	if (HasAny(roadSetName, {"Footpath", "Path", "Planks"}))
	{
		return RoadCategory::Footpath;
	}
	return RoadCategory::Other;
}

std::string RoadTypeName(const ecs::Registry& registry, int32_t roadType)
{
	const auto* types = registry.Context().find<RoadTypes>();
	if (types != nullptr && roadType >= 0 && static_cast<size_t>(roadType) < types->names.size())
	{
		return types->names[static_cast<size_t>(roadType)];
	}
	return std::format("Type {}", roadType);
}

void PathLayer::Draw(const ecs::Registry& registry, ImDrawList& drawList, const MapView& view, ImVec2 pointer, bool hovered,
                     bool editing)
{
	_hoveredPath = entt::null;
	_hoveredPoint.reset();
	const auto ground = view.ToWorld(pointer);
	const auto radius = k_HoverRadius / view.pixelsPerMetre;
	float nearest = radius;
	const auto selected = SelectedPathEntity(registry);

	std::vector<ImVec2> line;
	for (const auto& [entity, path] : registry.View<const MapPath>(entt::exclude<Removed>).each())
	{
		line.clear();
		// The smooth curve of the game when the 3D view made it for these points, else the straight lines.
		const auto* shape = registry.TryGet<ecs::components::PathShape>(entity);
		const bool curved = shape != nullptr && !shape->curve.empty() && shape->source == path.points;
		for (const auto& point : curved ? shape->curve : path.points)
		{
			line.push_back(view.ToScreen(point.x, point.z));
		}
		const bool isSelected = entity == selected;
		drawList.AddPolyline(line.data(), static_cast<int>(line.size()), PathColour(registry, path.roadType), ImDrawFlags_None,
		                     isSelected ? k_SelectedLineWidth : k_LineWidth);
		if (!hovered)
		{
			continue;
		}
		if (const auto segment = paths::FindNearestSegment(path.points, ground); segment && segment->distance < nearest)
		{
			nearest = segment->distance;
			_hoveredPath = entity;
		}
	}

	if (!editing || selected == entt::null)
	{
		return;
	}
	const auto& path = registry.Get<MapPath>(selected);
	line.clear();
	for (const auto& point : path.points)
	{
		line.push_back(view.ToScreen(point.x, point.z));
	}
	drawList.AddPolyline(line.data(), static_cast<int>(line.size()), k_SelectedColour, ImDrawFlags_None, 1.0f);
	for (size_t i = 0; i < line.size(); ++i)
	{
		const auto size = _selectedPoint == i ? k_PointSize + 1.5f : k_PointSize;
		drawList.AddRectFilled({line[i].x - size, line[i].y - size}, {line[i].x + size, line[i].y + size},
		                       _selectedPoint == i ? k_SelectedColour : k_PointColour);
	}
	if (hovered)
	{
		if (const auto point = paths::FindNearestPoint(path.points, ground); point && point->distance < radius)
		{
			_hoveredPoint = point->index;
			_hoveredPath = selected;
		}
	}
}

void PathLayer::DrawLegend(ImDrawList& drawList, ImVec2 origin) const
{
	constexpr float k_Margin = 6.0f;
	constexpr float k_Swatch = 14.0f;
	const auto lineHeight = ImGui::GetTextLineHeight() + 2.0f;
	float width = 0.0f;
	for (const auto& category : k_Categories)
	{
		width = std::max(width, ImGui::CalcTextSize(category.name).x);
	}
	const ImVec2 corner {origin.x + k_Margin, origin.y + k_Margin};
	drawList.AddRectFilled(corner,
	                       {corner.x + width + k_Swatch + 3.0f * k_Margin,
	                        corner.y + lineHeight * static_cast<float>(k_Categories.size()) + k_Margin},
	                       k_LegendBackground, 3.0f);
	for (size_t i = 0; i < k_Categories.size(); ++i)
	{
		const ImVec2 row {corner.x + k_Margin, corner.y + k_Margin * 0.5f + lineHeight * static_cast<float>(i)};
		const auto middle = row.y + lineHeight * 0.5f;
		drawList.AddLine({row.x, middle}, {row.x + k_Swatch, middle}, k_Categories[i].colour, 3.0f);
		drawList.AddText({row.x + k_Swatch + k_Margin, row.y + 1.0f}, IM_COL32(220, 220, 220, 255), k_Categories[i].name);
	}
}

bool PathLayer::Edit(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands, const MapView& view,
                     ImVec2 pointer, bool activated, bool active, bool deactivated)
{
	const auto selected = SelectedPathEntity(registry);
	if (selected == entt::null)
	{
		_selectedPoint.reset();
	}
	else if (_selectedPoint && *_selectedPoint >= registry.Get<MapPath>(selected).points.size())
	{
		// An undo can make the path shorter.
		_selectedPoint.reset();
	}

	if (activated && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
	{
		_movingPoint = false;
		if (_hoveredPoint && selected != entt::null)
		{
			_selectedPoint = _hoveredPoint;
			_movingPoint = true;
			++_dragMergeKey;
		}
		else if (_hoveredPath != entt::null && _hoveredPath != selected)
		{
			ClearSelection(registry);
			registry.Assign<SelectedPath>(_hoveredPath);
			_message =
			    std::format("Selected a path: {}.", RoadTypeName(registry, registry.Get<MapPath>(_hoveredPath).roadType));
		}
		else if (_hoveredPath == entt::null)
		{
			ClearSelection(registry);
		}
		else
		{
			_selectedPoint.reset();
		}
	}

	if (selected != entt::null && _hoveredPath == selected && !_hoveredPoint &&
	    ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
	{
		const auto ground = view.ToWorld(pointer);
		if (auto insert = ecs::commands::MakeInsertPathPoint(registry, selected, ground); insert)
		{
			const auto segment = paths::FindNearestSegment(registry.Get<MapPath>(selected).points, ground);
			commands.Execute(std::move(*insert));
			commands.EndMerge();
			_selectedPoint = segment ? std::optional<size_t>(segment->index + 1) : std::nullopt;
			_message = "Added a path point.";
		}
		else
		{
			_message = "Not added: " + insert.GetError().message;
		}
	}

	if (active && _movingPoint && _selectedPoint && selected != entt::null && ImGui::IsMouseDragging(ImGuiMouseButton_Left))
	{
		const auto ground = view.ToWorld(pointer);
		const auto& point = registry.Get<MapPath>(selected).points[*_selectedPoint];
		if (point.x != ground.x || point.z != ground.y)
		{
			// The frames of one drag join into one command, so one undo puts the point back.
			if (auto move =
			        ecs::commands::MakeMovePathPoint(registry, selected, *_selectedPoint, ground, HeightOfLand, _dragMergeKey);
			    move)
			{
				commands.Execute(std::move(*move));
				_message.clear();
			}
			else
			{
				_message = "Not moved: " + move.GetError().message;
			}
		}
	}

	if (deactivated)
	{
		if (_movingPoint)
		{
			commands.EndMerge();
		}
		_movingPoint = false;
	}
	return _movingPoint;
}

void PathLayer::DeleteSelection(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands)
{
	const auto selected = SelectedPathEntity(registry);
	if (selected == entt::null)
	{
		_message = "Select a path to delete it or one of its points.";
		return;
	}
	if (_selectedPoint)
	{
		if (auto remove = ecs::commands::MakeDeletePathPoint(registry, selected, *_selectedPoint); remove)
		{
			commands.Execute(std::move(*remove));
			commands.EndMerge();
			_selectedPoint.reset();
			_message = "Deleted a path point.";
		}
		else
		{
			_message = "Not deleted: " + remove.GetError().message;
		}
		return;
	}
	if (auto remove = ecs::commands::MakeDeletePath(registry, selected); remove)
	{
		commands.Execute(std::move(*remove));
		commands.EndMerge();
		_message = "Deleted a path.";
	}
	else
	{
		_message = "Not deleted: " + remove.GetError().message;
	}
}

bool PathLayer::DrawTooltip(const ecs::Registry& registry) const
{
	if (_hoveredPath == entt::null || !registry.Valid(_hoveredPath))
	{
		return false;
	}
	const auto& path = registry.Get<MapPath>(_hoveredPath);
	ImGui::BeginTooltip();
	ImGui::Text("Path: %s", RoadTypeName(registry, path.roadType).c_str());
	ImGui::TextDisabled("Road type %d, %.1f m, %zu points%s", path.roadType,
	                    static_cast<double>(paths::PolylineLength(path.points)), path.points.size(),
	                    path.playerPath ? ", made by the player" : "");
	if (_hoveredPoint)
	{
		const auto& point = path.points[*_hoveredPoint];
		ImGui::TextDisabled("Point %zu at (%.1f, %.1f, %.1f)", *_hoveredPoint, static_cast<double>(point.x),
		                    static_cast<double>(point.y), static_cast<double>(point.z));
	}
	ImGui::EndTooltip();
	return true;
}

void PathLayer::ClearSelection(ecs::Registry& registry)
{
	registry.Raw().clear<SelectedPath>();
	_selectedPoint.reset();
	_movingPoint = false;
}

void DrawNewPathControls(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands, std::string_view panel)
{
	auto& drawing = registry.Context().contains<PathDrawing>() ? registry.Context().get<PathDrawing>()
	                                                           : registry.Context().emplace<PathDrawing>();
	const auto* types = registry.Context().find<RoadTypes>();
	const size_t count = types != nullptr ? types->names.size() : 0;
	ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12.0f);
	if (ImGui::BeginCombo(std::format("##newPathType{}", panel).c_str(),
	                      std::format("{}: {}", drawing.roadType, RoadTypeName(registry, drawing.roadType)).c_str()))
	{
		for (size_t i = 0; i < count; ++i)
		{
			const auto type = static_cast<int32_t>(i);
			if (ImGui::Selectable(std::format("{}: {}", i, types->names[i]).c_str(), type == drawing.roadType))
			{
				drawing.roadType = type;
			}
			SetItemTarget(registry, std::format("{}.path.new.type:{}", panel, i));
		}
		ImGui::EndCombo();
	}
	SetItemTarget(registry, std::format("{}.path.new.type", panel));
	ImGui::SameLine();
	if (!drawing.active)
	{
		ImGui::BeginDisabled(count == 0);
		if (ImGui::Button("New path"))
		{
			drawing.active = true;
			drawing.points.clear();
			drawing.message = "Click the land to add points. Enter adds the path.";
		}
		SetItemTarget(registry, std::format("{}.path.new", panel));
		ImGui::EndDisabled();
		return;
	}
	if (ImGui::Button("Add path"))
	{
		static_cast<void>(FinishPathDrawing(registry, commands));
	}
	SetItemTarget(registry, std::format("{}.path.new.finish", panel));
	ImGui::SameLine();
	if (ImGui::Button("Stop"))
	{
		drawing.active = false;
		drawing.points.clear();
		drawing.message = "Stopped the new path.";
	}
}

void AddDrawingPoint(ecs::Registry& registry, glm::vec2 ground)
{
	auto* drawing = registry.Context().find<PathDrawing>();
	if (drawing == nullptr || !drawing->active)
	{
		return;
	}
	const auto height = HeightOfLand(ground);
	drawing->points.emplace_back(ground.x, height.value_or(0.0f), ground.y);
	drawing->message = std::format("{} points. Press Enter or click \"Add path\" to add the path.", drawing->points.size());
}

bool FinishPathDrawing(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands)
{
	auto* drawing = registry.Context().find<PathDrawing>();
	if (drawing == nullptr || !drawing->active)
	{
		return false;
	}
	const auto* types = registry.Context().find<RoadTypes>();
	const size_t count = types != nullptr ? types->names.size() : 0;
	auto add = ecs::commands::MakeAddPath(registry, drawing->points, drawing->roadType, count);
	if (!add)
	{
		drawing->message = "Not added: " + add.GetError().message;
		return false;
	}
	// The history keeps the command, so the pointer stays valid after the move.
	const auto* command = add->get();
	commands.Execute(std::move(*add));
	commands.EndMerge();
	registry.Raw().clear<SelectedPath>();
	if (const auto entity = command->Added(); entity != entt::null && registry.Valid(entity))
	{
		registry.Assign<SelectedPath>(entity);
	}
	drawing->message =
	    std::format("Added a path of {} points: {}.", drawing->points.size(), RoadTypeName(registry, drawing->roadType));
	drawing->points.clear();
	drawing->active = false;
	return true;
}

void PathDrawingKeys(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands)
{
	auto* drawing = registry.Context().find<PathDrawing>();
	if (drawing == nullptr || !drawing->active)
	{
		return;
	}
	if (ImGui::IsKeyPressed(ImGuiKey_Escape))
	{
		drawing->points.clear();
		drawing->active = false;
		drawing->message = "Stopped the new path.";
	}
	else if (ImGui::IsKeyPressed(ImGuiKey_Backspace) && !drawing->points.empty())
	{
		drawing->points.pop_back();
		drawing->message = std::format("{} points.", drawing->points.size());
	}
	else if (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter))
	{
		static_cast<void>(FinishPathDrawing(registry, commands));
	}
}

bool EditPathDrawing(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands, ImDrawList& drawList,
                     const MapView& view, ImVec2 pointer, bool hovered, bool clicked, bool keys)
{
	const auto* drawing = registry.Context().find<PathDrawing>();
	if (drawing == nullptr || !drawing->active)
	{
		return false;
	}
	if (auto* targets = registry.Context().find<ecs::components::ScriptTargets>(); targets != nullptr)
	{
		// An input script finds the screen position of a ground position from these two points.
		const auto origin = view.ToScreen(0.0f, 0.0f);
		const auto unit = view.ToScreen(100.0f, 100.0f);
		targets->points.insert_or_assign("map.ground:0,0", glm::vec2 {origin.x, origin.y});
		targets->points.insert_or_assign("map.ground:100,100", glm::vec2 {unit.x, unit.y});
	}
	const auto colour = PathColour(registry, drawing->roadType);
	std::vector<ImVec2> screen;
	for (const auto& point : drawing->points)
	{
		screen.push_back(view.ToScreen(point.x, point.z));
	}
	if (screen.size() > 1)
	{
		drawList.AddPolyline(screen.data(), static_cast<int>(screen.size()), colour, ImDrawFlags_None, k_SelectedLineWidth);
	}
	if (!screen.empty() && hovered)
	{
		drawList.AddLine(screen.back(), pointer, colour, 1.0f);
	}
	for (const auto& point : screen)
	{
		drawList.AddRectFilled({point.x - k_PointSize, point.y - k_PointSize}, {point.x + k_PointSize, point.y + k_PointSize},
		                       k_PointColour);
	}
	if (clicked && hovered)
	{
		AddDrawingPoint(registry, view.ToWorld(pointer));
	}
	if (keys)
	{
		PathDrawingKeys(registry, commands);
	}
	return true;
}

bool DrawPathInspector(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands, std::string& status)
{
	const auto selected = SelectedPathEntity(registry);
	if (selected == entt::null)
	{
		return false;
	}
	const auto& path = registry.Get<MapPath>(selected);
	ImGui::TextUnformatted("Path");
	ImGui::Separator();
	const auto* types = registry.Context().find<RoadTypes>();
	const size_t count = types != nullptr ? types->names.size() : 0;
	if (ImGui::BeginCombo("Road type", std::format("{}: {}", path.roadType, RoadTypeName(registry, path.roadType)).c_str()))
	{
		for (size_t i = 0; i < count; ++i)
		{
			const auto type = static_cast<int32_t>(i);
			const bool current = type == path.roadType;
			if (ImGui::Selectable(std::format("{}: {}", i, types->names[i]).c_str(), current) && !current)
			{
				if (auto change = ecs::commands::MakeSetRoadType(registry, selected, type, count); change)
				{
					commands.Execute(std::move(*change));
					commands.EndMerge();
				}
				else
				{
					status = "Not changed: " + change.GetError().message;
				}
			}
		}
		ImGui::EndCombo();
	}
	if (count == 0)
	{
		ImGui::TextDisabled("The road sets of the scene did not load, so the road type cannot change.");
	}
	// The combo can change the path, so read it again.
	const auto& current = registry.Get<MapPath>(selected);
	ImGui::Text("%zu points, %.1f m. Original index %d.", current.points.size(),
	            static_cast<double>(paths::PolylineLength(current.points)), current.sourceIndex);
	ImGui::Text("Built %.1f m of %.1f m%s.", static_cast<double>(current.finishedDistance),
	            static_cast<double>(current.cachedLength), current.playerPath ? ", made by the player" : "");
	ImGui::TextDisabled("Edit the points in the Map panel with \"Edit paths\".");
	ImGui::Separator();
	if (ImGui::Button("Delete path"))
	{
		if (auto remove = ecs::commands::MakeDeletePath(registry, selected); remove)
		{
			commands.Execute(std::move(*remove));
			commands.EndMerge();
			status = "Deleted a path.";
		}
		else
		{
			status = "Not deleted: " + remove.GetError().message;
		}
	}
	return true;
}

} // namespace moa::editor
