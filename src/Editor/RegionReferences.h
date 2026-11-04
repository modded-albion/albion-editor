/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <entt/entity/entity.hpp>

namespace moa::ecs
{
class Registry;
} // namespace moa::ecs

namespace moa::editor
{

/// A text of the game data that can name a district, for example the start map or a flow script.
struct NamedText
{
	std::string where;     ///< The name that the user sees, for example `seedmoa` or a script path.
	std::string_view text; ///< The text. It must stay while the search runs.
};

/// One thing that needs a district.
struct DistrictReference
{
	std::string where;  ///< The kind of data or the text, for example `map object`, `region row` or `seedmoa`.
	std::string detail; ///< What names the district, for example the line of a text.
};

/// Find what needs a district: the map objects on its ground (the game finds the district of a building by its
/// position), the region row with its id, and each place in the texts that names its id. The search of the texts
/// gives no attention to case, because the game finds districts with no attention to case.
[[nodiscard]] std::vector<DistrictReference> FindDistrictReferences(const ecs::Registry& registry, entt::entity district,
                                                                    std::span<const NamedText> texts);

} // namespace moa::editor
