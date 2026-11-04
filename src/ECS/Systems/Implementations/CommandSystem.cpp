/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#define LOCATOR_IMPLEMENTATIONS

#include "CommandSystem.h"

#include <utility>

#include "ECS/Components/Editing.h"
#include "ECS/Registry.h"

namespace moa::ecs::systems
{

CommandSystem::CommandSystem(Registry& registry)
    : _registry(registry)
{
}

void CommandSystem::Execute(std::unique_ptr<commands::Command> command)
{
	if (!command)
	{
		return;
	}
	command->Do(_registry);
	if (_mergeOpen && _position == _commands.size() && _position > 0 && _commands[_position - 1]->Merge(*command))
	{
		// The last command changed, so the map at the saved position is not the map that the history shows.
		if (_savedPosition == _position)
		{
			_savedPosition.reset();
		}
		return;
	}
	if (_savedPosition && *_savedPosition > _position)
	{
		// The saved state was in the redo part of the history, which goes away.
		_savedPosition.reset();
	}
	_commands.resize(_position);
	_commands.push_back(std::move(command));
	_position = _commands.size();
	_mergeOpen = true;
}

bool CommandSystem::CanUndo() const
{
	return _position > 0 && !_registry.Context().contains<components::ActionInProgress>();
}

bool CommandSystem::CanRedo() const
{
	return _position < _commands.size() && !_registry.Context().contains<components::ActionInProgress>();
}

bool CommandSystem::Undo()
{
	if (!CanUndo())
	{
		return false;
	}
	_mergeOpen = false;
	_commands[--_position]->Undo(_registry);
	return true;
}

bool CommandSystem::Redo()
{
	if (!CanRedo())
	{
		return false;
	}
	_mergeOpen = false;
	_commands[_position++]->Do(_registry);
	return true;
}

std::vector<std::string> CommandSystem::Descriptions() const
{
	std::vector<std::string> descriptions;
	descriptions.reserve(_commands.size());
	for (const auto& command : _commands)
	{
		descriptions.push_back(command->Description());
	}
	return descriptions;
}

void CommandSystem::Clear()
{
	_commands.clear();
	_position = 0;
	_mergeOpen = false;
	_savedPosition = 0;
}

} // namespace moa::ecs::systems
