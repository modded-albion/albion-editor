/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "DistrictCommands.h"

#include <cctype>
#include <cmath>

#include <algorithm>
#include <array>
#include <format>
#include <iterator>
#include <set>
#include <unordered_map>
#include <utility>

#include <glm/geometric.hpp>

#include "ECS/Components/Editing.h"
#include "ECS/Registry.h"

namespace moa::ecs::commands
{

namespace
{
using components::DistrictEdge;
using components::DistrictPolygon;
using components::DistrictVertex;
using components::RegionRow;
using components::Removed;
using components::SelectedDistrict;
using components::SelectedRegion;
using components::SelectedVertex;
using editor::geometry::Segment;

/// An edge cannot be shorter than this, in metres.
constexpr float k_MinEdgeLength = k_MinDistrictEdgeLength;

/// The positions of vertices after an edit. A vertex that is not here keeps its position.
using Positions = std::unordered_map<entt::entity, glm::vec2>;

/// The vertices of an edge after an edit. An edge that is not here keeps its vertices.
using EdgeEnds = std::unordered_map<entt::entity, std::pair<entt::entity, entt::entity>>;

[[nodiscard]] glm::vec2 PositionOf(const Registry& registry, const Positions& moved, entt::entity vertex)
{
	if (const auto it = moved.find(vertex); it != moved.end())
	{
		return it->second;
	}
	return registry.Get<DistrictVertex>(vertex).position;
}

/// Return an error if an edge that the edit changes has no length or crosses another edge after the edit.
[[nodiscard]] Result<void> CheckBorders(const Registry& registry, const Positions& moved, const EdgeEnds& ends,
                                        const std::set<entt::entity>& removedEdges, const std::set<entt::entity>& changedEdges)
{
	struct Line
	{
		entt::entity edge;
		Segment segment;
	};
	std::vector<Line> lines;
	for (const auto& [entity, edge] : registry.View<const DistrictEdge>(entt::exclude<Removed>).each())
	{
		if (removedEdges.contains(entity))
		{
			continue;
		}
		auto vertex1 = edge.vertex1;
		auto vertex2 = edge.vertex2;
		if (const auto it = ends.find(entity); it != ends.end())
		{
			vertex1 = it->second.first;
			vertex2 = it->second.second;
		}
		lines.push_back({entity, {PositionOf(registry, moved, vertex1), PositionOf(registry, moved, vertex2)}});
	}
	for (const auto& line : lines)
	{
		if (!changedEdges.contains(line.edge))
		{
			continue;
		}
		if (glm::length(line.segment.b - line.segment.a) < k_MinEdgeLength)
		{
			return MakeError("the edit makes a district edge shorter than {} m", k_MinEdgeLength);
		}
		for (const auto& other : lines)
		{
			if (other.edge != line.edge &&
			    editor::geometry::SegmentsCross(line.segment.a, line.segment.b, other.segment.a, other.segment.b))
			{
				return MakeError("the edit makes two district borders cross");
			}
		}
	}
	return {};
}

[[nodiscard]] std::vector<DistrictEntityState> Capture(const Registry& registry, std::span<const entt::entity> entities)
{
	std::vector<DistrictEntityState> states;
	states.reserve(entities.size());
	for (const auto entity : entities)
	{
		states.push_back(CaptureDistrictEntity(registry, entity));
	}
	return states;
}

/// Return the entities of the list once each, in the order of their first place.
[[nodiscard]] std::vector<entt::entity> Unique(std::vector<entt::entity> entities)
{
	std::vector<entt::entity> unique;
	std::set<entt::entity> seen;
	for (const auto entity : entities)
	{
		if (entity != entt::null && seen.insert(entity).second)
		{
			unique.push_back(entity);
		}
	}
	return unique;
}

[[nodiscard]] bool Live(const Registry& registry, entt::entity entity)
{
	return entity != entt::null && registry.Valid(entity) && !registry.Has<Removed>(entity);
}

/// The number of different vertices of the edges of a district, without deleted edges.
[[nodiscard]] size_t VertexCount(const Registry& registry, const DistrictPolygon& polygon)
{
	std::set<entt::entity> vertices;
	for (const auto edgeEntity : polygon.edges)
	{
		if (Live(registry, edgeEntity))
		{
			const auto& edge = registry.Get<DistrictEdge>(edgeEntity);
			vertices.insert(edge.vertex1);
			vertices.insert(edge.vertex2);
		}
	}
	return vertices.size();
}
} // namespace

DistrictEntityState CaptureDistrictEntity(const Registry& registry, entt::entity entity)
{
	DistrictEntityState state {};
	state.entity = entity;
	state.exists = !registry.Has<Removed>(entity);
	if (const auto* vertex = registry.TryGet<DistrictVertex>(entity); vertex != nullptr)
	{
		state.vertex = *vertex;
	}
	if (const auto* edge = registry.TryGet<DistrictEdge>(entity); edge != nullptr)
	{
		state.edge = *edge;
	}
	if (const auto* polygon = registry.TryGet<DistrictPolygon>(entity); polygon != nullptr)
	{
		state.polygon = *polygon;
	}
	if (const auto* region = registry.TryGet<RegionRow>(entity); region != nullptr)
	{
		state.region = *region;
	}
	return state;
}

void RestoreDistrictEntity(Registry& registry, const DistrictEntityState& state)
{
	const auto entity = state.entity;
	if (state.vertex)
	{
		registry.AssignOrReplace<DistrictVertex>(entity, *state.vertex);
	}
	if (state.edge)
	{
		registry.AssignOrReplace<DistrictEdge>(entity, *state.edge);
	}
	if (state.polygon)
	{
		registry.AssignOrReplace<DistrictPolygon>(entity, *state.polygon);
	}
	if (state.region)
	{
		registry.AssignOrReplace<RegionRow>(entity, *state.region);
	}
	if (state.exists)
	{
		if (registry.Has<Removed>(entity))
		{
			registry.Remove<Removed>(entity);
		}
		return;
	}
	if (!registry.Has<Removed>(entity))
	{
		registry.Assign<Removed>(entity);
	}
	if (registry.Has<SelectedVertex>(entity))
	{
		registry.Remove<SelectedVertex>(entity);
	}
	if (registry.Has<SelectedDistrict>(entity))
	{
		registry.Remove<SelectedDistrict>(entity);
	}
	if (registry.Has<SelectedRegion>(entity))
	{
		registry.Remove<SelectedRegion>(entity);
	}
}

ChangeDistricts::ChangeDistricts(std::string description, std::vector<DistrictEntityState> before,
                                 std::vector<DistrictEntityState> after, uint64_t mergeKey)
    : _description(std::move(description))
    , _before(std::move(before))
    , _after(std::move(after))
    , _mergeKey(mergeKey)
{
}

void ChangeDistricts::Do(Registry& registry)
{
	for (const auto& state : _after)
	{
		RestoreDistrictEntity(registry, state);
	}
}

void ChangeDistricts::Undo(Registry& registry)
{
	for (const auto& state : _before)
	{
		RestoreDistrictEntity(registry, state);
	}
}

bool ChangeDistricts::Merge(const Command& next)
{
	const auto* other = dynamic_cast<const ChangeDistricts*>(&next);
	if (other == nullptr || _mergeKey == 0 || other->_mergeKey != _mergeKey || other->_after.size() != _after.size())
	{
		return false;
	}
	for (size_t i = 0; i < _after.size(); ++i)
	{
		if (other->_after[i].entity != _after[i].entity)
		{
			return false;
		}
	}
	_after = other->_after;
	return true;
}

std::vector<entt::entity> EdgesOfVertex(const Registry& registry, entt::entity vertex)
{
	std::vector<entt::entity> edges;
	for (const auto& [entity, edge] : registry.View<const DistrictEdge>(entt::exclude<Removed>).each())
	{
		if (edge.vertex1 == vertex || edge.vertex2 == vertex)
		{
			edges.push_back(entity);
		}
	}
	return edges;
}

std::vector<Segment> DistrictBorder(const Registry& registry, entt::entity district)
{
	std::vector<Segment> border;
	const auto* polygon = registry.TryGet<DistrictPolygon>(district);
	if (polygon == nullptr)
	{
		return border;
	}
	for (const auto edgeEntity : polygon->edges)
	{
		if (Live(registry, edgeEntity))
		{
			const auto& edge = registry.Get<DistrictEdge>(edgeEntity);
			border.push_back(
			    {registry.Get<DistrictVertex>(edge.vertex1).position, registry.Get<DistrictVertex>(edge.vertex2).position});
		}
	}
	return border;
}

entt::entity DistrictAt(const Registry& registry, glm::vec2 point)
{
	for (const auto& [entity, polygon] : registry.View<const DistrictPolygon>(entt::exclude<Removed>).each())
	{
		if (editor::geometry::PointInside(DistrictBorder(registry, entity), point))
		{
			return entity;
		}
	}
	return entt::null;
}

Result<std::unique_ptr<ChangeDistricts>> MakeMoveVertices(const Registry& registry, std::span<const entt::entity> vertices,
                                                          glm::vec2 offset, uint64_t mergeKey)
{
	Positions moved;
	std::set<entt::entity> changedEdges;
	std::vector<entt::entity> touched;
	for (const auto vertex : vertices)
	{
		if (!Live(registry, vertex) || !registry.Has<DistrictVertex>(vertex))
		{
			continue;
		}
		moved[vertex] = registry.Get<DistrictVertex>(vertex).position + offset;
		touched.push_back(vertex);
		for (const auto edge : EdgesOfVertex(registry, vertex))
		{
			changedEdges.insert(edge);
		}
	}
	if (touched.empty())
	{
		return MakeError("no district vertex is selected");
	}
	if (auto check = CheckBorders(registry, moved, {}, {}, changedEdges); !check)
	{
		return check.GetError();
	}
	auto before = Capture(registry, touched);
	auto after = before;
	for (auto& state : after)
	{
		state.vertex->position = moved.at(state.entity);
	}
	auto description =
	    touched.size() == 1 ? std::string("Move 1 district vertex") : std::format("Move {} district vertices", touched.size());
	return std::make_unique<ChangeDistricts>(std::move(description), std::move(before), std::move(after), mergeKey);
}

Result<std::unique_ptr<ChangeDistricts>> MakeInsertVertex(Registry& registry, entt::entity edgeEntity, glm::vec2 point)
{
	if (!Live(registry, edgeEntity) || !registry.Has<DistrictEdge>(edgeEntity))
	{
		return MakeError("the district edge does not exist");
	}
	const auto edge = registry.Get<DistrictEdge>(edgeEntity);
	const auto a = registry.Get<DistrictVertex>(edge.vertex1).position;
	const auto b = registry.Get<DistrictVertex>(edge.vertex2).position;
	float distance = 0.0f;
	const auto position = editor::geometry::NearestPointOnSegment(a, b, point, distance);
	if (glm::length(position - a) < k_MinEdgeLength || glm::length(position - b) < k_MinEdgeLength)
	{
		return MakeError("the new vertex is too near to an end of the edge");
	}

	auto touched = Unique({edgeEntity, edge.district1, edge.district2});
	auto before = Capture(registry, touched);
	auto after = before;

	const auto vertex = registry.Create();
	const auto newEdge = registry.Create();
	for (auto& state : after)
	{
		if (state.entity == edgeEntity)
		{
			state.edge->vertex2 = vertex;
		}
		else if (state.polygon)
		{
			auto& edges = state.polygon->edges;
			const auto it = std::ranges::find(edges, edgeEntity);
			edges.insert(it == edges.end() ? edges.end() : it + 1, newEdge);
		}
	}
	const DistrictVertex newVertex {.position = position, .sourceIndex = -1};
	before.push_back({.entity = vertex, .exists = false, .vertex = newVertex, .edge = {}, .polygon = {}, .region = {}});
	after.push_back({.entity = vertex, .exists = true, .vertex = newVertex, .edge = {}, .polygon = {}, .region = {}});
	auto added = edge;
	added.vertex1 = vertex;
	added.sourceIndex = -1;
	added.copyOf = edge.sourceIndex >= 0 ? edge.sourceIndex : edge.copyOf;
	before.push_back({.entity = newEdge, .exists = false, .vertex = {}, .edge = added, .polygon = {}, .region = {}});
	after.push_back({.entity = newEdge, .exists = true, .vertex = {}, .edge = added, .polygon = {}, .region = {}});
	// The new entities exist only when the command runs.
	for (const auto& state : before)
	{
		if (!state.exists)
		{
			RestoreDistrictEntity(registry, state);
		}
	}
	return std::make_unique<ChangeDistricts>("Insert a district vertex", std::move(before), std::move(after));
}

Result<std::unique_ptr<ChangeDistricts>> MakeDeleteVertex(const Registry& registry, entt::entity vertex)
{
	if (!Live(registry, vertex) || !registry.Has<DistrictVertex>(vertex))
	{
		return MakeError("the district vertex does not exist");
	}
	const auto edges = EdgesOfVertex(registry, vertex);
	if (edges.size() != 2)
	{
		return MakeError("the vertex is a corner of {} edges; only a vertex between two edges can go", edges.size());
	}
	// Keep the edge with a record in the original districts, so that a delete after an insert gives the original back.
	const auto firstIsOriginal = registry.Get<DistrictEdge>(edges[0]).sourceIndex >= 0;
	const auto secondIsOriginal = registry.Get<DistrictEdge>(edges[1]).sourceIndex >= 0;
	const auto keep = firstIsOriginal || !secondIsOriginal ? edges[0] : edges[1];
	const auto drop = keep == edges[0] ? edges[1] : edges[0];
	const auto& kept = registry.Get<DistrictEdge>(keep);
	const auto& dropped = registry.Get<DistrictEdge>(drop);
	const std::set<entt::entity> keptDistricts {kept.district1, kept.district2};
	const std::set<entt::entity> droppedDistricts {dropped.district1, dropped.district2};
	if (keptDistricts != droppedDistricts)
	{
		return MakeError("the vertex is between borders of different districts");
	}
	const auto far = dropped.vertex1 == vertex ? dropped.vertex2 : dropped.vertex1;
	const auto near = kept.vertex1 == vertex ? kept.vertex2 : kept.vertex1;
	if (far == near)
	{
		return MakeError("the vertex is on a district with only two edges");
	}
	for (const auto other : EdgesOfVertex(registry, far))
	{
		const auto& edge = registry.Get<DistrictEdge>(other);
		if (edge.vertex1 == near || edge.vertex2 == near)
		{
			return MakeError("an edge between the two other vertices exists already");
		}
	}
	for (const auto district : keptDistricts)
	{
		if (district != entt::null && VertexCount(registry, registry.Get<DistrictPolygon>(district)) <= 3)
		{
			return MakeError("the district '{}' would have fewer than 3 vertices",
			                 registry.Get<DistrictPolygon>(district).name);
		}
	}

	auto merged = kept;
	(merged.vertex1 == vertex ? merged.vertex1 : merged.vertex2) = far;
	EdgeEnds ends {{keep, {merged.vertex1, merged.vertex2}}};
	if (auto check = CheckBorders(registry, {}, ends, {drop}, {keep}); !check)
	{
		return check.GetError();
	}

	auto touched = Unique({vertex, keep, drop, kept.district1, kept.district2});
	auto before = Capture(registry, touched);
	auto after = before;
	for (auto& state : after)
	{
		if (state.entity == vertex || state.entity == drop)
		{
			state.exists = false;
		}
		else if (state.entity == keep)
		{
			state.edge = merged;
		}
		else if (state.polygon)
		{
			std::erase(state.polygon->edges, drop);
		}
	}
	return std::make_unique<ChangeDistricts>("Delete a district vertex", std::move(before), std::move(after));
}

Result<std::unique_ptr<ChangeDistricts>> MakeRenameDistrict(const Registry& registry, entt::entity district, std::string name,
                                                            uint64_t mergeKey)
{
	if (!Live(registry, district) || !registry.Has<DistrictPolygon>(district))
	{
		return MakeError("the district does not exist");
	}
	if (name.empty())
	{
		return MakeError("a district must have a name");
	}
	const std::array touched {district};
	auto before = Capture(registry, touched);
	auto after = before;
	after.front().polygon->name = std::move(name);
	return std::make_unique<ChangeDistricts>("Rename a district", std::move(before), std::move(after), mergeKey);
}

std::vector<entt::entity> DistrictLoop(const Registry& registry, entt::entity district)
{
	const auto* polygon = registry.TryGet<DistrictPolygon>(district);
	if (polygon == nullptr)
	{
		return {};
	}
	std::unordered_map<entt::entity, std::vector<entt::entity>> neighbours;
	size_t edgeCount = 0;
	entt::entity start = entt::null;
	for (const auto edgeEntity : polygon->edges)
	{
		if (!Live(registry, edgeEntity))
		{
			continue;
		}
		const auto& edge = registry.Get<DistrictEdge>(edgeEntity);
		neighbours[edge.vertex1].push_back(edge.vertex2);
		neighbours[edge.vertex2].push_back(edge.vertex1);
		start = start == entt::null ? edge.vertex1 : start;
		++edgeCount;
	}
	if (edgeCount < 3 || std::ranges::any_of(neighbours, [](const auto& item) { return item.second.size() != 2; }))
	{
		return {};
	}
	std::vector<entt::entity> loop;
	entt::entity previous = entt::null;
	entt::entity current = start;
	do
	{
		loop.push_back(current);
		const auto& next = neighbours.at(current);
		const auto following = next[0] != previous ? next[0] : next[1];
		previous = current;
		current = following;
	} while (current != start && loop.size() <= edgeCount);
	if (current != start || loop.size() != edgeCount)
	{
		return {};
	}
	return loop;
}

entt::entity DistrictNamed(const Registry& registry, std::string_view name)
{
	const auto lower = [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); };
	for (const auto& [entity, polygon] : registry.View<const DistrictPolygon>(entt::exclude<Removed>).each())
	{
		if (std::ranges::equal(polygon.name, name, {}, lower, lower))
		{
			return entity;
		}
	}
	return entt::null;
}

entt::entity RegionOfDistrict(const Registry& registry, std::string_view districtId)
{
	for (const auto& [entity, row] : registry.View<const RegionRow>(entt::exclude<Removed>).each())
	{
		if (row.value.districtId == districtId)
		{
			return entity;
		}
	}
	return entt::null;
}

Result<std::unique_ptr<ChangeDistricts>> MakeAddDistrict(Registry& registry, std::span<const glm::vec2> corners,
                                                         float snapDistance, std::string name, bool addRegionRow)
{
	if (name.empty())
	{
		return MakeError("a district must have a name");
	}
	if (DistrictNamed(registry, name) != entt::null)
	{
		return MakeError("a district with the name '{}' exists", name);
	}

	// Each corner is an old vertex near it, or a new vertex.
	struct Corner
	{
		entt::entity vertex = entt::null;
		glm::vec2 position {0.0f};
	};
	std::vector<Corner> points;
	for (const auto corner : corners)
	{
		Corner point {.vertex = entt::null, .position = corner};
		auto best = snapDistance;
		for (const auto& [entity, vertex] : registry.View<const DistrictVertex>(entt::exclude<Removed>).each())
		{
			if (const auto distance = glm::length(vertex.position - corner); distance <= best)
			{
				best = distance;
				point = {.vertex = entity, .position = vertex.position};
			}
		}
		if (!points.empty() && glm::length(points.back().position - point.position) < k_MinEdgeLength)
		{
			continue;
		}
		points.push_back(point);
	}
	if (points.size() > 1 && glm::length(points.front().position - points.back().position) < k_MinEdgeLength)
	{
		points.pop_back();
	}
	if (points.size() < 3)
	{
		return MakeError("a district needs at least 3 corners");
	}
	std::set<entt::entity> oldVertices;
	for (const auto& point : points)
	{
		if (point.vertex != entt::null && !oldVertices.insert(point.vertex).second)
		{
			return MakeError("the border of the new district uses a vertex two times");
		}
	}

	// Put the corners in the counterclockwise order, so that the new district is on the left of each edge.
	const auto count = points.size();
	double area = 0.0;
	for (size_t i = 0; i < count; ++i)
	{
		const auto& a = points[i].position;
		const auto& b = points[(i + 1) % count].position;
		area += static_cast<double>(a.x) * b.y - static_cast<double>(b.x) * a.y;
	}
	if (std::abs(area) < static_cast<double>(k_MinEdgeLength * k_MinEdgeLength))
	{
		return MakeError("the new district has no area");
	}
	if (area < 0.0)
	{
		std::ranges::reverse(points);
	}
	std::vector<Segment> border;
	for (size_t i = 0; i < count; ++i)
	{
		border.push_back({points[i].position, points[(i + 1) % count].position});
	}
	for (size_t i = 0; i < count; ++i)
	{
		for (size_t j = i + 1; j < count; ++j)
		{
			const bool adjacent = j == i + 1 || (i == 0 && j == count - 1);
			if (!adjacent && editor::geometry::SegmentsCross(border[i].a, border[i].b, border[j].a, border[j].b))
			{
				return MakeError("the border of the new district crosses itself");
			}
		}
	}

	// An edge between two old vertices is a border of the new district if the other side has a district.
	const auto nameOf = [&](entt::entity entity) {
		const auto* polygon = entity != entt::null ? registry.TryGet<DistrictPolygon>(entity) : nullptr;
		return polygon != nullptr ? polygon->name : std::string("no district");
	};
	std::vector<entt::entity> sharedEdges(count, entt::entity {entt::null});
	for (size_t i = 0; i < count; ++i)
	{
		const auto& a = points[i];
		const auto& b = points[(i + 1) % count];
		if (a.vertex == entt::null || b.vertex == entt::null)
		{
			continue;
		}
		for (const auto edgeEntity : EdgesOfVertex(registry, a.vertex))
		{
			const auto& edge = registry.Get<DistrictEdge>(edgeEntity);
			if (edge.vertex1 != b.vertex && edge.vertex2 != b.vertex)
			{
				continue;
			}
			if (edge.district2 != entt::null)
			{
				return MakeError("the edge between two corners has a district on both sides");
			}
			const auto normal =
			    editor::geometry::EdgeNormal(registry.Get<DistrictVertex>(edge.vertex1).position,
			                                 registry.Get<DistrictVertex>(edge.vertex2).position, edge.normalSide);
			const auto direction = b.position - a.position;
			const glm::vec2 left {-direction.y, direction.x};
			if (edge.district1 != entt::null && glm::dot(normal, left) > 0.0f)
			{
				return MakeError("the new district covers the ground of '{}'", nameOf(edge.district1));
			}
			sharedEdges[i] = edgeEntity;
		}
	}

	// A new edge must not cross or touch a border.
	for (const auto& [entity, edge] : registry.View<const DistrictEdge>(entt::exclude<Removed>).each())
	{
		const auto& a = registry.Get<DistrictVertex>(edge.vertex1).position;
		const auto& b = registry.Get<DistrictVertex>(edge.vertex2).position;
		for (size_t i = 0; i < count; ++i)
		{
			if (sharedEdges[i] == entt::null && editor::geometry::SegmentsCross(border[i].a, border[i].b, a, b))
			{
				return MakeError("a border of the new district crosses or touches the border of '{}'", nameOf(edge.district1));
			}
		}
	}
	// No district can be inside the new district, and the new district cannot be inside a district.
	for (const auto& [entity, vertex] : registry.View<const DistrictVertex>(entt::exclude<Removed>).each())
	{
		if (!oldVertices.contains(entity) && editor::geometry::PointInside(border, vertex.position))
		{
			return MakeError("the new district covers the ground of a district");
		}
	}
	const auto first = border.front().b - border.front().a;
	const auto inward = glm::normalize(glm::vec2 {-first.y, first.x});
	const auto probe = (border.front().a + border.front().b) * 0.5f + inward * std::min(0.01f, 0.1f * glm::length(first));
	if (const auto inside = DistrictAt(registry, probe); inside != entt::null)
	{
		return MakeError("the new district covers the ground of '{}'", nameOf(inside));
	}

	std::vector<DistrictEntityState> before;
	std::vector<DistrictEntityState> after;
	const auto district = registry.Create();
	std::vector<entt::entity> vertices;
	for (const auto& point : points)
	{
		if (point.vertex != entt::null)
		{
			vertices.push_back(point.vertex);
			continue;
		}
		const auto vertex = registry.Create();
		const DistrictVertex value {.position = point.position, .sourceIndex = -1};
		before.push_back({.entity = vertex, .exists = false, .vertex = value, .edge = {}, .polygon = {}, .region = {}});
		after.push_back({.entity = vertex, .exists = true, .vertex = value, .edge = {}, .polygon = {}, .region = {}});
		vertices.push_back(vertex);
	}
	DistrictPolygon polygon {.name = std::move(name), .edges = {}, .sourceIndex = -1};
	for (size_t i = 0; i < count; ++i)
	{
		if (sharedEdges[i] != entt::null)
		{
			auto state = CaptureDistrictEntity(registry, sharedEdges[i]);
			before.push_back(state);
			state.edge->district2 = district;
			after.push_back(std::move(state));
			polygon.edges.push_back(sharedEdges[i]);
			continue;
		}
		const auto edge = registry.Create();
		const DistrictEdge value {
		    .vertex1 = vertices[i],
		    .vertex2 = vertices[(i + 1) % count],
		    .district1 = district,
		    .district2 = entt::null,
		    .normalSide = 1,
		    .sourceIndex = -1,
		    .copyOf = -1,
		};
		before.push_back({.entity = edge, .exists = false, .vertex = {}, .edge = value, .polygon = {}, .region = {}});
		after.push_back({.entity = edge, .exists = true, .vertex = {}, .edge = value, .polygon = {}, .region = {}});
		polygon.edges.push_back(edge);
	}
	auto description = std::format("Add the district {}", polygon.name);
	if (addRegionRow && RegionOfDistrict(registry, polygon.name) == entt::null)
	{
		std::vector<gamestate::Region> rows;
		for (const auto& [entity, row] : registry.View<const RegionRow>().each())
		{
			rows.push_back(row.value);
		}
		const RegionRow row {
		    .sourceIndex = -1,
		    .copyOf = -1,
		    .value = {.id = gamestate::NewRegionId(rows),
		              .districtId = polygon.name,
		              .name = polygon.name,
		              .manufactures = {},
		              .flavourText = {},
		              .moneyCost = 0,
		              .legacyGemCost = 0,
		              .locked = true,
		              .imageName = {},
		              .unlockScript = {}},
		};
		const auto entity = registry.Create();
		before.push_back({.entity = entity, .exists = false, .vertex = {}, .edge = {}, .polygon = {}, .region = row});
		after.push_back({.entity = entity, .exists = true, .vertex = {}, .edge = {}, .polygon = {}, .region = row});
		description += " and its region row";
	}
	before.push_back({.entity = district, .exists = false, .vertex = {}, .edge = {}, .polygon = polygon, .region = {}});
	after.push_back({.entity = district, .exists = true, .vertex = {}, .edge = {}, .polygon = polygon, .region = {}});
	// The new entities exist only when the command runs.
	for (const auto& state : before)
	{
		if (!state.exists)
		{
			RestoreDistrictEntity(registry, state);
		}
	}
	return std::make_unique<ChangeDistricts>(std::move(description), std::move(before), std::move(after));
}

Result<std::unique_ptr<ChangeDistricts>> MakeDeleteDistrict(const Registry& registry, entt::entity district)
{
	if (!Live(registry, district) || !registry.Has<DistrictPolygon>(district))
	{
		return MakeError("the district does not exist");
	}
	const auto districts = registry.View<const DistrictPolygon>(entt::exclude<Removed>);
	if (std::distance(districts.begin(), districts.end()) <= 1)
	{
		return MakeError("the last district cannot go");
	}
	const auto& polygon = registry.Get<DistrictPolygon>(district);
	std::vector<entt::entity> touched {district};
	std::set<entt::entity> removedEdges;
	for (const auto edgeEntity : polygon.edges)
	{
		if (!Live(registry, edgeEntity))
		{
			continue;
		}
		touched.push_back(edgeEntity);
		const auto& edge = registry.Get<DistrictEdge>(edgeEntity);
		if ((edge.district1 == district ? edge.district2 : edge.district1) == entt::null)
		{
			removedEdges.insert(edgeEntity);
		}
	}
	std::set<entt::entity> removedVertices;
	for (const auto edgeEntity : removedEdges)
	{
		const auto& edge = registry.Get<DistrictEdge>(edgeEntity);
		for (const auto vertex : {edge.vertex1, edge.vertex2})
		{
			const auto edges = EdgesOfVertex(registry, vertex);
			if (std::ranges::all_of(edges, [&](entt::entity other) { return removedEdges.contains(other); }))
			{
				removedVertices.insert(vertex);
			}
		}
	}
	touched.insert(touched.end(), removedVertices.begin(), removedVertices.end());
	auto before = Capture(registry, Unique(std::move(touched)));
	auto after = before;
	for (auto& state : after)
	{
		if (state.entity == district || removedEdges.contains(state.entity) || removedVertices.contains(state.entity))
		{
			state.exists = false;
		}
		else if (state.edge)
		{
			// The other district keeps the edge. Its normal must point into its first district.
			auto& edge = *state.edge;
			if (edge.district1 == district)
			{
				edge.district1 = edge.district2;
				edge.normalSide = static_cast<int8_t>(-edge.normalSide);
			}
			edge.district2 = entt::null;
		}
	}
	return std::make_unique<ChangeDistricts>(std::format("Delete the district {}", polygon.name), std::move(before),
	                                         std::move(after));
}

Result<std::unique_ptr<ChangeDistricts>> MakeSetRegion(const Registry& registry, entt::entity row, gamestate::Region value,
                                                       uint64_t mergeKey)
{
	if (!Live(registry, row) || !registry.Has<RegionRow>(row))
	{
		return MakeError("the region row does not exist");
	}
	const auto& current = registry.Get<RegionRow>(row).value;
	value.id = current.id;
	if (value.districtId.empty())
	{
		return MakeError("a region must have a district id");
	}
	if (value.moneyCost < 0 || value.legacyGemCost < 0)
	{
		return MakeError("a cost cannot be below zero");
	}
	if (value == current)
	{
		return MakeError("the region does not change");
	}
	for (const auto& [entity, other] : registry.View<const RegionRow>(entt::exclude<Removed>).each())
	{
		if (entity != row && other.value.districtId == value.districtId)
		{
			return MakeError("the district id '{}' is the id of another region", value.districtId);
		}
	}
	const std::array touched {row};
	auto before = Capture(registry, touched);
	auto after = before;
	after.front().region->value = std::move(value);
	auto description = std::format("Change the region {}", after.front().region->value.districtId);
	return std::make_unique<ChangeDistricts>(std::move(description), std::move(before), std::move(after), mergeKey);
}

} // namespace moa::ecs::commands
