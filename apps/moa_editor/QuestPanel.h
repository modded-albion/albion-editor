/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <array>
#include <string>

namespace moa::ecs
{
class Registry;
namespace systems
{
class CommandSystemInterface;
} // namespace systems
} // namespace moa::ecs

namespace moa::editor
{

/// The Quests panel: the saved quests of the start map. A click on a quest selects it and shows its fields. The user
/// can change the status of the selected quest with a command. The other fields are read only, because their effect
/// in the game is not known.
class QuestPanel
{
public:
	void Draw(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands, std::string& status, bool& open);

private:
	std::array<char, 64> _filter {};
};

} // namespace moa::editor
