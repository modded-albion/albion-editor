/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/maparser/ScriptEdit.h"

#include <algorithm>
#include <vector>

namespace moa::maparser
{

Result<std::string> ApplyEdits(std::string_view text, std::span<const TextEdit> edits)
{
	std::vector<const TextEdit*> sorted;
	sorted.reserve(edits.size());
	for (const auto& edit : edits)
	{
		if (edit.span.begin > edit.span.end || edit.span.end > text.size())
		{
			return MakeError("an edit at {} to {} is not in the text of {} bytes", edit.span.begin, edit.span.end, text.size());
		}
		sorted.push_back(&edit);
	}
	std::ranges::stable_sort(sorted, {}, [](const TextEdit* edit) { return edit->span.begin; });
	std::string result;
	result.reserve(text.size());
	size_t position = 0;
	for (const auto* edit : sorted)
	{
		if (edit->span.begin < position)
		{
			return MakeError("two edits change the bytes at {}", edit->span.begin);
		}
		result.append(text.substr(position, edit->span.begin - position));
		result.append(edit->text);
		position = edit->span.end;
	}
	result.append(text.substr(position));
	return result;
}

Result<std::string> ArgumentText(std::string_view value, bool quoted)
{
	if (value.find('"') != std::string_view::npos)
	{
		return MakeError("a value cannot have a quote: the script language has no escape for it");
	}
	if (value.find_first_of("\r\n") != std::string_view::npos)
	{
		return MakeError("a value cannot have a line end: each line of a script is one statement");
	}
	const bool spaces =
	    !value.empty() && (value.front() == ' ' || value.front() == '\t' || value.back() == ' ' || value.back() == '\t');
	if (quoted || spaces || value.find_first_of(",()[]") != std::string_view::npos)
	{
		// A value with brackets is a reference or a call only if it is not quoted, so keep such a value as it is.
		const bool reference = !quoted && !spaces && value.find(',') == std::string_view::npos &&
		                       value.find_first_of("([") != std::string_view::npos &&
		                       (value.back() == ')' || value.back() == ']');
		if (!reference)
		{
			return "\"" + std::string(value) + "\"";
		}
	}
	return std::string(value);
}

Result<TextEdit> SetArgument(const Argument& argument, std::string_view value)
{
	auto text = ArgumentText(value, argument.quoted && argument.nested.empty());
	if (!text)
	{
		return text.GetError();
	}
	// An argument that is empty (for example the last of `Message(a, b, )`) gets a space before the value.
	if (argument.value.Empty() && argument.span.Size() == 0 && !text->empty())
	{
		return TextEdit {.span = argument.span, .text = " " + *text};
	}
	if (argument.value.Empty())
	{
		return TextEdit {.span = {.begin = argument.span.end, .end = argument.span.end}, .text = std::move(*text)};
	}
	return TextEdit {.span = argument.value, .text = std::move(*text)};
}

Result<TextEdit> SetLine(const Line& line, std::string_view text)
{
	if (text.find_first_of("\r\n") != std::string_view::npos)
	{
		return MakeError("the text of one line cannot have a line end");
	}
	return TextEdit {.span = line.span, .text = std::string(text)};
}

} // namespace moa::maparser
