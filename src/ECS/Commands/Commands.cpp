/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "Commands.h"

#include <charconv>

#include <algorithm>
#include <format>
#include <utility>

#include "ECS/Registry.h"

namespace moa::ecs::commands
{

namespace
{
using namespace components;

template <typename Component>
void CaptureOptional(const Registry& registry, entt::entity entity, std::optional<Component>& out)
{
	if (const auto* component = registry.TryGet<Component>(entity); component != nullptr)
	{
		out = *component;
	}
}

template <typename Component>
void RestoreOptional(Registry& registry, entt::entity entity, const std::optional<Component>& value)
{
	if (value)
	{
		registry.AssignOrReplace<Component>(entity, *value);
	}
	else if (registry.Has<Component>(entity))
	{
		registry.Remove<Component>(entity);
	}
}

[[nodiscard]] std::string Count(size_t count, std::string_view one)
{
	return count == 1 ? std::format("1 {}", one) : std::format("{} {}s", count, one);
}
} // namespace

ObjectState Capture(const Registry& registry, entt::entity entity)
{
	ObjectState state {
	    .object = registry.Get<MapObject>(entity),
	    .transform = registry.Get<Transform>(entity),
	    .building = std::nullopt,
	    .decoration = std::nullopt,
	    .namedPoint = std::nullopt,
	    .treasure = std::nullopt,
	    .farm = std::nullopt,
	    .wildBlock = std::nullopt,
	    .source = std::nullopt,
	    .appearance = std::nullopt,
	};
	CaptureOptional(registry, entity, state.wildBlock);
	CaptureOptional(registry, entity, state.building);
	CaptureOptional(registry, entity, state.decoration);
	CaptureOptional(registry, entity, state.namedPoint);
	CaptureOptional(registry, entity, state.treasure);
	CaptureOptional(registry, entity, state.farm);
	CaptureOptional(registry, entity, state.source);
	CaptureOptional(registry, entity, state.appearance);
	return state;
}

void Restore(Registry& registry, entt::entity entity, const ObjectState& state)
{
	registry.AssignOrReplace<MapObject>(entity, state.object);
	registry.AssignOrReplace<Transform>(entity, state.transform);
	RestoreOptional(registry, entity, state.building);
	RestoreOptional(registry, entity, state.decoration);
	RestoreOptional(registry, entity, state.namedPoint);
	RestoreOptional(registry, entity, state.treasure);
	RestoreOptional(registry, entity, state.farm);
	RestoreOptional(registry, entity, state.wildBlock);
	RestoreOptional(registry, entity, state.source);
	RestoreOptional(registry, entity, state.appearance);
}

// ---- ChangeObjects ----------------------------------------------------------------------------------------------

ChangeObjects::ChangeObjects(std::string description, std::vector<ObjectChange> changes, uint64_t mergeKey)
    : _description(std::move(description))
    , _changes(std::move(changes))
    , _mergeKey(mergeKey)
{
}

void ChangeObjects::Do(Registry& registry)
{
	for (const auto& change : _changes)
	{
		Restore(registry, change.entity, change.after);
	}
}

void ChangeObjects::Undo(Registry& registry)
{
	for (const auto& change : _changes)
	{
		Restore(registry, change.entity, change.before);
	}
}

bool ChangeObjects::Merge(const Command& next)
{
	const auto* other = dynamic_cast<const ChangeObjects*>(&next);
	if (other == nullptr || _mergeKey == 0 || other->_mergeKey != _mergeKey || other->_changes.size() != _changes.size())
	{
		return false;
	}
	for (size_t i = 0; i < _changes.size(); ++i)
	{
		if (_changes[i].entity != other->_changes[i].entity)
		{
			return false;
		}
	}
	// Keep the state before the first part of the action, and take the state after the last part.
	for (size_t i = 0; i < _changes.size(); ++i)
	{
		_changes[i].after = other->_changes[i].after;
	}
	return true;
}

// ---- RemoveObjects ----------------------------------------------------------------------------------------------

RemoveObjects::RemoveObjects(std::vector<entt::entity> entities)
    : _entities(std::move(entities))
{
}

std::string RemoveObjects::Description() const
{
	return "Delete " + Count(_entities.size(), "object");
}

void RemoveObjects::Do(Registry& registry)
{
	for (const auto entity : _entities)
	{
		registry.AssignOrReplace<Removed>(entity);
		if (registry.Has<Selected>(entity))
		{
			registry.Remove<Selected>(entity);
		}
	}
}

void RemoveObjects::Undo(Registry& registry)
{
	for (const auto entity : _entities)
	{
		registry.Remove<Removed>(entity);
	}
}

// ---- AddCopies --------------------------------------------------------------------------------------------------

AddCopies::AddCopies(std::vector<entt::entity> originals, glm::vec3 offset)
    : _originals(std::move(originals))
    , _offset(offset)
{
}

std::string AddCopies::Description() const
{
	return "Copy " + Count(_originals.size(), "object");
}

void AddCopies::Do(Registry& registry)
{
	if (!_copies.empty())
	{
		// A redo: the copies exist already.
		for (const auto entity : _copies)
		{
			registry.Remove<Removed>(entity);
		}
		return;
	}
	for (const auto original : _originals)
	{
		auto state = Capture(registry, original);
		state.transform.position += _offset;
		// A copy keeps the fields of the original record that the editor does not change.
		const auto sourceIndex = state.source ? (state.source->index >= 0 ? state.source->index : state.source->copyOf) : -1;
		state.source = Source {.index = -1, .copyOf = sourceIndex};
		GiveNewKeys(registry, state);
		const auto copy = registry.Create();
		Restore(registry, copy, state);
		_copies.push_back(copy);
	}
}

void AddCopies::Undo(Registry& registry)
{
	for (const auto entity : _copies)
	{
		registry.AssignOrReplace<Removed>(entity);
		if (registry.Has<Selected>(entity))
		{
			registry.Remove<Selected>(entity);
		}
	}
}

// ---- AddObjects -------------------------------------------------------------------------------------------------

AddObjects::AddObjects(std::string description, std::vector<ObjectState> states)
    : _description(std::move(description))
    , _states(std::move(states))
{
}

void AddObjects::Do(Registry& registry)
{
	if (!_added.empty())
	{
		// A redo: the objects exist already.
		for (const auto entity : _added)
		{
			registry.Remove<Removed>(entity);
		}
		return;
	}
	for (auto& state : _states)
	{
		GiveNewKeys(registry, state);
		const auto entity = registry.Create();
		Restore(registry, entity, state);
		_added.push_back(entity);
	}
}

void AddObjects::Undo(Registry& registry)
{
	for (const auto entity : _added)
	{
		registry.AssignOrReplace<Removed>(entity);
		if (registry.Has<Selected>(entity))
		{
			registry.Remove<Selected>(entity);
		}
	}
}

// ---- Keys of new objects ----------------------------------------------------------------------------------------

std::string NextFreeName(const Registry& registry, MapObjectKind kind, std::string_view prefix)
{
	int64_t highest = 0;
	for (const auto& [entity, object] : registry.View<const MapObject>().each())
	{
		if (object.kind != kind || !object.name.starts_with(prefix))
		{
			continue;
		}
		const auto rest = std::string_view(object.name).substr(prefix.size());
		int64_t number = 0;
		const auto [end, error] = std::from_chars(rest.data(), rest.data() + rest.size(), number);
		if (error == std::errc {} && end == rest.data() + rest.size())
		{
			highest = std::max(highest, number);
		}
	}
	return std::format("{}{}", prefix, highest + 1);
}

void GiveNewKeys(Registry& registry, ObjectState& state)
{
	auto& ids = registry.Context().emplace<IdAllocator>();
	if (state.building)
	{
		state.building->id = ids.nextBuildingId++;
	}
	if (state.wildBlock)
	{
		state.wildBlock->id = ids.nextWildBlockId++;
	}
	if (state.object.kind == MapObjectKind::Grotesque)
	{
		// The game names the grotesques of the start map "Grotesque_" and a number.
		state.object.name = NextFreeName(registry, MapObjectKind::Grotesque, "Grotesque_");
	}
	else if (state.object.kind == MapObjectKind::NamedPoint)
	{
		const auto prefix = state.object.name.empty() ? std::string("NamedPoint_") : state.object.name + "_";
		state.object.name = NextFreeName(registry, MapObjectKind::NamedPoint, prefix);
	}
}

// ---- Factories --------------------------------------------------------------------------------------------------

bool CanCopy(MapObjectKind kind)
{
	return kind < MapObjectKind::Count;
}

std::unique_ptr<ChangeObjects> MakeMove(const Registry& registry, std::span<const entt::entity> entities, glm::vec3 offset,
                                        uint64_t mergeKey)
{
	std::vector<ObjectChange> changes;
	changes.reserve(entities.size());
	for (const auto entity : entities)
	{
		auto before = Capture(registry, entity);
		auto after = before;
		after.transform.position += offset;
		changes.push_back({.entity = entity, .before = std::move(before), .after = std::move(after)});
	}
	return std::make_unique<ChangeObjects>("Move " + Count(entities.size(), "object"), std::move(changes), mergeKey);
}

std::unique_ptr<ChangeObjects> MakeChange(const Registry& registry, entt::entity entity, ObjectState after,
                                          std::string description, uint64_t mergeKey)
{
	std::vector<ObjectChange> changes;
	changes.push_back({.entity = entity, .before = Capture(registry, entity), .after = std::move(after)});
	return std::make_unique<ChangeObjects>(std::move(description), std::move(changes), mergeKey);
}

std::unique_ptr<AddObjects> MakeAddDecoration(const NewDecoration& decoration)
{
	auto command = MakeAddObject({.kind = MapObjectKind::Decoration,
	                              .name = decoration.name,
	                              .prefab = decoration.prefab,
	                              .design = {},
	                              .displayName = decoration.displayName,
	                              .content = {},
	                              .radius = 0.0f,
	                              .position = decoration.position,
	                              .yaw = decoration.yaw,
	                              .templateIndex = decoration.templateIndex});
	if (!command)
	{
		return std::make_unique<AddObjects>("Place " + decoration.name, std::vector<ObjectState> {});
	}
	return std::move(*command);
}

Result<std::unique_ptr<AddObjects>> MakeAddObject(const NewObject& object)
{
	if (object.templateIndex < 0)
	{
		return MakeError("the start map has no {} record to copy", ToString(object.kind));
	}
	ObjectState state {
	    .object = {.kind = object.kind, .name = object.name},
	    .transform = {.position = object.position, .rotation = {0.0f, object.yaw, 0.0f}, .scale = glm::vec3(1.0f)},
	    .building = std::nullopt,
	    .decoration = std::nullopt,
	    .namedPoint = std::nullopt,
	    .treasure = std::nullopt,
	    .farm = std::nullopt,
	    .wildBlock = std::nullopt,
	    .source = Source {.index = -1, .copyOf = object.templateIndex},
	    .appearance = std::nullopt,
	};
	switch (object.kind)
	{
	case MapObjectKind::Building:
		// The game keeps only the ground position of a building.
		state.transform.position.y = 0.0f;
		state.building = Building {.id = 0, .title = {}, .setPiecePrefab = object.prefab, .design = object.design};
		state.appearance = Appearance {
		    .prefab = object.prefab, .design = object.prefab.empty() ? object.design : std::string {}, .showPlants = false};
		break;
	case MapObjectKind::Decoration:
		state.decoration = Decoration {.displayName = object.displayName};
		state.appearance =
		    Appearance {.prefab = object.prefab.empty() ? object.name : object.prefab, .design = {}, .showPlants = true};
		break;
	case MapObjectKind::NamedPoint:
		state.transform.position.y = 0.0f;
		// The game loads a point of a sub-scene only onto a point of that scene. A new point is in the main map.
		state.namedPoint = NamedPoint {.subScene = {}};
		break;
	case MapObjectKind::Grotesque:
		state.appearance = Appearance {.prefab = object.prefab, .design = {}, .showPlants = true};
		break;
	case MapObjectKind::WildBlock:
		state.object.name = object.design;
		state.wildBlock = WildBlock {.id = 0};
		state.appearance = Appearance {.prefab = {}, .design = object.design, .showPlants = false};
		break;
	case MapObjectKind::TreasurePit:
	case MapObjectKind::TreasureChest:
		state.treasure = Treasure {.content = object.content, .prefab = object.prefab};
		// A chest with no prefab shows the treasure chest that the game loads by this path.
		state.appearance = Appearance {.prefab = object.prefab.empty() && object.kind == MapObjectKind::TreasureChest
		                                             ? std::string("_art/chests/ma_treasurechest")
		                                             : object.prefab,
		                               .design = {},
		                               .showPlants = true};
		break;
	case MapObjectKind::Farm:
		state.farm = Farm {.radius = object.radius};
		break;
	case MapObjectKind::Count:
		return MakeError("the kind of the object is not known");
	}
	const auto& label = object.displayName.empty() ? object.name : object.displayName;
	std::vector<ObjectState> states;
	states.push_back(std::move(state));
	return std::make_unique<AddObjects>(std::format("Place {}", label.empty() ? std::string(ToString(object.kind)) : label),
	                                    std::move(states));
}

Result<std::unique_ptr<AddCopies>> MakeCopies(const Registry& registry, std::span<const entt::entity> entities,
                                              glm::vec3 offset)
{
	for (const auto entity : entities)
	{
		const auto kind = registry.Get<MapObject>(entity).kind;
		if (!CanCopy(kind))
		{
			return MakeError("the editor cannot copy a {}: other data of the game refers to it by name or id", ToString(kind));
		}
	}
	return std::make_unique<AddCopies>(std::vector<entt::entity>(entities.begin(), entities.end()), offset);
}

} // namespace moa::ecs::commands
