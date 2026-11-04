/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstdint>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <moa/common/Result.h>

#include "GameState.h"

namespace moa::gamestate
{

struct EditedDistrictVertex
{
	Vec2 position;
	/// The index of the vertex in the original JSON, or -1 for a new vertex.
	int32_t sourceIndex = -1;
};

struct EditedDistrictEdge
{
	int32_t vertex1 = 0; ///< An index into `EditedDistricts::vertices`.
	int32_t vertex2 = 0;
	int32_t district1 = -1; ///< An index into `EditedDistricts::districts`, or -1 for the edge of the map.
	int32_t district2 = -1;
	/// The new normal on the side of `district1`. Without a value, the writer keeps the original normal.
	std::optional<Vec2> perpendicular;
	/// The index of the edge in the original JSON, or -1 for a new edge.
	int32_t sourceIndex = -1;
	/// For a new edge: the index of the original edge that the new edge comes from. The writer keeps the fields of
	/// that edge that the editor does not change.
	int32_t copyOf = -1;
};

struct EditedDistrict
{
	std::string name;
	std::vector<int32_t> edges; ///< Indices into `EditedDistricts::edges`.
	/// The index of the district in the original JSON, or -1 for a new district.
	int32_t sourceIndex = 0;
	/// The audio of a new district (`m_audioID`). A district of the original keeps its value.
	std::string audioId;
};

/// The districts after an edit, in the order to write them. A vertex, an edge or a district of the original JSON that is
/// not here is deleted. The districts of the original come first, in their original order, and new districts follow.
struct EditedDistricts
{
	std::vector<EditedDistrictVertex> vertices;
	std::vector<EditedDistrictEdge> edges;
	std::vector<EditedDistrict> districts;
};

/// Write a districts JSON: the original JSON with the edited vertices, edges and districts.
///
/// The writer keeps every key and value of the original that the editor does not change, in the original order. In a
/// record, it writes a field only when the value is different from the original value. A district keeps its list of
/// edges if the list is the same. The audio spheres, the unlocks and the other keys do not change. The line ends of
/// the original (CR LF or LF) stay.
[[nodiscard]] Result<std::string> WriteDistricts(std::string_view originalJson, const EditedDistricts& edited);

/// Make an EditedDistricts that holds the districts with no change, in the original order.
[[nodiscard]] EditedDistricts UnchangedDistricts(const DistrictMap& map);

} // namespace moa::gamestate
