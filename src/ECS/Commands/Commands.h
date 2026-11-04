/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstdint>

#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <entt/entity/entity.hpp>
#include <glm/vec3.hpp>
#include <moa/common/Result.h>

#include "ECS/Components/Editing.h"
#include "ECS/Components/MapObject.h"
#include "ECS/Components/MapObjects.h"
#include "ECS/Components/ObjectModel.h"
#include "ECS/Components/Transform.h"

namespace moa::ecs
{
class Registry;
} // namespace moa::ecs

namespace moa::ecs::commands
{

/// All the components of a map object that an edit can change. A command keeps one before and one after the edit.
struct ObjectState
{
	components::MapObject object;
	components::Transform transform;
	std::optional<components::Building> building;
	std::optional<components::Decoration> decoration;
	std::optional<components::NamedPoint> namedPoint;
	std::optional<components::Treasure> treasure;
	std::optional<components::Farm> farm;
	std::optional<components::WildBlock> wildBlock;
	std::optional<components::Source> source;
	std::optional<components::Appearance> appearance;
};

/// Read the state of a map object.
[[nodiscard]] ObjectState Capture(const Registry& registry, entt::entity entity);

/// Set the components of a map object to a state. A component that the state does not have goes away.
void Restore(Registry& registry, entt::entity entity, const ObjectState& state);

/// One change to the map that the undo stack can reverse.
class Command
{
public:
	virtual ~Command() = default;

	[[nodiscard]] virtual std::string Description() const = 0;
	virtual void Do(Registry& registry) = 0;
	virtual void Undo(Registry& registry) = 0;

	/// Join the next command into this one, if both are parts of one action (for example the frames of one drag).
	/// Return true if this command now holds the change of the next one.
	[[nodiscard]] virtual bool Merge(const Command& next)
	{
		static_cast<void>(next);
		return false;
	}
};

struct ObjectChange
{
	entt::entity entity = entt::null;
	ObjectState before;
	ObjectState after;
};

/// Change the components of map objects: a move, a turn, or an edit in the inspector.
class ChangeObjects final: public Command
{
public:
	/// Commands with the same merge key (not zero) for the same objects join into one entry of the history.
	ChangeObjects(std::string description, std::vector<ObjectChange> changes, uint64_t mergeKey = 0);

	[[nodiscard]] std::string Description() const override { return _description; }
	void Do(Registry& registry) override;
	void Undo(Registry& registry) override;
	[[nodiscard]] bool Merge(const Command& next) override;

	[[nodiscard]] std::span<const ObjectChange> Changes() const { return _changes; }

private:
	std::string _description;
	std::vector<ObjectChange> _changes;
	uint64_t _mergeKey;
};

/// Delete map objects. The entities stay with the Removed component, so that an undo brings them back.
class RemoveObjects final: public Command
{
public:
	explicit RemoveObjects(std::vector<entt::entity> entities);

	[[nodiscard]] std::string Description() const override;
	void Do(Registry& registry) override;
	void Undo(Registry& registry) override;

private:
	std::vector<entt::entity> _entities;
};

/// Add a copy of each map object, next to the original. The first Do makes the entities; an undo removes them and a
/// redo brings the same entities back.
class AddCopies final: public Command
{
public:
	AddCopies(std::vector<entt::entity> originals, glm::vec3 offset);

	[[nodiscard]] std::string Description() const override;
	void Do(Registry& registry) override;
	void Undo(Registry& registry) override;

	[[nodiscard]] std::span<const entt::entity> Copies() const { return _copies; }

private:
	std::vector<entt::entity> _originals;
	glm::vec3 _offset;
	std::vector<entt::entity> _copies;
};

/// Add new map objects. The first Do makes the entities and gives them new ids and names; an undo removes them and a
/// redo brings the same entities back.
class AddObjects final: public Command
{
public:
	AddObjects(std::string description, std::vector<ObjectState> states);

	[[nodiscard]] std::string Description() const override { return _description; }
	void Do(Registry& registry) override;
	void Undo(Registry& registry) override;

	[[nodiscard]] std::span<const entt::entity> Added() const { return _added; }

private:
	std::string _description;
	std::vector<ObjectState> _states;
	std::vector<entt::entity> _added;
};

/// A new decoration to place on the map.
struct NewDecoration
{
	std::string name;        ///< The name of the decoration record, `m_name`.
	std::string prefab;      ///< The prefab that shows the decoration.
	std::string displayName; ///< The name that the game shows.
	glm::vec3 position {0.0f};
	float yaw = 0.0f; ///< The turn about the y axis, in degrees.
	/// The index of the decoration record of the start map that the saved record copies for the fields that the
	/// editor does not change.
	int32_t templateIndex = -1;
};

/// Make a command that places a new decoration.
[[nodiscard]] std::unique_ptr<AddObjects> MakeAddDecoration(const NewDecoration& decoration);

/// A new map object of any kind to place on the map.
struct NewObject
{
	components::MapObjectKind kind = components::MapObjectKind::Decoration;
	/// The name of the record (`m_name` of a building or a decoration, a block id of a wild block). The command makes a
	/// new name for a named point with no name and for each grotesque.
	std::string name;
	std::string prefab;      ///< The prefab that shows the object, or the set piece of a building.
	std::string design;      ///< The design text of a building or a wild block.
	std::string displayName; ///< The name that the game shows for a decoration.
	std::string content;     ///< The content of a treasure pit or a treasure chest.
	float radius = 0.0f;     ///< The radius of a farm.
	glm::vec3 position {0.0f};
	float yaw = 0.0f; ///< The turn about the y axis, in degrees.
	/// The index of the record of the start map that the saved record copies for the fields that the editor does not
	/// change.
	int32_t templateIndex = -1;
};

/// Make a command that places a new map object, or an error if the object has no record to copy.
[[nodiscard]] Result<std::unique_ptr<AddObjects>> MakeAddObject(const NewObject& object);

/// Give a new map object the keys that the game needs to be different: a building id, a wild block id, the save id of
/// a grotesque and the name of a named point. The keys come from the `IdAllocator` of the registry context and from
/// the names of the other objects, also deleted ones, so that an undo and a redo do not give a key two times.
void GiveNewKeys(Registry& registry, ObjectState& state);

/// Return the prefix and the next free number: the name of the object of this kind that has the prefix and the
/// highest number after it, plus one. For example "Grotesque_" gives "Grotesque_37" if "Grotesque_36" exists.
[[nodiscard]] std::string NextFreeName(const Registry& registry, components::MapObjectKind kind, std::string_view prefix);

/// Return true if the editor can add a copy of a map object of this kind. A copy of a named point, a grotesque or a
/// wild block gets a new name, save id or id.
[[nodiscard]] bool CanCopy(components::MapObjectKind kind);

/// Make a command that moves map objects on the ground by an offset.
[[nodiscard]] std::unique_ptr<ChangeObjects> MakeMove(const Registry& registry, std::span<const entt::entity> entities,
                                                      glm::vec3 offset, uint64_t mergeKey);

/// Make a command that sets one map object to a new state.
[[nodiscard]] std::unique_ptr<ChangeObjects> MakeChange(const Registry& registry, entt::entity entity, ObjectState after,
                                                        std::string description, uint64_t mergeKey);

/// Make a command that adds a copy of each map object, or an error if a kind cannot have copies.
[[nodiscard]] Result<std::unique_ptr<AddCopies>> MakeCopies(const Registry& registry, std::span<const entt::entity> entities,
                                                            glm::vec3 offset);

} // namespace moa::ecs::commands
