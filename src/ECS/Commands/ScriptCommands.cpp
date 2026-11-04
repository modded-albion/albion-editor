/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "ScriptCommands.h"

#include <utility>

#include "ECS/Components/Scripts.h"
#include "ECS/Registry.h"

namespace moa::ecs::commands
{

namespace
{
void SetText(Registry& registry, entt::entity entity, const std::string& text)
{
	const auto* functions = registry.Context().find<components::ScriptFunctions>();
	registry.AssignOrReplace<components::ScriptText>(entity, components::MakeScriptText(text, functions));
}
} // namespace

ChangeScriptText::ChangeScriptText(std::string description, entt::entity entity, std::string before, std::string after,
                                   uint64_t mergeKey)
    : _description(std::move(description))
    , _entity(entity)
    , _before(std::move(before))
    , _after(std::move(after))
    , _mergeKey(mergeKey)
{
}

void ChangeScriptText::Do(Registry& registry)
{
	SetText(registry, _entity, _after);
}

void ChangeScriptText::Undo(Registry& registry)
{
	SetText(registry, _entity, _before);
}

bool ChangeScriptText::Merge(const Command& next)
{
	const auto* other = dynamic_cast<const ChangeScriptText*>(&next);
	if (other == nullptr || _mergeKey == 0 || other->_mergeKey != _mergeKey || other->_entity != _entity)
	{
		return false;
	}
	_after = other->_after;
	return true;
}

Result<std::unique_ptr<ChangeScriptText>> MakeSetScriptText(const Registry& registry, entt::entity entity, std::string text,
                                                            std::string description, uint64_t mergeKey)
{
	const auto* current = registry.TryGet<components::ScriptText>(entity);
	if (current == nullptr || !registry.Has<components::FlowScript>(entity))
	{
		return MakeError("the script is not open");
	}
	if (current->text == text)
	{
		return MakeError("the text of the script does not change");
	}
	return std::make_unique<ChangeScriptText>(std::move(description), entity, current->text, std::move(text), mergeKey);
}

Result<std::unique_ptr<ChangeScriptText>> MakeEditScript(const Registry& registry, entt::entity entity,
                                                         std::span<const maparser::TextEdit> edits, std::string description,
                                                         uint64_t mergeKey)
{
	const auto* current = registry.TryGet<components::ScriptText>(entity);
	if (current == nullptr)
	{
		return MakeError("the script is not open");
	}
	auto text = maparser::ApplyEdits(current->text, edits);
	if (!text)
	{
		return text.GetError();
	}
	return MakeSetScriptText(registry, entity, std::move(*text), std::move(description), mergeKey);
}

} // namespace moa::ecs::commands
