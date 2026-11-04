/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "LandCommands.h"

#include <cmath>

#include <utility>

#include "ECS/Components/Editing.h"
#include "ECS/Components/Land.h"
#include "ECS/Registry.h"

namespace moa::ecs::commands
{

void WriteLand(Registry& registry, const terrain::HeightRegion& region)
{
	auto* land = registry.Context().find<components::LandHeights>();
	if (land == nullptr || region.rect.Empty())
	{
		return;
	}
	land->heights.Write(region);
	land->MarkChanged(terrain::Intersect(region.rect, land->heights.Bounds()));
}

ChangeLand::ChangeLand(std::string description, terrain::HeightChange change, std::vector<ObjectChange> objects)
    : _description(std::move(description))
    , _change(std::move(change))
    , _objects(std::move(objects))
{
}

void ChangeLand::Do(Registry& registry)
{
	WriteLand(registry, _change.after);
	for (const auto& object : _objects)
	{
		if (registry.Valid(object.entity))
		{
			Restore(registry, object.entity, object.after);
		}
	}
}

void ChangeLand::Undo(Registry& registry)
{
	WriteLand(registry, _change.before);
	for (const auto& object : _objects)
	{
		if (registry.Valid(object.entity))
		{
			Restore(registry, object.entity, object.before);
		}
	}
}

std::vector<ObjectChange> KeepObjectsOnLand(const Registry& registry, const terrain::Heightfield& land,
                                            const terrain::HeightRegion& before, float tolerance)
{
	std::vector<ObjectChange> changes;
	if (land.Empty() || before.rect.Empty())
	{
		return changes;
	}
	// An object can stand between the samples, so the rectangle includes the samples next to the changed samples.
	const auto first = land.GridToWorld(static_cast<float>(before.rect.column - 1), static_cast<float>(before.rect.row - 1));
	const auto last = land.GridToWorld(static_cast<float>(before.rect.EndColumn()), static_cast<float>(before.rect.EndRow()));
	const auto view =
	    registry.View<const components::MapObject, const components::Transform>(entt::exclude<components::Removed>);
	for (const auto entity : view)
	{
		const auto& position = view.get<const components::Transform>(entity).position;
		if (position.x <= first[0] || position.z <= first[1] || position.x >= last[0] || position.z >= last[1])
		{
			continue;
		}
		const float old = terrain::HeightAtWith(land, before, position.x, position.z);
		const float now = land.HeightAt(position.x, position.z);
		if (old == now || std::abs(position.y - old) > tolerance)
		{
			continue;
		}
		ObjectChange change {.entity = entity, .before = Capture(registry, entity), .after = {}};
		change.after = change.before;
		change.after.transform.position.y += now - old;
		changes.push_back(std::move(change));
	}
	return changes;
}

} // namespace moa::ecs::commands
