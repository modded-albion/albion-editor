/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "DistrictArchetypes.h"

#include <cstdint>

#include <vector>

#include "ECS/Components/DistrictEntities.h"
#include "ECS/Registry.h"
#include "Editor/DistrictGeometry.h"

namespace moa::ecs::archetypes
{

size_t CreateDistricts(Registry& registry, const gamestate::DistrictMap& map)
{
	using namespace components;

	std::vector<entt::entity> vertices;
	vertices.reserve(map.vertices.size());
	for (size_t i = 0; i < map.vertices.size(); ++i)
	{
		const auto entity = registry.Create();
		registry.Assign<DistrictVertex>(entity, DistrictVertex {.position = {map.vertices[i].x, map.vertices[i].y},
		                                                        .sourceIndex = static_cast<int32_t>(i)});
		vertices.push_back(entity);
	}

	std::vector<entt::entity> districts;
	districts.reserve(map.districts.size());
	for (size_t i = 0; i < map.districts.size(); ++i)
	{
		const auto entity = registry.Create();
		registry.Assign<DistrictPolygon>(
		    entity, DistrictPolygon {.name = map.districts[i].name, .edges = {}, .sourceIndex = static_cast<int32_t>(i)});
		districts.push_back(entity);
	}
	const auto district = [&](int32_t index) {
		return index >= 0 && static_cast<size_t>(index) < districts.size() ? districts[static_cast<size_t>(index)]
		                                                                   : entt::entity {entt::null};
	};

	std::vector<entt::entity> edges;
	edges.reserve(map.edges.size());
	for (size_t i = 0; i < map.edges.size(); ++i)
	{
		const auto& edge = map.edges[i];
		const auto& a = map.vertices[static_cast<size_t>(edge.vertex1)];
		const auto& b = map.vertices[static_cast<size_t>(edge.vertex2)];
		const auto entity = registry.Create();
		registry.Assign<DistrictEdge>(entity, DistrictEdge {
		                                          .vertex1 = vertices[static_cast<size_t>(edge.vertex1)],
		                                          .vertex2 = vertices[static_cast<size_t>(edge.vertex2)],
		                                          .district1 = district(edge.district1),
		                                          .district2 = district(edge.district2),
		                                          .normalSide = editor::geometry::NormalSide(
		                                              {a.x, a.y}, {b.x, b.y}, {edge.perpendicular.x, edge.perpendicular.y}),
		                                          .sourceIndex = static_cast<int32_t>(i),
		                                          .copyOf = -1,
		                                      });
		edges.push_back(entity);
	}

	for (size_t i = 0; i < map.districts.size(); ++i)
	{
		auto& polygon = registry.Get<DistrictPolygon>(districts[i]);
		for (const auto index : map.districts[i].edges)
		{
			polygon.edges.push_back(edges[static_cast<size_t>(index)]);
		}
	}
	return districts.size();
}

} // namespace moa::ecs::archetypes
