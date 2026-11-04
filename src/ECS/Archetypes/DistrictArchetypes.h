/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>

#include <moa/gamestate/GameState.h>

namespace moa::ecs
{
class Registry;
} // namespace moa::ecs

namespace moa::ecs::archetypes
{

/// Make one entity for each vertex, edge and district of the districts. Return the number of districts.
size_t CreateDistricts(Registry& registry, const gamestate::DistrictMap& map);

} // namespace moa::ecs::archetypes
