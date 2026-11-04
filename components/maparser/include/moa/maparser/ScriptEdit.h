/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>

#include <span>
#include <string>
#include <string_view>

#include <moa/common/Result.h>

#include "Script.h"

/// Write a changed script. An edit replaces one span of the original text, so all the other bytes (the line ends,
/// the spaces, the comments) stay as the game has them.
namespace moa::maparser
{

/// Replace the bytes of a span with a text.
struct TextEdit
{
	Span span;
	std::string text;
};

/// Apply edits to a text. The spans must be in the text and must not overlap. With no edits, the result is the
/// text.
[[nodiscard]] Result<std::string> ApplyEdits(std::string_view text, std::span<const TextEdit> edits);

/// Return the text of an argument value as a script holds it. A value with a comma, a bracket or spaces at its ends
/// gets quotes, because the game splits or trims it otherwise. A value with a quote is an error: the language has
/// no escape for a quote.
[[nodiscard]] Result<std::string> ArgumentText(std::string_view value, bool quoted);

/// Make the edit that sets the value of an argument. The spaces around the value stay. A quoted value stays quoted.
[[nodiscard]] Result<TextEdit> SetArgument(const Argument& argument, std::string_view value);

/// Make the edit that sets the text of a line, without its line end. The new text must not have a line end.
[[nodiscard]] Result<TextEdit> SetLine(const Line& line, std::string_view text);

} // namespace moa::maparser
