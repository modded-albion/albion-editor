/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <entt/resource/resource.hpp>
#include <moa/gamestate/GameState.h>

namespace moa::ecs::components
{

/// The districts of the map. The registry context keeps one of these. The data stays in the resource cache.
struct Districts
{
	entt::resource<gamestate::DistrictMap> map;
};

} // namespace moa::ecs::components
