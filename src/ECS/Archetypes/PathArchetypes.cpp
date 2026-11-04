/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "PathArchetypes.h"

#include <cstdint>

#include <utility>

#include "ECS/Components/MapPaths.h"
#include "ECS/Registry.h"

namespace moa::ecs::archetypes
{

size_t CreatePaths(Registry& registry, const gamestate::GameState& state)
{
	for (size_t i = 0; i < state.paths.size(); ++i)
	{
		const auto& source = state.paths[i];
		components::MapPath path {
		    .sourceIndex = static_cast<int32_t>(i),
		    .roadType = source.roadType,
		    .points = {},
		    .playerPath = source.playerPath,
		    .constructionValid = source.constructionValid,
		    .finishedDistance = source.finishedDistance,
		    .cachedLength = source.cachedLength,
		    .cachedLocStep = source.cachedLocStep,
		};
		path.points.reserve(source.points.size());
		for (const auto& point : source.points)
		{
			path.points.emplace_back(point.x, point.y, point.z);
		}
		registry.Assign<components::MapPath>(registry.Create(), std::move(path));
	}
	return state.paths.size();
}

} // namespace moa::ecs::archetypes
