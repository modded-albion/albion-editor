/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <string>
#include <unordered_map>
#include <vector>

#include <entt/entity/entity.hpp>
#include <glm/vec2.hpp>

#include "PathLayer.h"
#include "RegionLayer.h"

namespace moa::ecs
{
class Registry;
namespace systems
{
class CommandSystemInterface;
} // namespace systems
} // namespace moa::ecs

namespace moa::ecs::components
{
enum class MapObjectKind : uint8_t;
} // namespace moa::ecs::components

namespace moa::editor
{

/// The colour of a kind of map object in the 2D and 3D views, as ImGui packs it (0xAABBGGRR).
[[nodiscard]] uint32_t MapObjectColour(ecs::components::MapObjectKind kind);

/// A view of the map from above: districts, paths, buildings, decorations and other map objects. The user moves the view
/// with the mouse and turns the wheel to zoom. A click selects an object, shift and click adds or removes one, and a
/// drag of a selected object moves the selection. Each move is a command, so the user can undo it.
class MapPanel
{
public:
	void Draw(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands, bool& open);

private:
	/// Put the whole map in the view.
	void Frame(const ecs::Registry& registry, glm::vec2 canvasSize);

	/// Find the district of each map object, and tell the user which objects are in a different district than at the
	/// last check. An edit of the districts does not change the objects.
	void CheckObjectDistricts(const ecs::Registry& registry);

	glm::vec2 _center {0.0f, 0.0f}; ///< The world position (x, z) at the middle of the view.
	float _pixelsPerMetre = 1.0f;
	bool _framed = false;
	bool _movingObjects = false; ///< The left button drags the selection, not the view.
	glm::vec2 _lastDragWorld {}; ///< The world position (x, z) of the pointer at the last frame of a drag.
	uint64_t _dragMergeKey = 0;  ///< The frames of one drag join into one command with this key.

	bool _editDistricts = false;               ///< The mouse edits the district vertices, not the map objects.
	bool _movingVertices = false;              ///< The left button drags the selected district vertices.
	std::string _districtMessage;              ///< The result of the last district edit, under the tool bar.
	std::vector<std::string> _districtChanges; ///< The objects that changed district at the last check.
	/// The district of each map object at the last check. It is empty until the first check.
	std::unordered_map<entt::entity, entt::entity> _objectDistricts;

	bool _editPaths = false; ///< The mouse edits the paths, not the map objects.
	bool _showTrees = true;  ///< Show the trees of the land.
	PathLayer _paths;
	RegionFills _regionFills;
};

/// The selected map objects, which are not deleted.
[[nodiscard]] std::vector<entt::entity> SelectedObjects(ecs::Registry& registry);

/// Remove the selection of all the map objects.
void ClearSelection(ecs::Registry& registry);

/// The selected district vertices, which are not deleted.
[[nodiscard]] std::vector<entt::entity> SelectedVertices(ecs::Registry& registry);

/// Remove the selection of all the district vertices and districts.
void ClearDistrictSelection(ecs::Registry& registry);

/// A list of the number of map objects of each kind.
void DrawObjectsPanel(const ecs::Registry& registry, bool& open);

/// The number of map objects that are not deleted.
[[nodiscard]] size_t CountMapObjects(const ecs::Registry& registry);

} // namespace moa::editor
