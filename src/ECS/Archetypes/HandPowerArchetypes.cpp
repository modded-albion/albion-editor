/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "HandPowerArchetypes.h"

#include "ECS/Components/HandPowers.h"
#include "ECS/Registry.h"

namespace moa::ecs::archetypes
{

size_t CreateHandPowers(Registry& registry, std::span<const gamestate::HandPower> powers)
{
	for (size_t i = 0; i < powers.size(); ++i)
	{
		registry.Assign<components::HandPower>(registry.Create(), components::HandPower {.sourceIndex = i, .value = powers[i]});
	}
	return powers.size();
}

} // namespace moa::ecs::archetypes
