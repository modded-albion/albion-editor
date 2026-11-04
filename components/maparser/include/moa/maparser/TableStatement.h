/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Functions.h"
#include "Script.h"

/// Read the statements that some fields of the game tables hold, for example the power of a gift (`Unlock(Roads)`) or
/// the creatures of a tournament wave (`Gate(ArenaZombie, 3)`).
///
/// Each kind of field has a form: how the game divides the text into parts and which grammar each part has. Most forms
/// use the calls of `MAParser`, as the flow scripts do. The night card commands and the tournament wave calls have
/// their own grammar. The reader gives a `Script` with one line for each part, so that an editor shows and changes
/// a field as it does a flow script.
namespace moa::maparser
{

enum class StatementForm : uint8_t
{
	Statement,         ///< One `MAParser` statement: all of the text.
	RewardFunction,    ///< One `MAParser` statement. The game runs a text with no `(` as `Dialog(text)`.
	PowerList,         ///< `MAParser` statements, divided at `|`, `;` and line ends.
	StatementLines,    ///< One `MAParser` statement on each line.
	WaypointList,      ///< `MAParser` statements divided at `|` and line ends. Each statement gives a waypoint.
	NightCardCommands, ///< One night card command on each line: `Gift(name)`, `Unlock(Name=Value)`, ...
	TournamentWave,    ///< Tournament wave calls divided at `|` and line ends: `Gate(...)` and `Arena(...)`.
};

/// Return true if the form uses the calls of `MAParser`.
[[nodiscard]] bool UsesMaParser(StatementForm form);

/// One line of help about a form: how the game divides and reads the text.
[[nodiscard]] std::string_view Describe(StatementForm form);

/// A field of a game table that holds statements.
struct StatementField
{
	std::string_view table; ///< The name of the TextAsset of the table, for example `NGBusinessGift`.
	std::string_view key;   ///< The key of the field, for example `m_power`.
	StatementForm form = StatementForm::Statement;
	/// The key of the field that gives the type of a row, or empty if the field holds statements in all rows.
	std::string_view typeKey;
	/// The types of the rows whose field holds statements. Empty if `typeKey` is empty.
	std::span<const std::string_view> types;
	std::string_view nameKey;   ///< The key of the field that names a row.
	std::string_view secondKey; ///< A second key that names a row with the first one, or empty.
	bool runs = true;           ///< False if the game does not run the field.
	std::string_view when;      ///< When the game runs the field.

	/// Return true if the field holds statements in a row of this type.
	[[nodiscard]] bool HoldsStatements(std::string_view rowType) const;
};

/// The fields of the game tables that hold statements.
[[nodiscard]] std::span<const StatementField> StatementFields();

/// The names that the checks find in other tables. An empty set turns off the check of its names.
struct StatementNames
{
	std::set<std::string, std::less<>> gifts;      ///< The names of the gifts (`NGBusinessGift`).
	std::set<std::string, std::less<>> nightCards; ///< The names of the night cards (`MANightCardInfo`).
	std::set<std::string, std::less<>> creatures;  ///< The names of the creatures (`MACreatureInfo`).
	/// The ids and the shown names of the regions, in lower case.
	std::set<std::string, std::less<>> regions;
};

/// Read the parts of a field text in a form. Each part is a line of the script: its span is the part, and its end is
/// the character that ends the part. The script has no sections. The reader never fails: it keeps a diagnostic for
/// each part that the game cannot run.
[[nodiscard]] Script ParseTableStatement(std::string_view text, StatementForm form);

/// Add the diagnostics of the checks of a form: the `MAParser` functions and their arguments (if `functions` is not
/// null), the commands of the forms with their own grammar, and the names of other tables (if `names` is not null).
void ValidateTableStatement(Script& script, std::string_view text, StatementForm form, const FunctionTable* functions,
                            const StatementNames* names);

/// The commands of a form with its own grammar, for help and completion, or null for an `MAParser` form.
[[nodiscard]] const FunctionTable* FormCommands(StatementForm form);

/// Return a region id as the game compares it: in lower case, and `9` or `d9` as `district9`.
[[nodiscard]] std::string NormaliseRegionId(std::string_view id);

/// An argument of a call that names a region.
struct RegionArgument
{
	size_t line = 0;      ///< The line of the call.
	size_t call = 0;      ///< The index of the call in the line.
	size_t argument = 0;  ///< The index of the argument in the call.
	Span id;              ///< The span of the region id in the text.
	std::string function; ///< The name of the call, for example `UnlockRegion`.
	bool unlocks = false; ///< The call unlocks the region (`UnlockRegion`), or tries to (`Unlock`).
};

/// Find the arguments that name a region in the top-level calls of a script: the argument of `UnlockRegion` and
/// `Unlock`, and each reference `Region[id]` or `District[id]`.
[[nodiscard]] std::vector<RegionArgument> FindRegionArguments(const Script& script, std::string_view text);

} // namespace moa::maparser
