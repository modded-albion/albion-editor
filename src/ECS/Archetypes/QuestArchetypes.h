/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>

#include <moa/gamestate/QuestSave.h>

namespace moa::ecs
{
class Registry;
} // namespace moa::ecs

namespace moa::ecs::archetypes
{

/// Make one entity for each saved quest, in the order of the save. Return the number of quests.
size_t CreateQuests(Registry& registry, const gamestate::QuestSave& save);

} // namespace moa::ecs::archetypes
