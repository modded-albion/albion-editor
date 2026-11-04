/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstdint>

#include <memory>
#include <optional>
#include <string>

#include <entt/entity/entity.hpp>
#include <moa/common/Result.h>
#include <moa/gamestate/HandPowers.h>

#include "Commands.h"
#include "ECS/Components/HandPowers.h"

namespace moa::ecs::commands
{

/// Change the fields of one hand power.
class ChangeHandPower final: public Command
{
public:
	/// Commands with the same merge key (not zero) for the same hand power join into one entry of the history.
	ChangeHandPower(std::string description, entt::entity entity, components::HandPower before, components::HandPower after,
	                uint64_t mergeKey = 0);

	[[nodiscard]] std::string Description() const override { return _description; }
	void Do(Registry& registry) override;
	void Undo(Registry& registry) override;
	[[nodiscard]] bool Merge(const Command& next) override;

private:
	std::string _description;
	entt::entity _entity;
	components::HandPower _before;
	components::HandPower _after;
	uint64_t _mergeKey;
};

/// Change the mana of the hand in the start map (the `HandMana` of the registry context).
class ChangeHandMana final: public Command
{
public:
	ChangeHandMana(float before, float after, uint64_t mergeKey = 0);

	[[nodiscard]] std::string Description() const override;
	void Do(Registry& registry) override;
	void Undo(Registry& registry) override;
	[[nodiscard]] bool Merge(const Command& next) override;

private:
	float _before;
	float _after;
	uint64_t _mergeKey;
};

/// Make a command that sets the fields of a hand power. The id, the name and the level do not change. Return an error
/// if the entity is not a hand power, or if nothing changes.
[[nodiscard]] Result<std::unique_ptr<ChangeHandPower>> MakeSetHandPower(const Registry& registry, entt::entity entity,
                                                                        gamestate::HandPower value, uint64_t mergeKey);

/// Make a command that sets the mana of the hand. Return an error if the start map has no mana, if the value is
/// below zero or not a number, or if nothing changes.
[[nodiscard]] Result<std::unique_ptr<ChangeHandMana>> MakeSetHandMana(const Registry& registry, float mana, uint64_t mergeKey);

} // namespace moa::ecs::commands
