/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "QuestCommands.h"

#include <format>
#include <utility>

#include "ECS/Registry.h"

namespace moa::ecs::commands
{

ChangeQuest::ChangeQuest(std::string description, entt::entity entity, components::Quest before, components::Quest after)
    : _description(std::move(description))
    , _entity(entity)
    , _before(std::move(before))
    , _after(std::move(after))
{
}

void ChangeQuest::Do(Registry& registry)
{
	registry.AssignOrReplace<components::Quest>(_entity, _after);
}

void ChangeQuest::Undo(Registry& registry)
{
	registry.AssignOrReplace<components::Quest>(_entity, _before);
}

Result<std::unique_ptr<ChangeQuest>> MakeSetQuestStatus(const Registry& registry, entt::entity quest,
                                                        gamestate::QuestStatus status)
{
	const auto* before = registry.Valid(quest) ? registry.TryGet<components::Quest>(quest) : nullptr;
	if (before == nullptr)
	{
		return MakeError("the entity is not a quest");
	}
	if (before->status == status)
	{
		return MakeError("the quest {} already has the status {}", before->id, gamestate::QuestStatusName(status));
	}
	auto after = *before;
	after.status = status;
	auto description = std::format("Set quest {} to {}", before->id, gamestate::QuestStatusName(status));
	return std::make_unique<ChangeQuest>(std::move(description), quest, *before, std::move(after));
}

} // namespace moa::ecs::commands
