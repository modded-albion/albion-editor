/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "TableStatementCommands.h"

#include <utility>

#include "ECS/Components/TableStatements.h"
#include "ECS/Registry.h"

namespace moa::ecs::commands
{

namespace
{
void SetText(Registry& registry, entt::entity entity, const std::string& text)
{
	const auto& field = registry.Get<components::TableStatement>(entity);
	const auto* functions = registry.Context().find<components::ScriptFunctions>();
	const auto* names = registry.Context().find<components::TableStatementNames>();
	registry.AssignOrReplace<components::TableStatementText>(
	    entity, components::MakeTableStatementText(text, field.form, functions, names));
}
} // namespace

ChangeTableStatement::ChangeTableStatement(std::string description, entt::entity entity, std::string before, std::string after,
                                           uint64_t mergeKey)
    : _description(std::move(description))
    , _entity(entity)
    , _before(std::move(before))
    , _after(std::move(after))
    , _mergeKey(mergeKey)
{
}

void ChangeTableStatement::Do(Registry& registry)
{
	SetText(registry, _entity, _after);
}

void ChangeTableStatement::Undo(Registry& registry)
{
	SetText(registry, _entity, _before);
}

bool ChangeTableStatement::Merge(const Command& next)
{
	const auto* other = dynamic_cast<const ChangeTableStatement*>(&next);
	if (other == nullptr || _mergeKey == 0 || other->_mergeKey != _mergeKey || other->_entity != _entity)
	{
		return false;
	}
	_after = other->_after;
	return true;
}

Result<std::unique_ptr<ChangeTableStatement>> MakeSetTableStatement(const Registry& registry, entt::entity entity,
                                                                    std::string text, std::string description,
                                                                    uint64_t mergeKey)
{
	const auto* current = registry.TryGet<components::TableStatementText>(entity);
	if (current == nullptr || !registry.Has<components::TableStatement>(entity))
	{
		return MakeError("the entity is not a field of a game table");
	}
	if (current->text == text)
	{
		return MakeError("the text of the field does not change");
	}
	return std::make_unique<ChangeTableStatement>(std::move(description), entity, current->text, std::move(text), mergeKey);
}

Result<std::unique_ptr<ChangeTableStatement>> MakeEditTableStatement(const Registry& registry, entt::entity entity,
                                                                     std::span<const maparser::TextEdit> edits,
                                                                     std::string description, uint64_t mergeKey)
{
	const auto* current = registry.TryGet<components::TableStatementText>(entity);
	if (current == nullptr)
	{
		return MakeError("the entity is not a field of a game table");
	}
	auto text = maparser::ApplyEdits(current->text, edits);
	if (!text)
	{
		return text.GetError();
	}
	return MakeSetTableStatement(registry, entity, std::move(*text), std::move(description), mergeKey);
}

} // namespace moa::ecs::commands
