/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>

#include <optional>

#include <moa/gamestate/HandPowers.h>

namespace moa::ecs::components
{

/// One level of one hand power (a spell of the player's hand). The hand powers are data of the game for all maps,
/// not data of the start map: an export writes them to the `MAHandPowerInfo` text asset. Each level is one entity, so
/// that the commands and the undo history work on them as on the map objects.
struct HandPower
{
	size_t sourceIndex = 0; ///< The index of the record in the `MAHandPowerInfo` list.
	gamestate::HandPower value;
};

/// A hand power that the user selected in the hand power panel.
struct SelectedHandPower
{
};

/// The mana of the hand in the start map (`m_powerMana`). The registry context keeps one of these.
struct HandMana
{
	std::optional<float> mana; ///< No value if the start map does not have the field.
};

} // namespace moa::ecs::components
