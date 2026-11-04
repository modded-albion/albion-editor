/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <string>
#include <string_view>
#include <vector>

/// Read the flow scripts of the game: the text that `MAParserManager` runs, for example `RegionUnlockScripts`.
///
/// A script is a list of sections. Each section has a name and a body in braces. Each line of the body is one
/// statement: one or more calls of the static functions of the managed class `MAParser`. The reader keeps the byte
/// span of each part in the original text, so that an edit can change only the bytes of the part that it changes.
/// The reader never fails: it keeps a diagnostic for each part that the game cannot run.
namespace moa::maparser
{

/// A range of bytes in the text of a script: [begin, end).
struct Span
{
	size_t begin = 0;
	size_t end = 0;

	[[nodiscard]] size_t Size() const { return end - begin; }
	[[nodiscard]] bool Empty() const { return end <= begin; }
	[[nodiscard]] bool Contains(size_t position) const { return position >= begin && position < end; }
	[[nodiscard]] std::string_view In(std::string_view text) const { return text.substr(begin, end - begin); }

	bool operator==(const Span&) const = default;
};

struct Call;

/// One argument of a call: the text between an open bracket or a comma and the next comma or close bracket.
struct Argument
{
	Span span;  ///< All of the text of the argument, with its spaces.
	Span value; ///< The text with no spaces at the two ends. It includes the quotes of a quoted value.
	/// The value that the game gives to the function: the text with the quotes removed and the spaces kept.
	std::string text;
	bool quoted = false; ///< The argument has a quoted part.
	/// False if the game drops the argument: the game drops an argument that has no characters after it removes the
	/// quotes (for example `""`). An argument of only spaces stays.
	bool counted = true;
	/// The call in the argument, if the argument has the form `Name(...)`. The game keeps such an argument as text,
	/// and a function such as `Check` or `Where` runs it later. Zero or one item.
	std::vector<Call> nested;
};

/// One call of a function: `Name(argument, argument)`. Square brackets work as parentheses at the top level.
struct Call
{
	Span span;  ///< From the first character of the name to the close bracket.
	Span name;  ///< The name, with no spaces.
	Span open;  ///< The open bracket.
	Span close; ///< The close bracket. Empty if the call has no close bracket.
	std::string nameText;
	std::vector<Argument> arguments; ///< All the arguments, also the arguments that the game drops.

	/// The number of arguments that the game gives to the function.
	[[nodiscard]] size_t CountedArguments() const;
};

enum class LineKind : uint8_t
{
	Blank,
	Comment,       ///< A line that starts with `//`.
	SectionHeader, ///< A line that starts with `section` (in any case).
	OpenBrace,     ///< A line that starts with `{`.
	CloseBrace,    ///< A line that starts with `}`.
	Statement,     ///< A line of calls.
	Text,          ///< A line of a text with no sections, for example a letter that a script shows. It has no calls.
};

/// The kind of each part of a line, for colours in the editor.
enum class TokenKind : uint8_t
{
	Text,           ///< Text that has no other kind.
	Comment,        ///< A comment line.
	Ignored,        ///< Text that the game does not use, for example text after the last call of a line.
	SectionKeyword, ///< The word `section`.
	SectionName,    ///< The name of a section.
	Brace,          ///< `{` or `}`.
	Function,       ///< The name of a call.
	Punctuation,    ///< Brackets and commas of a call.
	String,         ///< A quoted value, with its quotes.
	Number,         ///< A number value.
	Keyword,        ///< `true` or `false`.
	Reference,      ///< The prefix of a reference to a game object, for example `Building` in `Building[Mill]`.
	ReferenceValue, ///< The text in the brackets of a reference.
	Option,         ///< A value of the form `Name:Value`, for example `Popup:TopLeft`.
};

/// A run of bytes of one kind.
struct Token
{
	Span span;
	TokenKind kind = TokenKind::Text;
};

/// One line of the script, without its line end.
struct Line
{
	Span span;    ///< The line without its line end.
	Span trimmed; ///< The line with no spaces at the two ends.
	Span end;     ///< The line end: CR LF, CR, LF, or nothing at the end of the text.
	LineKind kind = LineKind::Blank;
	/// The index of the section that the line is part of (its header, braces and body), or -1.
	int32_t section = -1;
	std::vector<Call> calls; ///< The calls of a statement line.
	std::vector<Token> tokens;
};

/// A section: `section Name`, then `{`, the statements and `}`.
struct Section
{
	std::string name;
	size_t header = 0;    ///< The index of the header line.
	size_t open = 0;      ///< The index of the `{` line, or the header line if the section has no `{`.
	size_t close = 0;     ///< The index of the last `}` line, or the last line of the text if it has none.
	bool complete = true; ///< The section has a `{` line and its last `}` line.
};

enum class Severity : uint8_t
{
	Error,   ///< The game cannot run the part.
	Warning, ///< The game runs the part, but probably not as the author wants.
};

struct Diagnostic
{
	Span span;
	size_t line = 0;
	Severity severity = Severity::Error;
	std::string message;
};

/// The parts of a script and the problems that the reader found.
struct Script
{
	std::vector<Line> lines;
	std::vector<Section> sections;
	std::vector<Diagnostic> diagnostics;

	/// The index of the line that holds a byte position. A position at a line end gives that line.
	[[nodiscard]] size_t LineAt(size_t position) const;
	/// The index of the first section with this name, or -1.
	[[nodiscard]] int32_t FindSection(std::string_view name) const;
};

/// Read the parts of a statement as the game does. The game removes the quotes and keeps all other characters; a
/// comma splits the arguments only outside quotes and outside nested brackets. The statement is the span `statement`
/// of `text`, and all spans are positions in `text`. Problems go to `diagnostics` with the line index `line`.
[[nodiscard]] std::vector<Call> ParseStatement(std::string_view text, Span statement, size_t line,
                                               std::vector<Diagnostic>& diagnostics);

/// Return the span with no white space at the two ends, as the game trims a text (`String.Trim`).
[[nodiscard]] Span TrimSpan(std::string_view text, Span span);

/// Give a line its tokens (the kind of each part, for colours) from its kind and its calls.
void PaintLine(std::string_view text, Line& line);

/// Read a script. The text is UTF-8, with or without a byte order mark.
[[nodiscard]] Script ParseScript(std::string_view text);

/// Return the word of a function name that ends at a byte position, for completion: the letters, digits and
/// underscores before the position. Empty if the position is not after such a word.
[[nodiscard]] Span WordBefore(std::string_view text, size_t position);

} // namespace moa::maparser
