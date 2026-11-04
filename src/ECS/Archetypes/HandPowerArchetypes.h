/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>

#include <span>

#include <moa/gamestate/HandPowers.h>

namespace moa::ecs
{
class Registry;
} // namespace moa::ecs

namespace moa::ecs::archetypes
{

/// Make one entity for each hand power, in the order of the list. Return the number of hand powers.
size_t CreateHandPowers(Registry& registry, std::span<const gamestate::HandPower> powers);

} // namespace moa::ecs::archetypes
