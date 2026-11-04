/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#if defined(MOA_CUSTOM_CONTENT)

#include <cstdint>

#include <memory>
#include <string>
#include <vector>

#include <entt/entity/entity.hpp>
#include <moa/common/Result.h>

#include "Commands.h"
#include "ECS/Components/CustomContent.h"

namespace moa::ecs::commands
{

/// Add custom items. The first Do makes the entities; an undo marks them removed and a redo brings the same entities
/// back.
class AddCustomItems final: public Command
{
public:
	AddCustomItems(std::string description, std::vector<components::CustomItem> items);

	[[nodiscard]] std::string Description() const override { return _description; }
	void Do(Registry& registry) override;
	void Undo(Registry& registry) override;

	[[nodiscard]] const std::vector<entt::entity>& Added() const { return _added; }

private:
	std::string _description;
	std::vector<components::CustomItem> _items;
	std::vector<entt::entity> _added;
};

/// Remove a custom item. The entity stays with the `RemovedCustomItem` component, so that an undo brings it back.
class RemoveCustomItem final: public Command
{
public:
	explicit RemoveCustomItem(entt::entity entity, std::string name);

	[[nodiscard]] std::string Description() const override;
	void Do(Registry& registry) override;
	void Undo(Registry& registry) override;

private:
	entt::entity _entity;
	std::string _name;
};

/// Change the values of one custom item.
class ChangeCustomItem final: public Command
{
public:
	/// Commands with the same merge key (not zero) for the same item join into one entry of the history.
	ChangeCustomItem(std::string description, entt::entity entity, components::CustomItem before, components::CustomItem after,
	                 uint64_t mergeKey = 0);

	[[nodiscard]] std::string Description() const override { return _description; }
	void Do(Registry& registry) override;
	void Undo(Registry& registry) override;
	[[nodiscard]] bool Merge(const Command& next) override;

private:
	std::string _description;
	entt::entity _entity;
	components::CustomItem _before;
	components::CustomItem _after;
	uint64_t _mergeKey;
};

/// Check the values of an item as the parser of the mod reads them: write a pack with the item and read it again.
/// Return the error of the parser, without the path of the field in the pack.
[[nodiscard]] Result<void> CheckCustomItem(const moa_mod::objects::PackResource& item);

/// Return the custom items that are not removed, in the order of their names.
[[nodiscard]] std::vector<entt::entity> CustomItems(const Registry& registry);

/// Make a command that adds custom items. Return an error if an item is not correct, or if its name (the case of ASCII
/// letters is ignored) is the name of another item.
[[nodiscard]] Result<std::unique_ptr<AddCustomItems>>
MakeAddCustomItems(const Registry& registry, std::vector<components::CustomItem> items, std::string description);

/// Make a command that sets the values of a custom item. Return an error if the entity is not a custom item, if the new
/// values are not correct, if the new name is the name of another item, or if nothing changes.
[[nodiscard]] Result<std::unique_ptr<ChangeCustomItem>> MakeChangeCustomItem(const Registry& registry, entt::entity entity,
                                                                             components::CustomItem after, uint64_t mergeKey);

/// Make a command that removes a custom item, or an error if the entity is not a custom item.
[[nodiscard]] Result<std::unique_ptr<RemoveCustomItem>> MakeRemoveCustomItem(const Registry& registry, entt::entity entity);

} // namespace moa::ecs::commands

#endif
