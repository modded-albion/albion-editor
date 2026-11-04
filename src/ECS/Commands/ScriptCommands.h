/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstdint>

#include <memory>
#include <span>
#include <string>

#include <entt/entity/entity.hpp>
#include <moa/common/Result.h>
#include <moa/maparser/ScriptEdit.h>

#include "Commands.h"

namespace moa::ecs::commands
{

/// Change the text of one flow script.
class ChangeScriptText final: public Command
{
public:
	/// Commands with the same merge key (not zero) for the same script join into one entry of the history.
	ChangeScriptText(std::string description, entt::entity entity, std::string before, std::string after,
	                 uint64_t mergeKey = 0);

	[[nodiscard]] std::string Description() const override { return _description; }
	void Do(Registry& registry) override;
	void Undo(Registry& registry) override;
	[[nodiscard]] bool Merge(const Command& next) override;

private:
	std::string _description;
	entt::entity _entity;
	std::string _before;
	std::string _after;
	uint64_t _mergeKey;
};

/// Make a command that sets the text of a flow script. Return an error if the entity is not an open flow script, or
/// if nothing changes.
[[nodiscard]] Result<std::unique_ptr<ChangeScriptText>>
MakeSetScriptText(const Registry& registry, entt::entity entity, std::string text, std::string description, uint64_t mergeKey);

/// Make a command that applies edits to the text of a flow script, for example a new value of one argument. Only the
/// bytes of the edits change.
[[nodiscard]] Result<std::unique_ptr<ChangeScriptText>> MakeEditScript(const Registry& registry, entt::entity entity,
                                                                       std::span<const maparser::TextEdit> edits,
                                                                       std::string description, uint64_t mergeKey);

} // namespace moa::ecs::commands
