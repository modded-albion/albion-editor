/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstdint>

#include <string>
#include <vector>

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

/// A dialog that shows the objects that the game can refuse before the editor writes the start map. If the edits have
/// no issues, the write starts at once. Else the user reads the list and writes anyway, or stops. An error stops the
/// write.
class ExportCheckDialog
{
public:
	/// The write that waits for the check.
	enum class Action : uint8_t
	{
		None, ///< Only show the issues.
		SaveStartMap,
		ExportGameData,
		ExportMapOverride,
		ExportModZip,
	};

	/// Check the start map. Return true if the action can start now. Else open the dialog, and tell why in `status`.
	[[nodiscard]] bool Ask(Action action, resources::ResourcesInterface& resources, const ecs::Registry& registry,
	                       std::string& status);

	/// Draw the dialog. Return the action that the user confirmed, or `Action::None`.
	[[nodiscard]] Action Draw(ecs::Registry& registry);

private:
	std::vector<gamestate::CheckIssue> _issues;
	size_t _inOriginal = 0;
	Action _action = Action::None;
	bool _open = false;
};

} // namespace moa::editor
