/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "Placing.h"

#include <algorithm>
#include <format>

#include "ECS/Components/ObjectModel.h"
#include "ECS/Registry.h"

namespace moa::editor
{

using namespace ecs::components;

MapObjectKind ToMapObjectKind(gamestate::ObjectKind kind)
{
	switch (kind)
	{
	case gamestate::ObjectKind::Building:
		return MapObjectKind::Building;
	case gamestate::ObjectKind::Decoration:
		return MapObjectKind::Decoration;
	case gamestate::ObjectKind::NamedPoint:
		return MapObjectKind::NamedPoint;
	case gamestate::ObjectKind::Grotesque:
		return MapObjectKind::Grotesque;
	case gamestate::ObjectKind::WildBlock:
		return MapObjectKind::WildBlock;
	case gamestate::ObjectKind::TreasurePit:
		return MapObjectKind::TreasurePit;
	case gamestate::ObjectKind::TreasureChest:
		return MapObjectKind::TreasureChest;
	case gamestate::ObjectKind::Farm:
		return MapObjectKind::Farm;
	}
	return MapObjectKind::Decoration;
}

std::string PlacementKey(const gamestate::CatalogueEntry& entry)
{
	// Two buildings of the start map can have the same name with different designs: their template differs.
	// The key has no spaces, so that an input script can name it.
	std::string kind(gamestate::ToString(entry.kind));
	std::erase(kind, ' ');
	std::string name = entry.name;
	std::ranges::replace(name, ' ', '_');
	return std::format("{}:{}:{}", kind, name, entry.templateIndex);
}

void Pick(Placement& placement, const gamestate::CatalogueEntry& entry)
{
	const auto yaw = placement.yaw;
	placement = Placement {
	    .name = PlacementKey(entry),
	    .label = entry.displayName,
	    .kind = ToMapObjectKind(entry.kind),
	    .recordName = entry.name,
	    .prefab = entry.prefab,
	    .design = entry.design,
	    .displayName = entry.kind == gamestate::ObjectKind::Decoration ? entry.displayName : std::string {},
	    .content = entry.content,
	    .radius = entry.radius,
	    .templateIndex = entry.templateIndex,
	    .yaw = yaw,
	};
}

ecs::commands::NewObject MakeNewObject(const Placement& placement, glm::vec3 position)
{
	return {
	    .kind = placement.kind,
	    .name = placement.recordName,
	    .prefab = placement.prefab,
	    .design = placement.design,
	    .displayName = placement.displayName,
	    .content = placement.content,
	    .radius = placement.radius,
	    .position = position,
	    .yaw = placement.yaw,
	    .templateIndex = placement.templateIndex,
	};
}

void UpdatePlacementGhost(ecs::Registry& registry, const Placement* placement, std::optional<glm::vec3> position)
{
	const bool show = placement != nullptr && !placement->name.empty() && position.has_value();
	entt::entity ghost = entt::null;
	for (const auto entity : registry.View<PlacementGhost>())
	{
		ghost = entity;
		break;
	}
	if (ghost == entt::null)
	{
		if (!show)
		{
			return;
		}
		ghost = registry.Create();
		registry.Assign<PlacementGhost>(ghost);
	}
	auto& state = registry.Get<PlacementGhost>(ghost);
	state.visible = show;
	if (!show)
	{
		return;
	}
	state.position = *position;
	state.yaw = placement->yaw;
	// The same look as the object that the click makes.
	const bool building = placement->kind == MapObjectKind::Building;
	Appearance wanted {
	    .prefab = placement->kind == MapObjectKind::Decoration && placement->prefab.empty() ? placement->recordName
	                                                                                        : placement->prefab,
	    .design = building && !placement->prefab.empty() ? std::string {} : placement->design,
	    .showPlants = false,
	};
	const auto* current = registry.TryGet<Appearance>(ghost);
	if (current == nullptr || current->prefab != wanted.prefab || current->design != wanted.design)
	{
		registry.AssignOrReplace<Appearance>(ghost, std::move(wanted));
		if (registry.Has<ObjectModel>(ghost))
		{
			registry.Remove<ObjectModel>(ghost);
		}
	}
}

} // namespace moa::editor
