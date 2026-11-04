/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <optional>
#include <string>
#include <string_view>

#include <entt/entity/entity.hpp>
#include <glm/vec2.hpp>
#include <imgui.h>

namespace moa::ecs
{
class Registry;
namespace systems
{
class CommandSystemInterface;
} // namespace systems
} // namespace moa::ecs

namespace moa::editor
{

/// The groups of road sets that the map shows in different colours.
enum class RoadCategory : uint8_t
{
	Water,
	Wall,
	Road,
	Footpath,
	Other,
	Count,
};

/// Find the group of a road set from its name.
[[nodiscard]] RoadCategory CategoryOf(std::string_view roadSetName);

/// The name of a road type: the name of its road set, or its number if the road sets did not load.
[[nodiscard]] std::string RoadTypeName(const ecs::Registry& registry, int32_t roadType);

/// The colour of a road type in the map and in the 3D view: the colour of its group in the legend.
[[nodiscard]] ImU32 RoadColour(const ecs::Registry& registry, int32_t roadType);

/// The relation between the world (x, z) and the screen of the Map panel.
struct MapView
{
	glm::vec2 middle {}; ///< The screen position of the middle of the canvas.
	glm::vec2 center {}; ///< The world position (x, z) at the middle of the canvas.
	float pixelsPerMetre = 1.0f;

	[[nodiscard]] ImVec2 ToScreen(float x, float z) const
	{
		return {middle.x + (x - center.x) * pixelsPerMetre, middle.y - (z - center.y) * pixelsPerMetre};
	}
	[[nodiscard]] glm::vec2 ToWorld(ImVec2 screen) const
	{
		return {center.x + (screen.x - middle.x) / pixelsPerMetre, center.y - (screen.y - middle.y) / pixelsPerMetre};
	}
};

/// The paths of the map in the Map panel: lines in the colour of their road set, a legend, and a tooltip with the
/// road set and the length. In the path edit mode, a click selects a path, a drag moves a point of the selected path,
/// a double-click on the selected path adds a point, and Delete removes the selected point or the selected path. Each
/// edit is a command, so the user can undo it.
class PathLayer
{
public:
	/// Draw the paths, and find the path under the pointer. Call before the map objects are drawn.
	void Draw(const ecs::Registry& registry, ImDrawList& drawList, const MapView& view, ImVec2 pointer, bool hovered,
	          bool editing);

	/// Draw the colours of the road groups in a corner of the canvas.
	void DrawLegend(ImDrawList& drawList, ImVec2 origin) const;

	/// Use the mouse for the path edits. `activated`, `active` and `deactivated` are the states of the canvas.
	/// Return true while a drag moves a point, so that the view does not move.
	bool Edit(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands, const MapView& view, ImVec2 pointer,
	          bool activated, bool active, bool deactivated);

	/// Delete the selected point, or the selected path if no point is selected.
	void DeleteSelection(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands);

	/// Show the path under the pointer in a tooltip. Return true if there is one.
	bool DrawTooltip(const ecs::Registry& registry) const;

	/// Remove the selection of the paths and of their points.
	void ClearSelection(ecs::Registry& registry);

	[[nodiscard]] const std::string& Message() const { return _message; }

private:
	entt::entity _hoveredPath = entt::null;
	std::optional<size_t> _hoveredPoint; ///< A point of the selected path under the pointer.
	std::optional<size_t> _selectedPoint;
	bool _movingPoint = false;
	uint64_t _dragMergeKey = 0;
	std::string _message;
};

/// Give the last ImGui item a name that an input script can point at (see `ScriptTargets`).
void SetItemTarget(ecs::Registry& registry, const std::string& name);

/// The controls of the draw mode for a new path: the road set of the new path, and the buttons that start, finish
/// and stop the draw mode. The Map panel and the 3D view show them; `panel` starts the names of their script targets.
void DrawNewPathControls(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands, std::string_view panel);

/// Add a point to the new path at a ground position (x, z). The point gets the height of the land there.
void AddDrawingPoint(ecs::Registry& registry, glm::vec2 ground);

/// Add the new path of the draw mode with one command, if the game would accept it. Stop the draw mode when the path
/// is added. Return true if the path is added.
bool FinishPathDrawing(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands);

/// Use the keys of the draw mode: Enter adds the path, Backspace removes the last point and Escape stops the mode.
void PathDrawingKeys(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands);

/// The draw mode for a new path on the Map panel, while the registry context has an active `PathDrawing`. A click adds
/// a point. Enter adds the path with a command; Backspace removes the last point and Escape stops the draw mode.
///
/// Draw the points and take the input of the canvas. Return true while the draw mode is on: the Map panel then does
/// not select or move objects.
bool EditPathDrawing(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands, ImDrawList& drawList,
                     const MapView& view, ImVec2 pointer, bool hovered, bool clicked, bool keys);

/// Show the selected path in the Inspector and let the user change its road set or delete it. Return true if a path
/// is selected.
bool DrawPathInspector(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands, std::string& status);

} // namespace moa::editor
