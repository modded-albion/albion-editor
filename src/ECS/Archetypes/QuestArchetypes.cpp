/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "QuestArchetypes.h"

#include "ECS/Components/Quests.h"
#include "ECS/Registry.h"

namespace moa::ecs::archetypes
{

size_t CreateQuests(Registry& registry, const gamestate::QuestSave& save)
{
	for (size_t i = 0; i < save.quests.size(); ++i)
	{
		const auto& quest = save.quests[i];
		registry.Assign<components::Quest>(registry.Create(), components::Quest {
		                                                          .sourceIndex = i,
		                                                          .id = quest.id,
		                                                          .status = quest.status,
		                                                      });
	}
	return save.quests.size();
}

} // namespace moa::ecs::archetypes
