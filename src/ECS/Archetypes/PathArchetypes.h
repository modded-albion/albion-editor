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

/// Make one entity for each path of the start map. Return the number of paths.
size_t CreatePaths(Registry& registry, const gamestate::GameState& state);

} // namespace moa::ecs::archetypes
