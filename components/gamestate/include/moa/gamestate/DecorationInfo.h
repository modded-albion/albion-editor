/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <string>
#include <string_view>
#include <vector>

#include <moa/common/Result.h>

namespace moa::gamestate
{

/// One decoration that the game can place: an item of the `MADecorationInfo` text asset.
struct DecorationInfo
{
	std::string name;       ///< The name that a GameState decoration record keeps in `m_name`.
	std::string prefabName; ///< The prefab of the decoration.
	std::string displayName;
	std::string description;
	std::string type; ///< "Aesthetic", "Throwable" or "Intractable".
	/// True if the player can buy the decoration on the decoration strip.
	bool onDecorationStrip = false;
};

/// Read the `MADecorationInfo` text asset: a JSON list of decorations. The game keeps most values as text.
[[nodiscard]] Result<std::vector<DecorationInfo>> ParseDecorationInfo(std::string_view json);

} // namespace moa::gamestate
