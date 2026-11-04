/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>

#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <moa/common/Result.h>

/// Read and write the tables of the game's Knack data base, for example `NGBusinessGift` or `MANightCardInfo`: a JSON
/// list of rows, each row an object of fields. The writer changes only the text of the fields that an edit changes,
/// so the other bytes stay as the game has them.
namespace moa::gamestate
{

/// One row of a Knack table: the fields in the order of the text.
struct KnackRow
{
	/// The key and the value of each field. A string field gives its text with the escapes decoded; another field
	/// gives its JSON text (`12`, `true`).
	std::vector<std::pair<std::string, std::string>> fields;

	/// The value of the first field with this key, or an empty text.
	[[nodiscard]] std::string_view Get(std::string_view key) const;
};

/// Read a Knack table.
[[nodiscard]] Result<std::vector<KnackRow>> ParseKnackTable(std::string_view json);

/// A new text for one string field of one row.
struct KnackTextEdit
{
	size_t row = 0;
	std::string key;
	std::string value;
};

/// Write a Knack table with new texts of string fields. A field whose new text is its original text keeps its bytes,
/// so a list of edits that change nothing gives the original text. The new text of a field escapes each character
/// that is not ASCII (for example the curly quote), as the tables of the game do. Return an error if a row or a string field is
/// missing, or if two edits change one field.
[[nodiscard]] Result<std::string> WriteKnackTable(std::string_view json, std::span<const KnackTextEdit> edits);

/// Write a JSON string in the style of the Knack tables: quotes, the usual escapes, and `\uXXXX` for each character
/// that is not ASCII.
[[nodiscard]] std::string FormatKnackString(std::string_view value);

} // namespace moa::gamestate
