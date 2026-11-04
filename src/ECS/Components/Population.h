/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>

#include <vector>

#include <glm/vec2.hpp>

namespace moa::ecs::components
{

/// The trees of the land and the roads of the start map, as the views show them. The registry context keeps one of
/// these. The editor does not change them.
struct Population
{
	/// The ground position (world x, z) of each tree of the land.
	std::vector<glm::vec2> trees;
	/// For each tree: true if the start map removed it (`m_terrainPopulationState.m_deletes`). The game does not show
	/// a removed tree.
	std::vector<bool> removed;
	/// The keys of `m_deletes` that match no tree of the land.
	size_t unmatchedDeletes = 0;
	/// The number of records in `m_roadPieces`. They hold no data: the roads of the game are paths.
	size_t roadPieces = 0;
};

} // namespace moa::ecs::components
