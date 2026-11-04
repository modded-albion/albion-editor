/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/maparser/Script.h"

#include <algorithm>
#include <format>
#include <optional>

namespace moa::maparser
{

namespace
{
constexpr std::string_view k_ByteOrderMark = "\xEF\xBB\xBF";
constexpr std::string_view k_NoBreakSpace = "\xC2\xA0";

[[nodiscard]] bool IsSpace(char c)
{
	return c == ' ' || c == '\t' || c == '\v' || c == '\f';
}

[[nodiscard]] bool IsWordChar(char c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

[[nodiscard]] char Lower(char c)
{
	return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

/// The span with no white space at the two ends. The game removes the same characters (with `String.Trim`); the
/// no-break space and the byte order mark are the characters of this kind that the scripts can have.
[[nodiscard]] Span Trim(std::string_view text, Span span)
{
	auto begin = span.begin;
	auto end = span.end;
	while (begin < end)
	{
		if (IsSpace(text[begin]))
		{
			++begin;
		}
		else if (text.substr(begin, end - begin).starts_with(k_NoBreakSpace))
		{
			begin += k_NoBreakSpace.size();
		}
		else if (text.substr(begin, end - begin).starts_with(k_ByteOrderMark))
		{
			begin += k_ByteOrderMark.size();
		}
		else
		{
			break;
		}
	}
	while (end > begin)
	{
		if (IsSpace(text[end - 1]))
		{
			--end;
		}
		else if (text.substr(begin, end - begin).ends_with(k_NoBreakSpace))
		{
			end -= k_NoBreakSpace.size();
		}
		else
		{
			break;
		}
	}
	return {.begin = begin, .end = end};
}

[[nodiscard]] bool StartsWithNoCase(std::string_view text, std::string_view prefix)
{
	return text.size() >= prefix.size() &&
	       std::ranges::equal(text.substr(0, prefix.size()), prefix, [](char a, char b) { return Lower(a) == Lower(b); });
}

void AddDiagnostic(std::vector<Diagnostic>& diagnostics, Span span, size_t line, Severity severity, std::string message)
{
	diagnostics.push_back({.span = span, .line = line, .severity = severity, .message = std::move(message)});
}

/// Return the span of a call in an argument value of the form `Name(...)`, or no value.
[[nodiscard]] std::optional<Span> NestedCallSpan(std::string_view text, Span value)
{
	auto position = value.begin;
	// The value can start with a quote: the game removes it before it runs the call.
	while (position < value.end && text[position] == '"')
	{
		++position;
	}
	const auto nameBegin = position;
	while (position < value.end && IsWordChar(text[position]))
	{
		++position;
	}
	if (position == nameBegin || position >= value.end || text[position] != '(')
	{
		return std::nullopt;
	}
	auto end = value.end;
	while (end > position && text[end - 1] == '"')
	{
		--end;
	}
	if (end <= position || text[end - 1] != ')')
	{
		return std::nullopt;
	}
	return Span {.begin = nameBegin, .end = end};
}

/// Find the sections, as `MAParserManager` does when it runs one: the body starts at the first `{` line after the
/// header, and stops at the `}` line that closes it. Lines that start with `{` or `}` change the depth.
void FindSections(std::string_view text, Script& script)
{
	auto& lines = script.lines;
	size_t index = 0;
	while (index < lines.size())
	{
		if (lines[index].kind != LineKind::SectionHeader)
		{
			++index;
			continue;
		}
		const auto header = index;
		auto nameSpan = Trim(text, {.begin = lines[header].trimmed.begin + 7, .end = lines[header].trimmed.end});
		Section section {
		    .name = std::string(nameSpan.In(text)), .header = header, .open = header, .close = header, .complete = true};
		const auto sectionIndex = static_cast<int32_t>(script.sections.size());
		lines[header].section = sectionIndex;
		if (section.name.empty())
		{
			AddDiagnostic(script.diagnostics, lines[header].trimmed, header, Severity::Error, "the section has no name");
		}
		int depth = 0;
		bool opened = false;
		bool closed = false;
		size_t current = header + 1;
		for (; current < lines.size(); ++current)
		{
			auto& line = lines[current];
			line.section = sectionIndex;
			if (line.kind == LineKind::OpenBrace)
			{
				++depth;
				if (!opened)
				{
					opened = true;
					section.open = current;
				}
			}
			else if (line.kind == LineKind::CloseBrace)
			{
				--depth;
				if (depth == 0)
				{
					closed = true;
					section.close = current;
					break;
				}
			}
			else if (line.kind == LineKind::SectionHeader)
			{
				AddDiagnostic(script.diagnostics, line.trimmed, current, Severity::Error,
				              std::format("a section header in the body of the section '{}': the game skips this line and "
				                          "continues the body",
				                          section.name));
			}
			else if (line.kind == LineKind::Statement && !opened)
			{
				AddDiagnostic(script.diagnostics, line.trimmed, current, Severity::Warning,
				              "a statement before the '{' of the section: the game runs it as part of the body");
			}
		}
		if (!opened || !closed)
		{
			section.complete = false;
			section.close = lines.size() - 1;
			AddDiagnostic(script.diagnostics, lines[header].trimmed, header, Severity::Error,
			              opened ? std::format("the section '{}' has no '}}' that closes it", section.name)
			                     : std::format("the section '{}' has no '{{' line", section.name));
		}
		script.sections.push_back(std::move(section));
		index = current + 1;
	}
	// Two sections with one name: the game runs the first.
	for (size_t i = 0; i < script.sections.size(); ++i)
	{
		for (size_t j = 0; j < i; ++j)
		{
			if (script.sections[i].name == script.sections[j].name)
			{
				const auto& line = lines[script.sections[i].header];
				AddDiagnostic(script.diagnostics, line.trimmed, script.sections[i].header, Severity::Warning,
				              std::format("a second section '{}': the game runs only the first", script.sections[i].name));
				break;
			}
		}
	}
}

[[nodiscard]] bool IsNumber(std::string_view value)
{
	if (value.starts_with('-') || value.starts_with('+'))
	{
		value.remove_prefix(1);
	}
	if (value.empty())
	{
		return false;
	}
	bool digit = false;
	bool point = false;
	for (const char c : value)
	{
		if (c >= '0' && c <= '9')
		{
			digit = true;
		}
		else if (c == '.' && !point)
		{
			point = true;
		}
		else
		{
			return false;
		}
	}
	return digit;
}

class Painter
{
public:
	Painter(std::string_view text, Span line)
	    : _text(text)
	    , _line(line)
	    , _kinds(line.Size(), TokenKind::Text)
	{
	}

	void Paint(Span span, TokenKind kind)
	{
		const auto begin = std::max(span.begin, _line.begin);
		const auto end = std::min(span.end, _line.end);
		for (auto i = begin; i < end; ++i)
		{
			_kinds[i - _line.begin] = kind;
		}
	}

	void PaintCalls(const std::vector<Call>& calls)
	{
		for (const auto& call : calls)
		{
			Paint(call.name, TokenKind::Function);
			Paint(call.open, TokenKind::Punctuation);
			Paint(call.close, TokenKind::Punctuation);
			for (const auto& argument : call.arguments)
			{
				PaintArgument(argument);
				if (argument.span.end < _text.size() && _text[argument.span.end] == ',')
				{
					Paint({.begin = argument.span.end, .end = argument.span.end + 1}, TokenKind::Punctuation);
				}
			}
		}
	}

	[[nodiscard]] std::vector<Token> Tokens() const
	{
		std::vector<Token> tokens;
		for (size_t i = 0; i < _kinds.size(); ++i)
		{
			const auto position = _line.begin + i;
			if (tokens.empty() || tokens.back().kind != _kinds[i])
			{
				tokens.push_back({.span = {.begin = position, .end = position + 1}, .kind = _kinds[i]});
			}
			else
			{
				tokens.back().span.end = position + 1;
			}
		}
		return tokens;
	}

private:
	void PaintArgument(const Argument& argument)
	{
		if (!argument.nested.empty())
		{
			PaintCalls(argument.nested);
			PaintQuotes(argument.value);
			return;
		}
		const auto value = argument.value.In(_text);
		if (argument.quoted)
		{
			PaintQuotes(argument.value);
			return;
		}
		if (IsNumber(value) || value.ends_with("am") || value.ends_with("pm"))
		{
			if (IsNumber(value) || IsNumber(value.substr(0, value.size() - 2)))
			{
				Paint(argument.value, TokenKind::Number);
				return;
			}
		}
		if (StartsWithNoCase(value, "true") && value.size() == 4)
		{
			Paint(argument.value, TokenKind::Keyword);
			return;
		}
		if (StartsWithNoCase(value, "false") && value.size() == 5)
		{
			Paint(argument.value, TokenKind::Keyword);
			return;
		}
		const auto bracket = value.find_first_of("[{");
		if (bracket != std::string_view::npos && bracket > 0 &&
		    std::ranges::all_of(value.substr(0, bracket), [](char c) { return IsWordChar(c); }))
		{
			Paint({.begin = argument.value.begin, .end = argument.value.begin + bracket}, TokenKind::Reference);
			Paint({.begin = argument.value.begin + bracket, .end = argument.value.end}, TokenKind::ReferenceValue);
			return;
		}
		const auto colon = value.find(':');
		if (colon != std::string_view::npos && colon > 0 &&
		    std::ranges::all_of(value.substr(0, colon), [](char c) { return IsWordChar(c); }))
		{
			Paint(argument.value, TokenKind::Option);
		}
	}

	/// Paint each quoted part of a span as a string.
	void PaintQuotes(Span span)
	{
		std::optional<size_t> open;
		for (auto i = span.begin; i < span.end; ++i)
		{
			if (_text[i] != '"')
			{
				continue;
			}
			if (open)
			{
				Paint({.begin = *open, .end = i + 1}, TokenKind::String);
				open.reset();
			}
			else
			{
				open = i;
			}
		}
		if (open)
		{
			Paint({.begin = *open, .end = span.end}, TokenKind::String);
		}
	}

	std::string_view _text;
	Span _line;
	std::vector<TokenKind> _kinds;
};

} // namespace

Span TrimSpan(std::string_view text, Span span)
{
	return Trim(text, span);
}

void PaintLine(std::string_view text, Line& line)
{
	Painter painter(text, line.span);
	switch (line.kind)
	{
	case LineKind::Blank:
	case LineKind::Text:
		break;
	case LineKind::Comment:
		painter.Paint(line.trimmed, TokenKind::Comment);
		break;
	case LineKind::SectionHeader:
		painter.Paint({.begin = line.trimmed.begin, .end = line.trimmed.begin + 7}, TokenKind::SectionKeyword);
		painter.Paint({.begin = line.trimmed.begin + 7, .end = line.trimmed.end}, TokenKind::SectionName);
		break;
	case LineKind::OpenBrace:
	case LineKind::CloseBrace:
		painter.Paint({.begin = line.trimmed.begin + 1, .end = line.trimmed.end}, TokenKind::Ignored);
		painter.Paint({.begin = line.trimmed.begin, .end = line.trimmed.begin + 1}, TokenKind::Brace);
		break;
	case LineKind::Statement:
	{
		const auto lastEnd =
		    line.calls.empty() ? line.trimmed.begin : std::max(line.calls.back().close.end, line.calls.back().open.end);
		painter.Paint({.begin = lastEnd, .end = line.trimmed.end}, TokenKind::Ignored);
		painter.PaintCalls(line.calls);
		break;
	}
	}
	line.tokens = painter.Tokens();
}

size_t Call::CountedArguments() const
{
	return static_cast<size_t>(std::ranges::count_if(arguments, &Argument::counted));
}

size_t Script::LineAt(size_t position) const
{
	const auto it = std::ranges::upper_bound(lines, position, {}, [](const Line& line) { return line.span.begin; });
	return it == lines.begin() ? 0 : static_cast<size_t>(std::distance(lines.begin(), it) - 1);
}

int32_t Script::FindSection(std::string_view name) const
{
	const auto it = std::ranges::find(sections, name, &Section::name);
	return it == sections.end() ? -1 : static_cast<int32_t>(std::distance(sections.begin(), it));
}

std::vector<Call> ParseStatement(std::string_view text, Span statement, size_t line, std::vector<Diagnostic>& diagnostics)
{
	std::vector<Call> calls;
	std::optional<size_t> call;            // The call that is open at depth 1.
	size_t segmentBegin = statement.begin; // The start of the text that the buffer of the game holds.
	std::string buffer;
	bool quoted = false;
	bool segmentQuoted = false;
	int depth = 0;

	const auto addArgument = [&](size_t end) {
		Argument argument {
		    .span = {.begin = segmentBegin, .end = end},
		    .value = Trim(text, {.begin = segmentBegin, .end = end}),
		    .text = buffer,
		    .quoted = segmentQuoted,
		    .counted = !buffer.empty(),
		    .nested = {},
		};
		if (const auto nested = NestedCallSpan(text, argument.value))
		{
			argument.nested = ParseStatement(text, *nested, line, diagnostics);
		}
		calls[*call].arguments.push_back(std::move(argument));
	};

	for (auto position = statement.begin; position < statement.end; ++position)
	{
		const char c = text[position];
		if (c == '"')
		{
			quoted = !quoted;
			segmentQuoted = true;
			continue;
		}
		if (!quoted && (c == '(' || c == '['))
		{
			++depth;
			if (depth == 1)
			{
				const auto name = Trim(text, {.begin = segmentBegin, .end = position});
				calls.push_back({.span = {.begin = name.begin, .end = statement.end},
				                 .name = name,
				                 .open = {.begin = position, .end = position + 1},
				                 .close = {},
				                 .nameText = std::string(name.In(text)),
				                 .arguments = {}});
				call = calls.size() - 1;
				if (name.Empty())
				{
					AddDiagnostic(diagnostics, {.begin = position, .end = position + 1}, line, Severity::Error,
					              "a bracket with no function name");
				}
				buffer.clear();
				segmentBegin = position + 1;
				segmentQuoted = false;
				continue;
			}
		}
		else if (!quoted && (c == ')' || c == ']'))
		{
			--depth;
			if (depth <= 0)
			{
				if (call)
				{
					// An empty pair of brackets gives no argument.
					if (position > segmentBegin || !calls[*call].arguments.empty())
					{
						addArgument(position);
					}
					calls[*call].close = {.begin = position, .end = position + 1};
					calls[*call].span.end = position + 1;
				}
				call.reset();
				buffer.clear();
				segmentBegin = position + 1;
				segmentQuoted = false;
				continue;
			}
		}
		else if (!quoted && c == ',' && depth < 2)
		{
			if (!call)
			{
				if (!buffer.empty())
				{
					AddDiagnostic(diagnostics, Trim(text, {.begin = segmentBegin, .end = position}), line, Severity::Error,
					              std::format("no function name for the argument '{}'", buffer));
				}
			}
			else
			{
				addArgument(position);
			}
			buffer.clear();
			segmentBegin = position + 1;
			segmentQuoted = false;
			continue;
		}
		buffer.push_back(c);
	}
	if (depth != 0)
	{
		AddDiagnostic(diagnostics, statement, line, Severity::Error,
		              depth > 0 ? "an open bracket has no close bracket" : "a close bracket has no open bracket");
		if (call)
		{
			addArgument(statement.end);
		}
	}
	else if (quoted)
	{
		AddDiagnostic(diagnostics, statement, line, Severity::Error, "a quote has no closing quote");
	}
	return calls;
}

Script ParseScript(std::string_view text)
{
	Script script;
	size_t position = 0;
	while (true)
	{
		const auto end = text.find_first_of("\r\n", position);
		Line line;
		line.span = {.begin = position, .end = end == std::string_view::npos ? text.size() : end};
		if (end == std::string_view::npos)
		{
			line.end = {.begin = text.size(), .end = text.size()};
		}
		else
		{
			const auto size = (text[end] == '\r' && end + 1 < text.size() && text[end + 1] == '\n') ? 2 : 1;
			line.end = {.begin = end, .end = end + size};
		}
		line.trimmed = Trim(text, line.span);
		script.lines.push_back(std::move(line));
		if (end == std::string_view::npos)
		{
			break;
		}
		position = script.lines.back().end.end;
	}

	for (size_t index = 0; index < script.lines.size(); ++index)
	{
		auto& line = script.lines[index];
		const auto content = line.trimmed.In(text);
		if (content.empty())
		{
			line.kind = LineKind::Blank;
		}
		else if (content.starts_with("//"))
		{
			line.kind = LineKind::Comment;
		}
		else if (StartsWithNoCase(content, "section"))
		{
			line.kind = LineKind::SectionHeader;
		}
		else if (content.starts_with('{'))
		{
			line.kind = LineKind::OpenBrace;
		}
		else if (content.starts_with('}'))
		{
			line.kind = LineKind::CloseBrace;
		}
		else
		{
			line.kind = LineKind::Statement;
		}
		if ((line.kind == LineKind::OpenBrace || line.kind == LineKind::CloseBrace) && content.size() > 1 &&
		    !Trim(text, {.begin = line.trimmed.begin + 1, .end = line.trimmed.end}).In(text).starts_with("//"))
		{
			AddDiagnostic(script.diagnostics, {.begin = line.trimmed.begin + 1, .end = line.trimmed.end}, index,
			              Severity::Warning, "the game does not read the text after a brace");
		}
	}

	// A text with no section is not a script: the scripts show some such texts (letters) as they are.
	if (std::ranges::none_of(script.lines, [](const Line& line) { return line.kind == LineKind::SectionHeader; }))
	{
		for (auto& line : script.lines)
		{
			if (line.kind != LineKind::Blank)
			{
				line.kind = LineKind::Text;
			}
		}
		script.diagnostics.clear();
	}
	FindSections(text, script);

	for (size_t index = 0; index < script.lines.size(); ++index)
	{
		auto& line = script.lines[index];
		if (line.kind != LineKind::Statement)
		{
			continue;
		}
		line.calls = ParseStatement(text, line.trimmed, index, script.diagnostics);
		if (line.section < 0)
		{
			AddDiagnostic(script.diagnostics, line.trimmed, index, Severity::Warning,
			              "a statement outside a section: the game does not run it");
		}
		const auto content = line.trimmed.In(text);
		if (content.find_first_of("{}") != std::string_view::npos)
		{
			AddDiagnostic(script.diagnostics, line.trimmed, index, Severity::Warning,
			              "a brace in a statement: the game counts it when it skips a block of 'Where' or 'Else'");
		}
		// The game finds the word `else` in a line when it skips a block, so a line `Else` with no brackets works.
		if (line.calls.empty() && !content.empty() && !StartsWithNoCase(content, "else"))
		{
			AddDiagnostic(script.diagnostics, line.trimmed, index, Severity::Warning,
			              "a statement with no call: the game does nothing on this line");
		}
	}

	for (auto& line : script.lines)
	{
		PaintLine(text, line);
	}
	std::ranges::stable_sort(script.diagnostics, {}, &Diagnostic::line);
	return script;
}

Span WordBefore(std::string_view text, size_t position)
{
	position = std::min(position, text.size());
	auto begin = position;
	while (begin > 0 && IsWordChar(text[begin - 1]))
	{
		--begin;
	}
	return {.begin = begin, .end = position};
}

} // namespace moa::maparser
