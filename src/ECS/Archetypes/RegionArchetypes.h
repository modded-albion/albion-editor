/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>

#include <span>

#include <moa/gamestate/RegionTable.h>

namespace moa::ecs
{
class Registry;
} // namespace moa::ecs

namespace moa::ecs::archetypes
{

/// Make one entity for each row of the region table, in the order of the table. Return the number of rows.
size_t CreateRegions(Registry& registry, std::span<const gamestate::Region> regions);

} // namespace moa::ecs::archetypes
