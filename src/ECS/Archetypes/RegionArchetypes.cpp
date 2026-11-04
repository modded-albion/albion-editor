/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "RegionArchetypes.h"

#include <cstdint>

#include "ECS/Components/Regions.h"
#include "ECS/Registry.h"

namespace moa::ecs::archetypes
{

size_t CreateRegions(Registry& registry, std::span<const gamestate::Region> regions)
{
	for (size_t i = 0; i < regions.size(); ++i)
	{
		registry.Assign<components::RegionRow>(
		    registry.Create(),
		    components::RegionRow {.sourceIndex = static_cast<int32_t>(i), .copyOf = -1, .value = regions[i]});
	}
	return regions.size();
}

} // namespace moa::ecs::archetypes
