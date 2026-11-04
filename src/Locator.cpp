/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#define LOCATOR_IMPLEMENTATIONS

#include "Locator.h"

#include "ECS/Registry.h"
#include "ECS/Systems/Implementations/CommandSystem.h"
#include "ECS/Systems/Implementations/LightingSystem.h"
#include "ECS/Systems/Implementations/ObjectModelSystem.h"
#include "ECS/Systems/Implementations/PathShapeSystem.h"
#include "Resources/GameDataExport.h"
#include "Resources/Resources.h"

namespace moa
{

void InitializeLocator()
{
	Locator::resources::emplace<::moa::resources::Resources>();
	Locator::entitiesRegistry::emplace();
	Locator::commandSystem::emplace<ecs::systems::CommandSystem>(Locator::entitiesRegistry::value());
	Locator::objectModels::emplace<ecs::systems::ObjectModelSystem>();
	Locator::lighting::emplace<ecs::systems::LightingSystem>();
	Locator::pathShapes::emplace<ecs::systems::PathShapeSystem>();
	Locator::gameDataExport::emplace<::moa::resources::GameDataExport>();
}

void ShutdownLocator()
{
	// A copy of the game data that is being written finishes first.
	Locator::gameDataExport::reset();
	// The command system uses the registry, and the registry keeps handles to resources.
	Locator::commandSystem::reset();
	// The object model system and the registry keep handles to models in the resources.
	Locator::objectModels::reset();
	Locator::lighting::reset();
	Locator::pathShapes::reset();
	Locator::entitiesRegistry::reset();
	Locator::resources::reset();
}

} // namespace moa
