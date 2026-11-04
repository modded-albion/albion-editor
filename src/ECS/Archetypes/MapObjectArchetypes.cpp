/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "MapObjectArchetypes.h"

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>

#include "ECS/Components/Editing.h"
#include "ECS/Components/MapObject.h"
#include "ECS/Components/MapObjects.h"
#include "ECS/Components/ObjectModel.h"
#include "ECS/Components/Transform.h"
#include "ECS/Registry.h"

namespace moa::ecs::archetypes
{

namespace
{
using namespace components;

/// A chest of the start map names no prefab. The game then shows the treasure chest that it loads by this path.
constexpr std::string_view k_DefaultChestPrefab = "_art/chests/ma_treasurechest";
/// A building with at least this plant level shows the plants that grow over it.
constexpr float k_PlantsShownLevel = 0.5f;

[[nodiscard]] glm::vec3 ToVec3(const gamestate::Vec3& value)
{
	return {value.x, value.y, value.z};
}

entt::entity CreateBase(Registry& registry, MapObjectKind kind, std::string name, const Transform& transform)
{
	const auto entity = registry.Create();
	registry.Assign<MapObject>(entity, MapObject {.kind = kind, .name = std::move(name)});
	registry.Assign<Transform>(entity, transform);
	return entity;
}

/// Make a Transform for an object that the game keeps with a position and one angle about the up axis.
[[nodiscard]] Transform TurnedAt(const gamestate::Vec3& position, float yaw)
{
	return {.position = ToVec3(position), .rotation = {0.0f, yaw, 0.0f}, .scale = glm::vec3 {1.0f}};
}
} // namespace

entt::entity CreateBuilding(Registry& registry, const gamestate::Building& building)
{
	// The game keeps only the ground position of a building. The height comes from the land later.
	const auto entity = CreateBase(registry, MapObjectKind::Building, building.name,
	                               TurnedAt({building.x, 0.0f, building.z}, building.direction));
	registry.Assign<Building>(entity, Building {.id = building.id,
	                                            .title = building.title,
	                                            .setPiecePrefab = building.setPiecePrefab,
	                                            .design = building.design});
	// A set piece is one prefab. Other buildings are a design of blocks.
	const bool plants = building.plantLevel >= k_PlantsShownLevel;
	registry.Assign<Appearance>(entity,
	                            building.setPiecePrefab.empty()
	                                ? Appearance {.prefab = {}, .design = building.design, .showPlants = plants}
	                                : Appearance {.prefab = building.setPiecePrefab, .design = {}, .showPlants = plants});
	return entity;
}

entt::entity CreateDecoration(Registry& registry, const gamestate::Decoration& decoration)
{
	const auto entity = CreateBase(registry, MapObjectKind::Decoration, decoration.name,
	                               Transform {.position = ToVec3(decoration.position),
	                                          .rotation = ToVec3(decoration.rotation),
	                                          .scale = ToVec3(decoration.scale)});
	registry.Assign<Decoration>(entity, Decoration {.displayName = decoration.displayName});
	registry.Assign<Appearance>(entity, Appearance {.prefab = decoration.name, .design = {}, .showPlants = true});
	return entity;
}

entt::entity CreateNamedPoint(Registry& registry, const gamestate::NamedPoint& point)
{
	const auto entity = CreateBase(registry, MapObjectKind::NamedPoint, point.name,
	                               TurnedAt({point.position.x, 0.0f, point.position.y}, point.yRotation));
	registry.Assign<NamedPoint>(entity, NamedPoint {.subScene = point.subScene});
	return entity;
}

size_t CreateMapObjects(Registry& registry, const gamestate::GameState& state)
{
	const auto before = registry.Size();
	// Each object remembers its record in the JSON, so that a save keeps the fields that the editor does not know.
	const auto remember = [&registry](entt::entity entity, size_t index) {
		registry.Assign<Source>(entity, Source {.index = static_cast<int32_t>(index), .copyOf = -1});
	};
	int32_t highestBuildingId = 0;
	for (size_t i = 0; i < state.buildings.size(); ++i)
	{
		remember(CreateBuilding(registry, state.buildings[i]), i);
		highestBuildingId = std::max(highestBuildingId, state.buildings[i].id);
	}
	for (size_t i = 0; i < state.decorations.size(); ++i)
	{
		remember(CreateDecoration(registry, state.decorations[i]), i);
	}
	for (size_t i = 0; i < state.namedPoints.size(); ++i)
	{
		remember(CreateNamedPoint(registry, state.namedPoints[i]), i);
	}
	for (size_t i = 0; i < state.treasurePits.size(); ++i)
	{
		const auto& pit = state.treasurePits[i];
		const auto entity = CreateBase(registry, MapObjectKind::TreasurePit, pit.prefab, TurnedAt(pit.position, pit.rotation));
		registry.Assign<Treasure>(entity, Treasure {.content = pit.content, .prefab = pit.prefab});
		// The prefab of a pit is a path that the game loads by name, for example "PowerEffects/TreasurePit".
		registry.Assign<Appearance>(entity, Appearance {.prefab = pit.prefab, .design = {}, .showPlants = true});
		remember(entity, i);
	}
	for (size_t i = 0; i < state.treasureChests.size(); ++i)
	{
		const auto& chest = state.treasureChests[i];
		const auto entity =
		    CreateBase(registry, MapObjectKind::TreasureChest, chest.prefab, TurnedAt(chest.position, chest.rotation));
		registry.Assign<Treasure>(entity, Treasure {.content = chest.content, .prefab = chest.prefab});
		registry.Assign<Appearance>(
		    entity, Appearance {.prefab = chest.prefab.empty() ? std::string(k_DefaultChestPrefab) : chest.prefab,
		                        .design = {},
		                        .showPlants = true});
		remember(entity, i);
	}
	for (size_t i = 0; i < state.grotesques.size(); ++i)
	{
		const auto& grotesque = state.grotesques[i];
		const auto entity =
		    CreateBase(registry, MapObjectKind::Grotesque, grotesque.saveId, TurnedAt(grotesque.position, grotesque.rotation));
		registry.Assign<Appearance>(entity, Appearance {.prefab = grotesque.prefab, .design = {}, .showPlants = true});
		remember(entity, i);
	}
	int32_t nextWildBlockId = state.nextWildBlockId;
	for (size_t i = 0; i < state.wildBlocks.size(); ++i)
	{
		const auto& block = state.wildBlocks[i];
		const auto entity = CreateBase(
		    registry, MapObjectKind::WildBlock, block.design,
		    Transform {.position = ToVec3(block.position), .rotation = ToVec3(block.rotation), .scale = glm::vec3 {1.0f}});
		registry.Assign<WildBlock>(entity, WildBlock {.id = block.id});
		nextWildBlockId = std::max(nextWildBlockId, block.id + 1);
		registry.Assign<Appearance>(
		    entity, Appearance {.prefab = {}, .design = block.design, .showPlants = block.plantLevel >= k_PlantsShownLevel});
		remember(entity, i);
	}
	for (size_t i = 0; i < state.farms.size(); ++i)
	{
		const auto& farm = state.farms[i];
		const auto entity = CreateBase(registry, MapObjectKind::Farm, "Farm", TurnedAt(farm.position, 0.0f));
		registry.Assign<Farm>(entity, Farm {.radius = farm.radius});
		remember(entity, i);
	}
	registry.Context().insert_or_assign(
	    IdAllocator {.nextBuildingId = highestBuildingId + 1, .nextWildBlockId = std::max(nextWildBlockId, 1)});
	return registry.Size() - before;
}

} // namespace moa::ecs::archetypes
