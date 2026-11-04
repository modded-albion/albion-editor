/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>

#include <optional>
#include <string>

#include <entt/resource/resource.hpp>
#include <moa/gamestate/QuestSave.h>

namespace moa::ecs::components
{

/// The saved state of one quest of the start map. Each quest is one entity, so that the commands and the undo history
/// work on quests as on the map objects. The editor changes only the status.
struct Quest
{
	size_t sourceIndex = 0; ///< The index of the quest in the saved quests of the start map.
	std::string id;         ///< The quest in the scene that this state is for.
	/// The status. It has no value if the start map gives a name that the editor does not know; the editor then
	/// keeps the original text.
	std::optional<gamestate::QuestStatus> status;
};

/// A quest that the user selected in the quest panel.
struct SelectedQuest
{
};

/// The saved quests of the start map as the game data gives them, for the fields that the editor shows but does not
/// change. The registry context keeps one of these. The data stays in the resource cache.
struct QuestSaveData
{
	entt::resource<gamestate::QuestSave> save;
};

} // namespace moa::ecs::components
