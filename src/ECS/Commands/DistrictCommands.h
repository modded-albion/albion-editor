/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstdint>

#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <entt/entity/entity.hpp>
#include <glm/vec2.hpp>
#include <moa/common/Result.h>

#include "Commands.h"
#include "ECS/Components/DistrictEntities.h"
#include "ECS/Components/Regions.h"
#include "Editor/DistrictGeometry.h"

namespace moa::ecs::commands
{

/// The state of one district entity (a vertex, an edge, a district or a region row) before or after an edit. An entity that
/// does not exist has the Removed component, so that an undo can bring back the same entity.
struct DistrictEntityState
{
	entt::entity entity = entt::null;
	bool exists = true;
	std::optional<components::DistrictVertex> vertex;
	std::optional<components::DistrictEdge> edge;
	std::optional<components::DistrictPolygon> polygon;
	std::optional<components::RegionRow> region;
};

/// Read the state of a district entity.
[[nodiscard]] DistrictEntityState CaptureDistrictEntity(const Registry& registry, entt::entity entity);

/// Set a district entity to a state.
void RestoreDistrictEntity(Registry& registry, const DistrictEntityState& state);

/// Change district entities: a move of vertices, an insert or a delete of a vertex, a new name, a new or deleted
/// district, or the values of a region row.
class ChangeDistricts final: public Command
{
public:
	/// Commands with the same merge key (not zero) for the same entities join into one entry of the history.
	ChangeDistricts(std::string description, std::vector<DistrictEntityState> before, std::vector<DistrictEntityState> after,
	                uint64_t mergeKey = 0);

	[[nodiscard]] std::string Description() const override { return _description; }
	void Do(Registry& registry) override;
	void Undo(Registry& registry) override;
	[[nodiscard]] bool Merge(const Command& next) override;

	[[nodiscard]] std::span<const DistrictEntityState> After() const { return _after; }

private:
	std::string _description;
	std::vector<DistrictEntityState> _before;
	std::vector<DistrictEntityState> _after;
	uint64_t _mergeKey;
};

/// The edges that use a vertex, without deleted edges.
[[nodiscard]] std::vector<entt::entity> EdgesOfVertex(const Registry& registry, entt::entity vertex);

/// The border of a district: the segments of its edges, without deleted edges.
[[nodiscard]] std::vector<editor::geometry::Segment> DistrictBorder(const Registry& registry, entt::entity district);

/// Return the district that holds the point, or null.
[[nodiscard]] entt::entity DistrictAt(const Registry& registry, glm::vec2 point);

/// Make a command that moves district vertices by an offset. Every edge and district that uses a vertex moves with
/// it. An edit that makes two borders cross, or an edge with no length, gives an error.
[[nodiscard]] Result<std::unique_ptr<ChangeDistricts>>
MakeMoveVertices(const Registry& registry, std::span<const entt::entity> vertices, glm::vec2 offset, uint64_t mergeKey);

/// Make a command that puts a new vertex on an edge, at the point of the edge nearest to `point`. The edge becomes
/// two edges, and the districts on both sides get the new edge. The registry gets the new entities now; they exist
/// only after the command runs.
[[nodiscard]] Result<std::unique_ptr<ChangeDistricts>> MakeInsertVertex(Registry& registry, entt::entity edge, glm::vec2 point);

/// Make a command that deletes a vertex between two edges of the same districts. The two edges become one. The edit
/// gives an error if the vertex is a corner of more than two edges, if a district would have fewer than 3 vertices, or
/// if the new edge crosses a border.
[[nodiscard]] Result<std::unique_ptr<ChangeDistricts>> MakeDeleteVertex(const Registry& registry, entt::entity vertex);

/// Make a command that changes the name of a district.
[[nodiscard]] Result<std::unique_ptr<ChangeDistricts>> MakeRenameDistrict(const Registry& registry, entt::entity district,
                                                                          std::string name, uint64_t mergeKey);

/// The smallest distance between a new corner and an old vertex, and the smallest length of an edge, in metres.
constexpr float k_MinDistrictEdgeLength = 0.05f;

/// The vertices of the border of a district, in the order of the border, without deleted edges. Empty if the edges do
/// not make one closed line.
[[nodiscard]] std::vector<entt::entity> DistrictLoop(const Registry& registry, entt::entity district);

/// Return the district whose name is the same as `name`, with no attention to case, or null. The game finds districts
/// with no attention to case.
[[nodiscard]] entt::entity DistrictNamed(const Registry& registry, std::string_view name);

/// Return the region row whose district id is `districtId`, or null. The game compares the ids with attention to case.
[[nodiscard]] entt::entity RegionOfDistrict(const Registry& registry, std::string_view districtId);

/// Make a command that adds a district with these corners, in order. A corner nearer than `snapDistance` to a vertex
/// uses that vertex, and the side of an edge between two such vertices becomes a border of the new district if the
/// other side has a district. All other borders are new edges. If `addRegionRow` is true and no region row has the
/// name of the district, the command also adds a row for it (locked, with no cost).
///
/// The edit gives an error if the name is empty or is the name of a district, if the corners make fewer than 3
/// vertices or a border that crosses itself, if a new edge crosses or touches a border, or if the new district and a
/// district cover the same ground. The registry gets the new entities now; they exist only after the command runs.
[[nodiscard]] Result<std::unique_ptr<ChangeDistricts>> MakeAddDistrict(Registry& registry, std::span<const glm::vec2> corners,
                                                                       float snapDistance, std::string name, bool addRegionRow);

/// Make a command that deletes a district. An edge between the district and another district stays as an edge of the
/// other district at the edge of the map. The other edges and the vertices that only they use go. The region row of
/// the district stays. The edit gives an error if the district is the last one.
[[nodiscard]] Result<std::unique_ptr<ChangeDistricts>> MakeDeleteDistrict(const Registry& registry, entt::entity district);

/// Make a command that sets the values of a region row. The record id does not change. The edit gives an error if the
/// district id is empty or is the district id of another row, if a cost is below zero, or if nothing changes.
[[nodiscard]] Result<std::unique_ptr<ChangeDistricts>> MakeSetRegion(const Registry& registry, entt::entity row,
                                                                     gamestate::Region value, uint64_t mergeKey);

} // namespace moa::ecs::commands
