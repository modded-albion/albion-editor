/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstdint>

#include <memory>
#include <string>

#include <entt/entity/entity.hpp>
#include <moa/maparser/TableStatement.h>

#include "Scripts.h"

namespace moa::ecs::components
{

/// One field of one row of a game table that holds statements, for example the power of a gift. The tables are data
/// of the game for all maps: an export writes each changed table to its TextAsset. Each field is one entity, so that
/// the commands and the undo history work on it as on the flow scripts.
struct TableStatement
{
	std::string table;   ///< The name of the TextAsset of the table, for example `NGBusinessGift`.
	int32_t row = 0;     ///< The index of the row in the table.
	std::string rowName; ///< The name of the row, for the lists.
	std::string rowType; ///< The type of the row, or empty.
	std::string key;     ///< The key of the field, for example `m_power`.
	maparser::StatementForm form = maparser::StatementForm::Statement;
	bool runs = true; ///< False if the game does not run the field.
};

/// The text of a table field and its parts, with the problems that the checks find. An edit changes the text and
/// reads the parts again.
struct TableStatementText
{
	std::string text;
	maparser::Script script;
};

/// A table field that the user selected in the table statements view.
struct SelectedTableStatement
{
};

/// The names of the other tables that the checks of the table fields use. The registry context keeps one.
struct TableStatementNames
{
	std::shared_ptr<const maparser::StatementNames> names;
};

/// A request to show a table field in the Scripts panel. The registry context keeps one until the panel shows it.
struct TableStatementRequest
{
	entt::entity entity = entt::null;
};

/// Read the parts of a field text and check them with the function table and the names of the registry context, if
/// it has them.
[[nodiscard]] inline TableStatementText MakeTableStatementText(std::string text, maparser::StatementForm form,
                                                               const ScriptFunctions* functions,
                                                               const TableStatementNames* names)
{
	TableStatementText result {.text = std::move(text), .script = {}};
	result.script = maparser::ParseTableStatement(result.text, form);
	maparser::ValidateTableStatement(result.script, result.text, form, functions != nullptr ? functions->table.get() : nullptr,
	                                 names != nullptr ? names->names.get() : nullptr);
	return result;
}

} // namespace moa::ecs::components
