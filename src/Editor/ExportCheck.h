/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>

#include <vector>

#include <moa/common/Result.h>
#include <moa/gamestate/MapCheck.h>

namespace moa::resources
{
class ResourcesInterface;
} // namespace moa::resources

namespace moa::ecs
{
class Registry;
} // namespace moa::ecs

namespace moa::editor
{

/// The result of a check of the edited start map.
struct StartMapCheck
{
	/// The issues that the original start map does not have: the issues of the edits.
	std::vector<gamestate::CheckIssue> issues;
	/// The number of issues that the original start map has too. The game data has these issues already.
	size_t inOriginal = 0;
};

/// Check the start map with the edits of the registry, before the editor writes it: the objects that the game can
/// refuse, lose or change. The area of the check is the land, if the land is loaded.
[[nodiscard]] Result<StartMapCheck> CheckStartMap(resources::ResourcesInterface& resources, const ecs::Registry& registry);

/// Remove from `issues` each issue that `original` has too (the same kind, name and message), and return the number
/// that it removed.
size_t RemoveOriginalIssues(std::vector<gamestate::CheckIssue>& issues, const std::vector<gamestate::CheckIssue>& original);

} // namespace moa::editor
