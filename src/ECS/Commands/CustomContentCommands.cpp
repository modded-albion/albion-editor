/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "CustomContentCommands.h"

#if defined(MOA_CUSTOM_CONTENT)

#include <algorithm>
#include <format>
#include <utility>

#include <moa_mod/objects/PackWriter.h>

#include "ECS/Registry.h"

namespace moa::ecs::commands
{
namespace
{

namespace objects = moa_mod::objects;
using components::CustomItem;
using components::RemovedCustomItem;
using components::SelectedCustomItem;

/// Return an error if another item that is not removed has the name.
[[nodiscard]] Result<void> CheckUniqueName(const Registry& registry, std::string_view name, entt::entity self)
{
	for (const auto entity : CustomItems(registry))
	{
		if (entity != self && objects::EqualsIgnoreCase(registry.Get<CustomItem>(entity).item.name, name))
		{
			return MakeError("another item has the name {}", name);
		}
	}
	return {};
}

} // namespace

Result<void> CheckCustomItem(const objects::PackResource& item)
{
	objects::Pack pack;
	pack.id = "check";
	pack.name = "check";
	pack.resources = {item};
	auto parsed = objects::ParsePack(objects::WritePack(pack));
	if (!parsed)
	{
		// The message starts with the path of the field in the pack, for example "throwables[0].mass: ...".
		auto message = parsed.GetError().message;
		if (const auto dot = message.find("]."); dot != std::string::npos)
		{
			message = message.substr(dot + 2);
		}
		return MakeError("{}", message);
	}
	return {};
}

std::vector<entt::entity> CustomItems(const Registry& registry)
{
	std::vector<entt::entity> items;
	for (const auto entity : registry.View<const CustomItem>(entt::exclude<RemovedCustomItem>))
	{
		items.push_back(entity);
	}
	std::ranges::sort(items, [&registry](entt::entity a, entt::entity b) {
		return registry.Get<CustomItem>(a).item.name < registry.Get<CustomItem>(b).item.name;
	});
	return items;
}

AddCustomItems::AddCustomItems(std::string description, std::vector<CustomItem> items)
    : _description(std::move(description))
    , _items(std::move(items))
{
}

void AddCustomItems::Do(Registry& registry)
{
	if (_added.empty())
	{
		for (const auto& item : _items)
		{
			const auto entity = registry.Create();
			registry.Assign<CustomItem>(entity, item);
			_added.push_back(entity);
		}
		return;
	}
	for (const auto entity : _added)
	{
		registry.Remove<RemovedCustomItem>(entity);
	}
}

void AddCustomItems::Undo(Registry& registry)
{
	for (const auto entity : _added)
	{
		registry.AssignOrReplace<RemovedCustomItem>(entity);
		registry.Remove<SelectedCustomItem>(entity);
	}
}

RemoveCustomItem::RemoveCustomItem(entt::entity entity, std::string name)
    : _entity(entity)
    , _name(std::move(name))
{
}

std::string RemoveCustomItem::Description() const
{
	return std::format("Remove the custom item {}", _name);
}

void RemoveCustomItem::Do(Registry& registry)
{
	registry.AssignOrReplace<RemovedCustomItem>(_entity);
	registry.Remove<SelectedCustomItem>(_entity);
}

void RemoveCustomItem::Undo(Registry& registry)
{
	registry.Remove<RemovedCustomItem>(_entity);
}

ChangeCustomItem::ChangeCustomItem(std::string description, entt::entity entity, CustomItem before, CustomItem after,
                                   uint64_t mergeKey)
    : _description(std::move(description))
    , _entity(entity)
    , _before(std::move(before))
    , _after(std::move(after))
    , _mergeKey(mergeKey)
{
}

void ChangeCustomItem::Do(Registry& registry)
{
	registry.AssignOrReplace<CustomItem>(_entity, _after);
}

void ChangeCustomItem::Undo(Registry& registry)
{
	registry.AssignOrReplace<CustomItem>(_entity, _before);
}

bool ChangeCustomItem::Merge(const Command& next)
{
	const auto* other = dynamic_cast<const ChangeCustomItem*>(&next);
	if (other == nullptr || _mergeKey == 0 || other->_mergeKey != _mergeKey || other->_entity != _entity)
	{
		return false;
	}
	_after = other->_after;
	return true;
}

Result<std::unique_ptr<AddCustomItems>> MakeAddCustomItems(const Registry& registry, std::vector<CustomItem> items,
                                                           std::string description)
{
	if (items.empty())
	{
		return MakeError("there are no items to add");
	}
	for (size_t i = 0; i < items.size(); ++i)
	{
		if (auto checked = CheckCustomItem(items[i].item); !checked)
		{
			return MakeError("{}: {}", items[i].item.name, checked.GetError().message);
		}
		if (auto unique = CheckUniqueName(registry, items[i].item.name, entt::null); !unique)
		{
			return unique.GetError();
		}
		for (size_t j = 0; j < i; ++j)
		{
			if (objects::EqualsIgnoreCase(items[i].item.name, items[j].item.name))
			{
				return MakeError("two new items have the name {}", items[i].item.name);
			}
		}
	}
	return std::make_unique<AddCustomItems>(std::move(description), std::move(items));
}

Result<std::unique_ptr<ChangeCustomItem>> MakeChangeCustomItem(const Registry& registry, entt::entity entity, CustomItem after,
                                                               uint64_t mergeKey)
{
	const auto* before = registry.Valid(entity) ? registry.TryGet<CustomItem>(entity) : nullptr;
	if (before == nullptr || registry.Has<RemovedCustomItem>(entity))
	{
		return MakeError("the entity is not a custom item");
	}
	if (after.item.kind == objects::PackKind::Spell)
	{
		// The name of a spell is its power and its level.
		const auto level = objects::PackValue(after.item, "level");
		if (level && std::holds_alternative<double>(*level))
		{
			after.item.name = objects::SpellItemName(after.item.templateName, static_cast<int>(std::get<double>(*level)));
			after.item.prefab = after.item.name;
		}
	}
	else if (before->item.prefab == before->item.name)
	{
		// The prefab follows the name, as in a new item.
		after.item.prefab = after.item.name;
	}
	if (*before == after)
	{
		return MakeError("the item {} does not change", before->item.name);
	}
	if (auto checked = CheckCustomItem(after.item); !checked)
	{
		return checked.GetError();
	}
	if (auto unique = CheckUniqueName(registry, after.item.name, entity); !unique)
	{
		return unique.GetError();
	}
	auto description = std::format("Change the custom item {}", after.item.name);
	return std::make_unique<ChangeCustomItem>(std::move(description), entity, *before, std::move(after), mergeKey);
}

Result<std::unique_ptr<RemoveCustomItem>> MakeRemoveCustomItem(const Registry& registry, entt::entity entity)
{
	const auto* item = registry.Valid(entity) ? registry.TryGet<CustomItem>(entity) : nullptr;
	if (item == nullptr || registry.Has<RemovedCustomItem>(entity))
	{
		return MakeError("the entity is not a custom item");
	}
	return std::make_unique<RemoveCustomItem>(entity, item->item.name);
}

} // namespace moa::ecs::commands

#endif
