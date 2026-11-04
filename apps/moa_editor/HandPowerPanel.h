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

/// The Hand powers panel: the spells of the player's hand. It shows the mana of the hand in the start map, and the
/// hand powers of the game (one record for each level of each power). The user can change the mana, and the numbers,
/// the title and the description of a hand power, with commands. The hand powers are data of the game for all maps:
/// an export writes them to the `MAHandPowerInfo` text asset.
class HandPowerPanel
{
public:
	void Draw(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands, std::string& status, bool& open);

private:
	std::array<char, 64> _filter {};
};

} // namespace moa::editor
