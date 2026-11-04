/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "TableStatementArchetypes.h"

#include <cstdint>

#include <string>

#include "ECS/Components/TableStatements.h"
#include "ECS/Registry.h"

namespace moa::ecs::archetypes
{

size_t CreateTableStatements(Registry& registry, std::string_view table, std::span<const gamestate::KnackRow> rows)
{
	const auto* functions = registry.Context().find<components::ScriptFunctions>();
	const auto* names = registry.Context().find<components::TableStatementNames>();
	size_t created = 0;
	for (const auto& field : maparser::StatementFields())
	{
		if (field.table != table)
		{
			continue;
		}
		for (size_t index = 0; index < rows.size(); ++index)
		{
			const auto& row = rows[index];
			const auto value = row.Get(field.key);
			const auto type = field.typeKey.empty() ? std::string_view() : row.Get(field.typeKey);
			if (value.empty() || !field.HoldsStatements(type))
			{
				continue;
			}
			auto name = std::string(row.Get(field.nameKey));
			if (!field.secondKey.empty())
			{
				name += " / " + std::string(row.Get(field.secondKey));
			}
			const auto entity = registry.Create();
			registry.Assign<components::TableStatement>(entity, components::TableStatement {.table = std::string(table),
			                                                                                .row = static_cast<int32_t>(index),
			                                                                                .rowName = std::move(name),
			                                                                                .rowType = std::string(type),
			                                                                                .key = std::string(field.key),
			                                                                                .form = field.form,
			                                                                                .runs = field.runs});
			registry.Assign<components::TableStatementText>(
			    entity, components::MakeTableStatementText(std::string(value), field.form, functions, names));
			++created;
		}
	}
	return created;
}

} // namespace moa::ecs::archetypes
