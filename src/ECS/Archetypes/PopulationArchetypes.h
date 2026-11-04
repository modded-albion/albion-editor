/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <array>
#include <span>

#include <moa/gamestate/GameState.h>
#include <moa/terrain/TerrainData.h>

#include "ECS/Components/Population.h"

namespace moa::ecs
{
class Registry;
} // namespace moa::ecs

namespace moa::ecs::archetypes
{

/// Make the population of the start map: the world position of each tree of the land, and the trees that the start
/// map removed. `origin` and `size` put the normalised positions of the trees on the world (x, z).
[[nodiscard]] components::Population MakePopulation(std::span<const terrain::TreeInstance> trees, std::array<float, 2> origin,
                                                    std::array<float, 2> size, const gamestate::GameState& state);

/// Put the population in the registry context.
void CreatePopulation(Registry& registry, components::Population population);

} // namespace moa::ecs::archetypes
