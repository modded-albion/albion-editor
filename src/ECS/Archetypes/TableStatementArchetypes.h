/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>

#include <span>
#include <string_view>

#include <moa/gamestate/KnackTable.h>

namespace moa::ecs
{
class Registry;
} // namespace moa::ecs

namespace moa::ecs::archetypes
{

/// Make one entity for each field of a table that holds statements and has a text: the fields that
/// `maparser::StatementFields` gives for the table, in the rows of a type that the field lists. Read and check the text
/// of each field with the function table and the names of the registry context. Return the number of entities.
size_t CreateTableStatements(Registry& registry, std::string_view table, std::span<const gamestate::KnackRow> rows);

} // namespace moa::ecs::archetypes
