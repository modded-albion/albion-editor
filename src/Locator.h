/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <entt/locator/locator.hpp>

namespace moa
{

namespace ecs
{
class Registry;
namespace systems
{
class CommandSystemInterface;
class ObjectModelSystemInterface;
class LightingSystemInterface;
class PathShapeSystemInterface;
} // namespace systems
} // namespace ecs

namespace resources
{
class ResourcesInterface;
class GameDataExportInterface;
} // namespace resources

/// The services of the editor. Code finds a service through its type here, not through a global.
class Locator
{
public:
	using entitiesRegistry = entt::locator<ecs::Registry>;
	using resources = entt::locator<::moa::resources::ResourcesInterface>;
	using commandSystem = entt::locator<ecs::systems::CommandSystemInterface>;
	using objectModels = entt::locator<ecs::systems::ObjectModelSystemInterface>;
	using lighting = entt::locator<ecs::systems::LightingSystemInterface>;
	using pathShapes = entt::locator<ecs::systems::PathShapeSystemInterface>;
	using gameDataExport = entt::locator<::moa::resources::GameDataExportInterface>;
};

/// Make the services. Call one time when the editor starts.
void InitializeLocator();

/// Remove the services. Call before the renderer stops.
void ShutdownLocator();

} // namespace moa
