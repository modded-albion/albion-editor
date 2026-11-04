/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#define LOCATOR_IMPLEMENTATIONS

#include "LightingSystem.h"

#include "ECS/Components/Lighting.h"
#include "ECS/Registry.h"
#include "ECS/Systems/LightingRules.h"
#include "Resources/ResourcesInterface.h"

namespace moa::ecs::systems
{

void LightingSystem::Update(Registry& registry, resources::ResourcesInterface& resources, float cameraHeight)
{
	auto& context = registry.Context();
	if (!context.contains<components::LightingSettings>())
	{
		context.emplace<components::LightingSettings>();
	}
	const auto& settings = context.get<components::LightingSettings>();
	auto& cache = resources.GetLighting();
	const resources::GameLighting* game = nullptr;
	if (cache.contains(resources::ids::k_Lighting.value()))
	{
		const auto handle = cache[resources::ids::k_Lighting.value()];
		game = handle ? &*handle : nullptr;
	}
	auto lighting = EvaluateSceneLighting(game, settings, cameraHeight);
	if (context.contains<components::SceneLighting>())
	{
		context.get<components::SceneLighting>() = std::move(lighting);
	}
	else
	{
		context.emplace<components::SceneLighting>(std::move(lighting));
	}
}

} // namespace moa::ecs::systems
