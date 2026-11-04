/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <memory>
#include <string>

#include <entt/entity/entity.hpp>
#include <moa/common/Result.h>
#include <moa/gamestate/QuestSave.h>

#include "Commands.h"
#include "ECS/Components/Quests.h"

namespace moa::ecs::commands
{

/// Change the saved state of one quest.
class ChangeQuest final: public Command
{
public:
	ChangeQuest(std::string description, entt::entity entity, components::Quest before, components::Quest after);

	[[nodiscard]] std::string Description() const override { return _description; }
	void Do(Registry& registry) override;
	void Undo(Registry& registry) override;

	[[nodiscard]] entt::entity Entity() const { return _entity; }

private:
	std::string _description;
	entt::entity _entity;
	components::Quest _before;
	components::Quest _after;
};

/// Make a command that gives a quest a new status. Return an error if the entity is not a quest or the quest already
/// has the status.
[[nodiscard]] Result<std::unique_ptr<ChangeQuest>> MakeSetQuestStatus(const Registry& registry, entt::entity quest,
                                                                      gamestate::QuestStatus status);

} // namespace moa::ecs::commands
