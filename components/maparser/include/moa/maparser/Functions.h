/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstdint>

#include <string>
#include <string_view>
#include <vector>

#include <moa/common/Result.h>

#include "Script.h"

namespace moa::maparser
{

/// The kind of value that a parameter takes, from its managed type.
enum class ValueKind : uint8_t
{
	Text,      ///< `System.String`: any text. A function such as `Where` runs the text as a call.
	Integer,   ///< `System.Int32`.
	Number,    ///< `System.Single`.
	Flag,      ///< `System.Boolean`: `true` or `false`.
	Position,  ///< `UnityEngine.Vector3`: `Pos[x;y;z]` or `Pos[x;z]`.
	Rotation,  ///< `UnityEngine.Quaternion`: `Rot[x;y;z]` or `Rot[y]`.
	Reference, ///< An object of the game, by a name or an id in brackets, for example `Building[Mill]`.
};

struct Parameter
{
	std::string name;
	std::string type; ///< The managed type, for example `System.Single` or `MABuilding`.
	ValueKind kind = ValueKind::Text;
};

/// One method of `MAParser` with one list of parameters.
struct Overload
{
	std::string returns; ///< The managed return type.
	std::vector<Parameter> parameters;

	/// A function that returns a flag waits: the game runs the line again in each frame until the result is true.
	[[nodiscard]] bool Waits() const { return returns == "System.Boolean"; }
};

/// A function that a script can call: all the methods of `MAParser` with one name.
struct Function
{
	std::string name;
	std::vector<Overload> overloads;
};

/// The functions of one game build.
struct FunctionTable
{
	std::string build;               ///< The build guid of the dump that the table comes from.
	std::vector<Function> functions; ///< In the order of their names.

	/// The function with this name, or null. The game finds the name with case.
	[[nodiscard]] const Function* Find(std::string_view name) const;
	/// The functions whose names start with a text (in any case), for completion.
	[[nodiscard]] std::vector<const Function*> StartingWith(std::string_view prefix, size_t limit) const;
};

/// Read a function table: the JSON that `tools/maparser/make_function_table.py` writes.
[[nodiscard]] Result<FunctionTable> ParseFunctionTable(std::string_view json);

/// The JSON of the function table that the editor has in its program: the methods of `MAParser` in the game build
/// that the table names.
[[nodiscard]] std::string_view BuiltInFunctionTable();

/// The usual form of a value of a managed type, for the help of the editor. For example `Building[Mill]`.
[[nodiscard]] std::string_view ValueForm(const Parameter& parameter);

/// One line of help for an overload: `Name(type name, type name) -> type`.
[[nodiscard]] std::string Signature(const Function& function, const Overload& overload);

/// Return the overload that the arguments of a call fit best, or null. The best overload has the number of
/// parameters that the call has arguments, and the most values of the correct kind.
[[nodiscard]] const Overload* BestOverload(const Function& function, const Call& call);

/// Return true if a value fits the kind of a parameter. A value of text fits all kinds that the game can convert
/// from a name or from memory, so only a clear number, flag or position mismatch gives false.
[[nodiscard]] bool Fits(ValueKind kind, std::string_view value);

/// Add a diagnostic for each call to a function that the table does not have, and for each call whose arguments fit
/// no overload. The diagnostics of the script stay.
void Validate(Script& script, const FunctionTable& table);

} // namespace moa::maparser
