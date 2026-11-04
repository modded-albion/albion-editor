/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#define LOCATOR_IMPLEMENTATIONS

#include "PathShapeSystem.h"

#include <algorithm>
#include <limits>
#include <optional>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

#include <glm/common.hpp>

#include "ECS/Components/Editing.h"
#include "ECS/Components/Land.h"
#include "ECS/Components/MapPaths.h"
#include "ECS/Registry.h"
#include "ECS/Systems/ObjectModelSystemInterface.h"
#include "Editor/PathSpline.h"
#include "Resources/ResourceTypes.h"

namespace moa::ecs::systems
{

namespace
{
using components::MapPath;
using components::PathShape;
using components::Removed;
using components::RoadTypeShape;

/// The distance between two points of the curve on the ground, in metres.
constexpr float k_CurveStep = 2.0f;
/// The game puts the pieces this much higher than the land and the height adjustment of the road set.
constexpr float k_PieceLift = 0.3f;

/// Return how the game shows a road type, or no value if the road sets did not load.
[[nodiscard]] std::optional<RoadTypeShape> ShapeOf(const Registry& registry, int32_t roadType)
{
	const auto* types = registry.Context().find<components::RoadTypes>();
	if (types == nullptr || roadType < 0 || static_cast<size_t>(roadType) >= types->shapes.size())
	{
		return std::nullopt;
	}
	return types->shapes[static_cast<size_t>(roadType)];
}

[[nodiscard]] std::optional<editor::paths::PieceFrame> FrameOf(const resources::RenderModel* model)
{
	if (model == nullptr || model->parts.empty())
	{
		return std::nullopt;
	}
	return editor::paths::PieceFrame {.start = model->boundsMin.x, .length = model->boundsMax.x - model->boundsMin.x};
}

/// The pieces of a road set that are ready, and a list of their sizes that changes when a piece becomes ready.
/// The straight sections are all ready, or the result has none.
[[nodiscard]] editor::paths::SectionSet SectionsOf(const ObjectModelSystemInterface& models, int32_t roadType,
                                                   const std::optional<RoadTypeShape>& type, std::vector<float>& sizes)
{
	editor::paths::SectionSet sections;
	sizes.clear();
	if (!type || type->splatOnly)
	{
		return sections;
	}
	const auto count = models.RoadStraightCount(roadType);
	for (size_t i = 0; i < count; ++i)
	{
		const auto frame = FrameOf(models.RoadPieceModel(roadType, RoadPiece::Straight, i));
		if (!frame)
		{
			sections.straights.clear();
			break;
		}
		sections.straights.push_back(*frame);
	}
	sections.cap = FrameOf(models.RoadPieceModel(roadType, RoadPiece::Cap));
	sections.capEnd = FrameOf(models.RoadPieceModel(roadType, RoadPiece::CapEnd));
	sections.inset = type->extrudeInset;
	sections.onlyWholeSections = type->onlyWholeSections;
	for (const auto& frame : sections.straights)
	{
		sizes.insert(sizes.end(), {frame.start, frame.length});
	}
	sizes.push_back(-1.0f);
	for (const auto& cap : {sections.cap, sections.capEnd})
	{
		sizes.insert(sizes.end(), {cap ? cap->start : -1.0f, cap ? cap->length : -1.0f});
	}
	return sections;
}

/// Make the curve and the pieces of a path.
void MakeShape(PathShape& shape, const MapPath& path, const std::optional<RoadTypeShape>& type,
               const editor::paths::SectionSet& sections, const editor::paths::HeightAt& land)
{
	const float stepSize = type ? type->stepSize : 8.0f;
	auto curve = editor::paths::SampleCurve(path.points, stepSize, k_CurveStep);
	editor::paths::DropOnLand(curve, land, 0.0f);
	shape.curve.clear();
	shape.curve.reserve(curve.size());
	glm::vec3 low(std::numeric_limits<float>::max());
	glm::vec3 high(std::numeric_limits<float>::lowest());
	for (const auto& sample : curve)
	{
		shape.curve.push_back(sample.position);
		low = glm::min(low, sample.position);
		high = glm::max(high, sample.position);
	}
	shape.sides = editor::paths::CurveSides(curve);
	shape.pieces.clear();
	if (!sections.straights.empty() && type)
	{
		for (auto& sample : curve)
		{
			sample.position.y += type->heightAdjust + k_PieceLift;
		}
		const bool cycle = editor::paths::IsCycle(path.points);
		for (const auto& place : editor::paths::PlacePieces(curve, sections, shape.pathIndex, cycle))
		{
			const bool straight = place.kind == editor::paths::PieceKind::Straight;
			const bool cap = place.kind == editor::paths::PieceKind::Cap;
			const auto& frame = straight ? sections.straights[place.variant] : cap ? *sections.cap : *sections.capEnd;
			const auto kind = straight ? RoadPiece::Straight : cap ? RoadPiece::Cap : RoadPiece::CapEnd;
			shape.pieces.push_back({.kind = static_cast<uint8_t>(kind),
			                        .variant = place.variant,
			                        .world = editor::paths::PieceMatrix(place, frame)});
			low = glm::min(low, glm::min(place.from, place.to));
			high = glm::max(high, glm::max(place.from, place.to));
		}
	}
	// The pieces are a few metres high and wide; the bounds include them.
	const float margin = type ? std::max(type->width, 2.0f) + 4.0f : 4.0f;
	shape.low = curve.empty() ? glm::vec3(0.0f) : low - glm::vec3(margin);
	shape.high = curve.empty() ? glm::vec3(0.0f) : high + glm::vec3(margin);
}

/// The position of each path in the list that the editor saves: the original paths in their order, then the new paths
/// in the order that the user added them. The game picks the sections of a path from this position.
[[nodiscard]] std::unordered_map<entt::entity, int32_t> PathIndices(const Registry& registry)
{
	std::vector<std::pair<std::tuple<int, int32_t, uint32_t>, entt::entity>> order;
	for (const auto& [entity, path] : registry.View<const MapPath>(entt::exclude<Removed>).each())
	{
		order.emplace_back(std::tuple {path.sourceIndex >= 0 ? 0 : 1, std::max(path.sourceIndex, 0), entt::to_integral(entity)},
		                   entity);
	}
	std::ranges::sort(order);
	std::unordered_map<entt::entity, int32_t> indices;
	for (size_t i = 0; i < order.size(); ++i)
	{
		indices.emplace(order[i].second, static_cast<int32_t>(i));
	}
	return indices;
}
} // namespace

void PathShapeSystem::Update(Registry& registry, const ObjectModelSystemInterface& models)
{
	const auto* landHeights = registry.Context().find<components::LandHeights>();
	const bool hasLand = landHeights != nullptr && !landHeights->heights.Empty();
	const uint64_t landRevision = hasLand ? landHeights->revision + 1 : 0;
	editor::paths::HeightAt land;
	if (hasLand)
	{
		land = [heights = &landHeights->heights](glm::vec2 ground) -> std::optional<float> {
			if (!heights->Contains(ground.x, ground.y))
			{
				return std::nullopt;
			}
			return heights->HeightAt(ground.x, ground.y);
		};
	}

	const auto indices = PathIndices(registry);
	std::vector<std::pair<entt::entity, PathShape>> made;
	std::vector<float> sizes;
	for (const auto& [entity, path] : registry.View<const MapPath>(entt::exclude<Removed>).each())
	{
		const auto type = ShapeOf(registry, path.roadType);
		const auto sections = SectionsOf(models, path.roadType, type, sizes);
		const auto found = indices.find(entity);
		const int32_t pathIndex = found != indices.end() ? found->second : 0;
		const auto* current = registry.TryGet<PathShape>(entity);
		if (current != nullptr && current->roadType == path.roadType && current->landRevision == landRevision &&
		    current->pathIndex == pathIndex && current->pieceSizes == sizes && current->source == path.points)
		{
			continue;
		}
		PathShape shape {.roadType = path.roadType,
		                 .source = path.points,
		                 .landRevision = landRevision,
		                 .pathIndex = pathIndex,
		                 .pieceSizes = sizes,
		                 .curve = {},
		                 .sides = {},
		                 .pieces = {},
		                 .low = glm::vec3(0.0f),
		                 .high = glm::vec3(0.0f)};
		MakeShape(shape, path, type, sections, land);
		made.emplace_back(entity, std::move(shape));
	}
	for (auto& [entity, shape] : made)
	{
		registry.AssignOrReplace<PathShape>(entity, std::move(shape));
	}
	_made += made.size();
}

} // namespace moa::ecs::systems
