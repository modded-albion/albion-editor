/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>

#include <span>

#include "Resources/ResourceTypes.h"

namespace moa::ecs
{
class Registry;
} // namespace moa::ecs

namespace moa::ecs::archetypes
{

/// Make one entity for each flow script, in the order of the list. The entities have no text until the user opens
/// them. Return the number of scripts.
size_t CreateFlowScripts(Registry& registry, std::span<const resources::FlowScriptEntry> scripts);

} // namespace moa::ecs::archetypes
