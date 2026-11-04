/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "HandPowerCommands.h"

#include <cmath>

#include <format>
#include <utility>

#include "ECS/Registry.h"

namespace moa::ecs::commands
{

namespace
{
[[nodiscard]] bool SameFields(const gamestate::HandPower& a, const gamestate::HandPower& b)
{
	return a.title == b.title && a.description == b.description && a.values == b.values;
}

void SetMana(Registry& registry, float mana)
{
	registry.Context().insert_or_assign(components::HandMana {.mana = mana});
}
} // namespace

ChangeHandPower::ChangeHandPower(std::string description, entt::entity entity, components::HandPower before,
                                 components::HandPower after, uint64_t mergeKey)
    : _description(std::move(description))
    , _entity(entity)
    , _before(std::move(before))
    , _after(std::move(after))
    , _mergeKey(mergeKey)
{
}

void ChangeHandPower::Do(Registry& registry)
{
	registry.AssignOrReplace<components::HandPower>(_entity, _after);
}

void ChangeHandPower::Undo(Registry& registry)
{
	registry.AssignOrReplace<components::HandPower>(_entity, _before);
}

bool ChangeHandPower::Merge(const Command& next)
{
	const auto* other = dynamic_cast<const ChangeHandPower*>(&next);
	if (other == nullptr || _mergeKey == 0 || other->_mergeKey != _mergeKey || other->_entity != _entity)
	{
		return false;
	}
	_after = other->_after;
	return true;
}

ChangeHandMana::ChangeHandMana(float before, float after, uint64_t mergeKey)
    : _before(before)
    , _after(after)
    , _mergeKey(mergeKey)
{
}

std::string ChangeHandMana::Description() const
{
	return std::format("Set the mana of the hand to {}", _after);
}

void ChangeHandMana::Do(Registry& registry)
{
	SetMana(registry, _after);
}

void ChangeHandMana::Undo(Registry& registry)
{
	SetMana(registry, _before);
}

bool ChangeHandMana::Merge(const Command& next)
{
	const auto* other = dynamic_cast<const ChangeHandMana*>(&next);
	if (other == nullptr || _mergeKey == 0 || other->_mergeKey != _mergeKey)
	{
		return false;
	}
	_after = other->_after;
	return true;
}

Result<std::unique_ptr<ChangeHandPower>> MakeSetHandPower(const Registry& registry, entt::entity entity,
                                                          gamestate::HandPower value, uint64_t mergeKey)
{
	const auto* before = registry.Valid(entity) ? registry.TryGet<components::HandPower>(entity) : nullptr;
	if (before == nullptr)
	{
		return MakeError("the entity is not a hand power");
	}
	// Only the title, the description and the numbers change. The other fields identify the record.
	auto after = *before;
	after.value.title = std::move(value.title);
	after.value.description = std::move(value.description);
	after.value.values = value.values;
	for (const auto& number : after.value.values)
	{
		if (number && !std::isfinite(*number))
		{
			return MakeError("a value of {} is not a number", before->value.indexer);
		}
	}
	if (SameFields(before->value, after.value))
	{
		return MakeError("the hand power {} does not change", before->value.indexer);
	}
	auto description = std::format("Change hand power {}", before->value.indexer);
	return std::make_unique<ChangeHandPower>(std::move(description), entity, *before, std::move(after), mergeKey);
}

Result<std::unique_ptr<ChangeHandMana>> MakeSetHandMana(const Registry& registry, float mana, uint64_t mergeKey)
{
	const auto* current = registry.Context().find<components::HandMana>();
	if (current == nullptr || !current->mana)
	{
		return MakeError("the start map has no mana of the hand");
	}
	if (!std::isfinite(mana) || mana < 0.0f)
	{
		return MakeError("the mana must be a number of zero or more");
	}
	if (*current->mana == mana)
	{
		return MakeError("the mana does not change");
	}
	return std::make_unique<ChangeHandMana>(*current->mana, mana, mergeKey);
}

} // namespace moa::ecs::commands
