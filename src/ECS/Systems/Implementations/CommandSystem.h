/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#if !defined(LOCATOR_IMPLEMENTATIONS)
#error "Include this file only in Locator.cpp and in tests that make their own systems"
#endif

#include <cstddef>

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "ECS/Commands/Commands.h"
#include "ECS/Systems/CommandSystemInterface.h"

namespace moa::ecs
{
class Registry;
} // namespace moa::ecs

namespace moa::ecs::systems
{

class CommandSystem final: public CommandSystemInterface
{
public:
	explicit CommandSystem(Registry& registry);

	void Execute(std::unique_ptr<commands::Command> command) override;
	void EndMerge() override { _mergeOpen = false; }
	bool Undo() override;
	bool Redo() override;
	[[nodiscard]] bool CanUndo() const override;
	[[nodiscard]] bool CanRedo() const override;
	[[nodiscard]] std::vector<std::string> Descriptions() const override;
	[[nodiscard]] size_t Position() const override { return _position; }
	void Clear() override;
	[[nodiscard]] bool IsModified() const override { return !_savedPosition || *_savedPosition != _position; }
	void MarkSaved() override { _savedPosition = _position; }

private:
	Registry& _registry;
	std::vector<std::unique_ptr<commands::Command>> _commands;
	size_t _position = 0;
	bool _mergeOpen = false;
	/// The position at the last save. Empty when no position of the history is the saved map.
	std::optional<size_t> _savedPosition = 0;
};

} // namespace moa::ecs::systems
