/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>

#include <string>
#include <string_view>
#include <vector>

#include <imgui.h>
#include <moa/maparser/Functions.h>
#include <moa/maparser/Script.h>

namespace moa::ecs
{
class Registry;
namespace components
{
struct ScriptFunctions;
struct ScriptTargets;
} // namespace components
} // namespace moa::ecs

/// The parts of the panels that show statements: the colours, the help of a function, the completion of a function
/// name, and the targets of the input scripts.
namespace moa::editor
{

constexpr size_t k_TabWidth = 4;
constexpr size_t k_MaxCompletions = 8;
constexpr float k_GutterCharacters = 6.0f;

[[nodiscard]] ImU32 TokenColour(maparser::TokenKind kind);
[[nodiscard]] ImU32 SeverityColour(maparser::Severity severity);

/// Return true if a text has a part, with no attention to case.
[[nodiscard]] bool Contains(std::string_view text, std::string_view part);

/// Keep the centre of the last ImGui item as a target for input scripts.
void KeepTarget(ecs::components::ScriptTargets* targets, std::string name);

/// The text of a part of a line as the panel draws it: a tab gives spaces to the next tab stop.
[[nodiscard]] std::string Expand(std::string_view text, size_t& column);

/// The drawn x position of each byte of a line, relative to the start of its text, and one more for its end.
[[nodiscard]] std::vector<float> BytePositions(std::string_view text, maparser::Span line);

/// Show the overloads, the parameters and the value forms of a function of a table.
void FunctionHelp(const maparser::FunctionTable& table, std::string_view name);

/// The function table of the registry context, or null.
[[nodiscard]] const ecs::components::ScriptFunctions* Functions(const ecs::Registry& registry);

/// The value of an argument for its field: the text with no spaces at the ends and no quotes around it.
[[nodiscard]] std::string FieldValue(std::string_view text, const maparser::Argument& argument);

/// The data of the completion callback of a line editor.
struct Completion
{
	const maparser::FunctionTable* table = nullptr;
	int cursor = 0;
};

/// The callback of a line editor: Tab completes the function name before the cursor.
int CompletionCallback(ImGuiInputTextCallbackData* data);

/// Show the names of the functions that start with the word before the cursor of a line editor.
void CompletionHint(const maparser::FunctionTable& table, std::string_view text, int cursor);

} // namespace moa::editor
