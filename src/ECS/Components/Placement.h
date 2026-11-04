/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstdint>

#include <string>

#include <glm/vec3.hpp>

#include "MapObject.h"

namespace moa::ecs::components
{

/// The object that the user picked in the Place panel. While the registry context has one with a name, a click on the
/// land in the 3D view places a new object of this kind.
struct Placement
{
	/// The key of the picked item in the list; empty when no object is picked.
	std::string name;
	std::string label; ///< The name of the picked item that the panel shows.
	MapObjectKind kind = MapObjectKind::Decoration;
	std::string recordName;     ///< The name that the new record keeps (`m_name`, or the block id of a wild block).
	std::string prefab;         ///< The prefab that shows the object, or the set piece of a building.
	std::string design;         ///< The design text of a building or a wild block.
	std::string displayName;    ///< The name that the game shows.
	std::string content;        ///< The content of a treasure pit or a treasure chest.
	float radius = 0.0f;        ///< The radius of a farm.
	int32_t templateIndex = -1; ///< The record of the start map that the new record copies.
	float yaw = 0.0f;           ///< The turn of the next object about the y axis, in degrees.
};

/// The entity that shows the picked object under the pointer in the 3D view. It has an `Appearance`, so that the
/// object model system gives it a model, but no `MapObject`: the map views, the picks and the saves do not see it.
struct PlacementGhost
{
	glm::vec3 position {0.0f};
	float yaw = 0.0f;
	bool visible = false;
};

} // namespace moa::ecs::components
