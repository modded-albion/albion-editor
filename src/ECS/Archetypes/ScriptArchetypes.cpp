/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "ScriptArchetypes.h"

#include "ECS/Components/Scripts.h"
#include "ECS/Registry.h"

namespace moa::ecs::archetypes
{

size_t CreateFlowScripts(Registry& registry, std::span<const resources::FlowScriptEntry> scripts)
{
	for (const auto& script : scripts)
	{
		registry.Assign<components::FlowScript>(
		    registry.Create(), components::FlowScript {.path = script.path, .name = script.name, .pathId = script.pathId});
	}
	return scripts.size();
}

} // namespace moa::ecs::archetypes
