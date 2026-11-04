/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "PathCommands.h"

#include <cmath>

#include <algorithm>
#include <format>
#include <limits>
#include <utility>

#include <glm/geometric.hpp>

#include "ECS/Components/Editing.h"
#include "ECS/Registry.h"
#include "Editor/PathGeometry.h"

namespace moa::ecs::commands
{

namespace
{
using components::MapPath;
using components::Removed;
using components::SelectedPath;

constexpr size_t k_MinPoints = 2;

/// Return the path of a live path entity, or an error.
[[nodiscard]] Result<const MapPath*> LivePath(const Registry& registry, entt::entity path)
{
	if (!registry.Valid(path) || registry.Has<Removed>(path))
	{
		return MakeError("the path does not exist");
	}
	const auto* value = registry.TryGet<MapPath>(path);
	if (value == nullptr)
	{
		return MakeError("the entity is not a path");
	}
	return value;
}

[[nodiscard]] std::unique_ptr<ChangePaths> MakeChange(const Registry& registry, entt::entity path, MapPath after,
                                                      std::string description, uint64_t mergeKey)
{
	auto before = CapturePath(registry, path);
	PathState next = before;
	next.path = std::move(after);
	return std::make_unique<ChangePaths>(std::move(description), std::vector {std::move(before)}, std::vector {std::move(next)},
	                                     mergeKey);
}
} // namespace

PathState CapturePath(const Registry& registry, entt::entity entity)
{
	PathState state {};
	state.entity = entity;
	state.exists = !registry.Has<Removed>(entity);
	if (const auto* path = registry.TryGet<MapPath>(entity); path != nullptr)
	{
		state.path = *path;
	}
	return state;
}

void RestorePath(Registry& registry, const PathState& state)
{
	registry.AssignOrReplace<MapPath>(state.entity, state.path);
	if (state.exists)
	{
		if (registry.Has<Removed>(state.entity))
		{
			registry.Remove<Removed>(state.entity);
		}
		return;
	}
	registry.AssignOrReplace<Removed>(state.entity);
	if (registry.Has<SelectedPath>(state.entity))
	{
		registry.Remove<SelectedPath>(state.entity);
	}
}

ChangePaths::ChangePaths(std::string description, std::vector<PathState> before, std::vector<PathState> after,
                         uint64_t mergeKey)
    : _description(std::move(description))
    , _before(std::move(before))
    , _after(std::move(after))
    , _mergeKey(mergeKey)
{
}

void ChangePaths::Do(Registry& registry)
{
	for (const auto& state : _after)
	{
		RestorePath(registry, state);
	}
}

void ChangePaths::Undo(Registry& registry)
{
	for (const auto& state : _before)
	{
		RestorePath(registry, state);
	}
}

bool ChangePaths::Merge(const Command& next)
{
	const auto* other = dynamic_cast<const ChangePaths*>(&next);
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

Result<std::unique_ptr<ChangePaths>> MakeMovePathPoint(const Registry& registry, entt::entity path, size_t index,
                                                       glm::vec2 ground, const LandHeight& land, uint64_t mergeKey)
{
	auto live = LivePath(registry, path);
	if (!live)
	{
		return live.GetError();
	}
	auto after = **live;
	if (index >= after.points.size())
	{
		return MakeError("the path has no point {}", index);
	}
	auto& point = after.points[index];
	if (land)
	{
		const auto before = land({point.x, point.z});
		const auto height = land(ground);
		if (before && height)
		{
			point.y += *height - *before;
		}
	}
	point.x = ground.x;
	point.z = ground.y;
	return MakeChange(registry, path, std::move(after), "Move a path point", mergeKey);
}

Result<std::unique_ptr<ChangePaths>> MakeInsertPathPoint(const Registry& registry, entt::entity path, glm::vec2 ground)
{
	auto live = LivePath(registry, path);
	if (!live)
	{
		return live.GetError();
	}
	auto after = **live;
	const auto segment = editor::paths::FindNearestSegment(after.points, ground);
	if (!segment)
	{
		return MakeError("the path has fewer than 2 points");
	}
	after.points.insert(after.points.begin() + static_cast<std::ptrdiff_t>(segment->index + 1), segment->position);
	return MakeChange(registry, path, std::move(after), "Add a path point", 0);
}

Result<std::unique_ptr<ChangePaths>> MakeDeletePathPoint(const Registry& registry, entt::entity path, size_t index)
{
	auto live = LivePath(registry, path);
	if (!live)
	{
		return live.GetError();
	}
	auto after = **live;
	if (index >= after.points.size())
	{
		return MakeError("the path has no point {}", index);
	}
	if (after.points.size() <= k_MinPoints)
	{
		return MakeError("a path keeps at least {} points; delete the path instead", k_MinPoints);
	}
	after.points.erase(after.points.begin() + static_cast<std::ptrdiff_t>(index));
	return MakeChange(registry, path, std::move(after), "Delete a path point", 0);
}

Result<std::unique_ptr<ChangePaths>> MakeSetRoadType(const Registry& registry, entt::entity path, int32_t roadType,
                                                     size_t typeCount)
{
	auto live = LivePath(registry, path);
	if (!live)
	{
		return live.GetError();
	}
	if (roadType < 0 || static_cast<size_t>(roadType) >= typeCount)
	{
		return MakeError("the road type {} is not one of the {} road sets", roadType, typeCount);
	}
	auto after = **live;
	if (after.roadType == roadType)
	{
		return MakeError("the path has this road type already");
	}
	after.roadType = roadType;
	return MakeChange(registry, path, std::move(after), "Change the road type", 0);
}

Result<void> CheckNewPath(std::span<const glm::vec3> points, int32_t roadType, size_t typeCount, const NewPathRules& rules)
{
	if (roadType < 0 || static_cast<size_t>(roadType) >= typeCount)
	{
		return MakeError("the road type {} is not one of the {} road sets", roadType, typeCount);
	}
	if (points.size() < rules.minPoints)
	{
		return MakeError("a path needs at least {} points", rules.minPoints);
	}
	float length = 0.0f;
	for (size_t i = 0; i < points.size(); ++i)
	{
		const auto& point = points[i];
		if (!std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z))
		{
			return MakeError("the point {} is not a number", i);
		}
		if (i == 0)
		{
			continue;
		}
		const float step = glm::length(glm::vec2(point.x - points[i - 1].x, point.z - points[i - 1].z));
		if (step < rules.minSpacing)
		{
			return MakeError("the points {} and {} are only {:.2f} m apart; keep them {:.1f} m apart at least", i - 1, i, step,
			                 rules.minSpacing);
		}
		length += step;
	}
	if (length < rules.minLength)
	{
		return MakeError("the path is {:.1f} m long; a path must be {:.1f} m long at least", length, rules.minLength);
	}
	return {};
}

AddPath::AddPath(MapPath path)
    : _path(std::move(path))
{
}

void AddPath::Do(Registry& registry)
{
	if (_entity == entt::null || !registry.Valid(_entity))
	{
		_entity = registry.Create();
	}
	RestorePath(registry, {.entity = _entity, .exists = true, .path = _path});
}

void AddPath::Undo(Registry& registry)
{
	if (_entity != entt::null && registry.Valid(_entity))
	{
		RestorePath(registry, {.entity = _entity, .exists = false, .path = _path});
	}
}

Result<std::unique_ptr<AddPath>> MakeAddPath(const Registry& registry, std::vector<glm::vec3> points, int32_t roadType,
                                             size_t typeCount, const NewPathRules& rules)
{
	if (auto checked = CheckNewPath(points, roadType, typeCount, rules); !checked)
	{
		return checked.GetError();
	}
	// The record to copy: the first original path of the same road set, else the first original path.
	int32_t sameType = std::numeric_limits<int32_t>::max();
	int32_t any = std::numeric_limits<int32_t>::max();
	for (const auto& [entity, path] : registry.View<const MapPath>().each())
	{
		if (path.sourceIndex < 0)
		{
			continue;
		}
		any = std::min(any, path.sourceIndex);
		if (path.roadType == roadType)
		{
			sameType = std::min(sameType, path.sourceIndex);
		}
	}
	if (any == std::numeric_limits<int32_t>::max())
	{
		return MakeError("the start map has no path record to copy");
	}
	MapPath path {
	    .sourceIndex = -1,
	    .templateIndex = sameType != std::numeric_limits<int32_t>::max() ? sameType : any,
	    .roadType = roadType,
	    .points = std::move(points),
	    .playerPath = false,
	    .constructionValid = true,
	    .finishedDistance = 0.0f,
	    .cachedLength = 0.0f,
	    .cachedLocStep = 0.0f,
	};
	path.finishedDistance = editor::paths::PolylineLength(path.points);
	return std::make_unique<AddPath>(std::move(path));
}

Result<std::unique_ptr<ChangePaths>> MakeDeletePath(const Registry& registry, entt::entity path)
{
	if (auto live = LivePath(registry, path); !live)
	{
		return live.GetError();
	}
	auto before = CapturePath(registry, path);
	auto after = before;
	after.exists = false;
	return std::make_unique<ChangePaths>("Delete a path", std::vector {std::move(before)}, std::vector {std::move(after)});
}

} // namespace moa::ecs::commands
