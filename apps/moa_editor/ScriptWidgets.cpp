/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "ScriptWidgets.h"

#include <cctype>

#include <algorithm>

#include <glm/vec2.hpp>

#include "ECS/Components/ScriptTargets.h"
#include "ECS/Components/Scripts.h"
#include "ECS/Registry.h"

namespace moa::editor
{

using ecs::components::ScriptFunctions;
using maparser::Severity;
using maparser::TokenKind;

[[nodiscard]] ImU32 TokenColour(TokenKind kind)
{
	switch (kind)
	{
	case TokenKind::Text:
		return IM_COL32(220, 220, 220, 255);
	case TokenKind::Comment:
		return IM_COL32(106, 153, 85, 255);
	case TokenKind::Ignored:
		return IM_COL32(128, 128, 128, 255);
	case TokenKind::SectionKeyword:
		return IM_COL32(197, 134, 192, 255);
	case TokenKind::SectionName:
		return IM_COL32(78, 201, 176, 255);
	case TokenKind::Brace:
		return IM_COL32(255, 215, 0, 255);
	case TokenKind::Function:
		return IM_COL32(220, 220, 170, 255);
	case TokenKind::Punctuation:
		return IM_COL32(180, 180, 180, 255);
	case TokenKind::String:
		return IM_COL32(206, 145, 120, 255);
	case TokenKind::Number:
		return IM_COL32(181, 206, 168, 255);
	case TokenKind::Keyword:
		return IM_COL32(86, 156, 214, 255);
	case TokenKind::Reference:
		return IM_COL32(78, 201, 176, 255);
	case TokenKind::ReferenceValue:
		return IM_COL32(156, 220, 254, 255);
	case TokenKind::Option:
		return IM_COL32(209, 154, 102, 255);
	}
	return IM_COL32_WHITE;
}

[[nodiscard]] ImU32 SeverityColour(Severity severity)
{
	return severity == Severity::Error ? IM_COL32(240, 80, 80, 255) : IM_COL32(230, 190, 60, 255);
}

[[nodiscard]] bool Contains(std::string_view text, std::string_view part)
{
	return std::ranges::search(text, part, [](char a, char b) {
		       return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
	       }).begin() != text.end();
}

/// Keep the centre of the last ImGui item as a target for input scripts.
void KeepTarget(ecs::components::ScriptTargets* targets, std::string name)
{
	if (targets != nullptr && ImGui::IsItemVisible())
	{
		const auto low = ImGui::GetItemRectMin();
		const auto high = ImGui::GetItemRectMax();
		targets->points.insert_or_assign(std::move(name), glm::vec2((low.x + high.x) * 0.5f, (low.y + high.y) * 0.5f));
	}
}

/// The text of a part of a line as the panel draws it: a tab gives spaces to the next tab stop.
[[nodiscard]] std::string Expand(std::string_view text, size_t& column)
{
	std::string result;
	for (const char c : text)
	{
		if (c == '\t')
		{
			const auto spaces = k_TabWidth - column % k_TabWidth;
			result.append(spaces, ' ');
			column += spaces;
		}
		else
		{
			result.push_back(c);
			// The second and later bytes of a UTF-8 character do not move the column.
			if ((static_cast<unsigned char>(c) & 0xC0u) != 0x80u)
			{
				++column;
			}
		}
	}
	return result;
}

/// The drawn x position of each byte of a line, relative to the start of its text, and one more for its end.
[[nodiscard]] std::vector<float> BytePositions(std::string_view text, maparser::Span line)
{
	std::vector<float> positions;
	positions.reserve(line.Size() + 1);
	size_t column = 0;
	float x = 0.0f;
	for (auto i = line.begin; i < line.end; ++i)
	{
		positions.push_back(x);
		const auto drawn = Expand(text.substr(i, 1), column);
		if (!drawn.empty() && (static_cast<unsigned char>(text[i]) & 0x80u) == 0u)
		{
			x += ImGui::CalcTextSize(drawn.c_str()).x;
		}
		else if ((static_cast<unsigned char>(text[i]) & 0xC0u) == 0xC0u)
		{
			// The start of a UTF-8 character: measure the whole character.
			auto end = i + 1;
			while (end < line.end && (static_cast<unsigned char>(text[end]) & 0xC0u) == 0x80u)
			{
				++end;
			}
			const std::string character(text.substr(i, end - i));
			x += ImGui::CalcTextSize(character.c_str()).x;
		}
	}
	positions.push_back(x);
	return positions;
}

void FunctionHelp(const maparser::FunctionTable& table, std::string_view name)
{
	const auto* function = table.Find(std::string(name));
	if (function == nullptr)
	{
		ImGui::TextColored(ImColor(SeverityColour(Severity::Error)), "'%s' is not a function of the game",
		                   std::string(name).c_str());
		return;
	}
	for (const auto& overload : function->overloads)
	{
		ImGui::TextUnformatted(maparser::Signature(*function, overload).c_str());
		for (const auto& parameter : overload.parameters)
		{
			ImGui::TextDisabled("    %s: %s", parameter.name.c_str(), std::string(maparser::ValueForm(parameter)).c_str());
		}
	}
	const bool waits = std::ranges::any_of(function->overloads, &maparser::Overload::Waits);
	ImGui::TextDisabled(waits ? "Returns a flag: the game runs the line in each frame until the result is true."
	                          : "Runs one time; the game then goes to the next line.");
}

[[nodiscard]] const ScriptFunctions* Functions(const ecs::Registry& registry)
{
	const auto* functions = registry.Context().find<ScriptFunctions>();
	return functions != nullptr && functions->table ? functions : nullptr;
}

/// The value of an argument for its field: the text with no spaces at the ends and no quotes around it.
[[nodiscard]] std::string FieldValue(std::string_view text, const maparser::Argument& argument)
{
	auto value = argument.value.In(text);
	if (argument.quoted && argument.nested.empty() && value.size() >= 2 && value.front() == '"' && value.back() == '"')
	{
		value = value.substr(1, value.size() - 2);
	}
	return std::string(value);
}

int CompletionCallback(ImGuiInputTextCallbackData* data)
{
	auto* completion = static_cast<Completion*>(data->UserData);
	completion->cursor = data->CursorPos;
	if (data->EventFlag != ImGuiInputTextFlags_CallbackCompletion || completion->table == nullptr)
	{
		return 0;
	}
	const std::string_view text(data->Buf, static_cast<size_t>(data->BufTextLen));
	const auto word = maparser::WordBefore(text, static_cast<size_t>(data->CursorPos));
	if (word.Empty())
	{
		return 0;
	}
	const auto matches = completion->table->StartingWith(word.In(text), 64);
	if (matches.empty())
	{
		return 0;
	}
	// One match gives its name and an open bracket; more matches give the part of the name that they all have.
	std::string insert = matches.front()->name;
	if (matches.size() == 1)
	{
		insert += "(";
	}
	else
	{
		for (const auto* match : matches)
		{
			size_t common = 0;
			while (common < insert.size() && common < match->name.size() &&
			       std::tolower(static_cast<unsigned char>(insert[common])) ==
			           std::tolower(static_cast<unsigned char>(match->name[common])))
			{
				++common;
			}
			insert.resize(common);
		}
		if (insert.size() < word.Size())
		{
			return 0;
		}
	}
	data->DeleteChars(static_cast<int>(word.begin), static_cast<int>(word.Size()));
	data->InsertChars(static_cast<int>(word.begin), insert.c_str());
	return 0;
}
void CompletionHint(const maparser::FunctionTable& table, std::string_view text, int cursor)
{
	const auto word = maparser::WordBefore(text, static_cast<size_t>(cursor));
	if (word.Empty())
	{
		return;
	}
	const auto matches = table.StartingWith(word.In(text), k_MaxCompletions);
	if (!matches.empty() && !(matches.size() == 1 && matches.front()->name == word.In(text)))
	{
		std::string names;
		for (const auto* match : matches)
		{
			names += (names.empty() ? "" : "  ") + match->name;
		}
		ImGui::TextDisabled("Tab: %s", names.c_str());
	}
}

} // namespace moa::editor
