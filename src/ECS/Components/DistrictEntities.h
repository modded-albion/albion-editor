/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstdint>

#include <string>
#include <vector>

#include <entt/entity/entity.hpp>
#include <glm/vec2.hpp>

namespace moa::ecs::components
{

// The districts are entities, so that the selection, the commands and the undo history work on them as on the map
// objects. A vertex, an edge and a district are each one entity. Edges and districts refer to other entities, not to
// list indices, so an insert or a delete does not change the other entities. The writer makes the indices.

/// A corner of the district borders. Edges of more than one district can share it.
struct DistrictVertex
{
	glm::vec2 position {0.0f}; ///< The ground position: x is the world x, and y is the world z.
	/// The index of the vertex in the original districts, or -1 for a vertex that the user added.
	int32_t sourceIndex = -1;
};

/// A straight part of a border between two vertices, with a district on one side or on both sides.
struct DistrictEdge
{
	entt::entity vertex1 = entt::null;
	entt::entity vertex2 = entt::null;
	entt::entity district1 = entt::null; ///< The district on the side of the normal.
	entt::entity district2 = entt::null; ///< The other district, or null at the edge of the map.
	/// The side of the normal of `district1`: 1 when the normal turns the direction from vertex 1 to vertex 2 a quarter
	/// turn to the left, -1 for a turn to the right.
	int8_t normalSide = 1;
	/// The index of the edge in the original districts, or -1 for an edge that the user added.
	int32_t sourceIndex = -1;
	/// For an added edge: the original edge that it comes from.
	int32_t copyOf = -1;
};

/// One district: its name and the edges of its border, in no particular order.
struct DistrictPolygon
{
	std::string name;
	std::vector<entt::entity> edges;
	int32_t sourceIndex = 0; ///< The index of the district in the original districts.
};

/// A district vertex that the user selected.
struct SelectedVertex
{
};

/// A district that the user selected, for example to change its name.
struct SelectedDistrict
{
};

} // namespace moa::ecs::components
