/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>

#include <memory>
#include <string>
#include <vector>

namespace moa::ecs::commands
{
class Command;
} // namespace moa::ecs::commands

namespace moa::ecs::systems
{

/// Do the changes to the map, and keep them in a history that the user can undo and redo.
class CommandSystemInterface
{
public:
	virtual ~CommandSystemInterface() = default;

	/// Do the command and put it in the history. The history after the current position goes away. While a merge is
	/// open, a command that joins the last one does not make a new entry.
	virtual void Execute(std::unique_ptr<commands::Command> command) = 0;

	/// Stop the merge into the last command, at the end of an action (for example when the user releases a drag).
	virtual void EndMerge() = 0;

	virtual bool Undo() = 0;
	virtual bool Redo() = 0;
	[[nodiscard]] virtual bool CanUndo() const = 0;
	[[nodiscard]] virtual bool CanRedo() const = 0;

	/// The descriptions of the commands in the history, the oldest first.
	[[nodiscard]] virtual std::vector<std::string> Descriptions() const = 0;

	/// The number of commands that are done. Undo makes it smaller; redo makes it larger.
	[[nodiscard]] virtual size_t Position() const = 0;

	/// Remove all the history, for example when a new map loads.
	virtual void Clear() = 0;

	/// Return true if the map changed since the last save.
	[[nodiscard]] virtual bool IsModified() const = 0;
	virtual void MarkSaved() = 0;
};

} // namespace moa::ecs::systems
