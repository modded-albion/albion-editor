/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>

#include <entt/entity/entity.hpp>
#include <moa/gamestate/GameState.h>

namespace moa::ecs
{
class Registry;
} // namespace moa::ecs

namespace moa::ecs::archetypes
{

entt::entity CreateBuilding(Registry& registry, const gamestate::Building& building);
entt::entity CreateDecoration(Registry& registry, const gamestate::Decoration& decoration);
entt::entity CreateNamedPoint(Registry& registry, const gamestate::NamedPoint& point);

/// Make one entity for each map object of the GameState. Return the number of entities that it made.
size_t CreateMapObjects(Registry& registry, const gamestate::GameState& state);

} // namespace moa::ecs::archetypes
