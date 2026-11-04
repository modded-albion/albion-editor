/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/gamestate/JsonText.h"

#include <cassert>
#include <charconv>
#include <cmath>
#include <cstdlib>

#include <algorithm>
#include <array>
#include <format>
#include <system_error>

namespace moa::gamestate::json
{

namespace
{
// A limit on the depth of nested values, so that a bad text cannot use all of the stack.
constexpr int k_MaxDepth = 512;

[[nodiscard]] bool IsSpace(char c)
{
	return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

[[nodiscard]] bool IsDigit(char c)
{
	return c >= '0' && c <= '9';
}

void AppendUtf8(std::string& out, uint32_t code)
{
	if (code < 0x80)
	{
		out += static_cast<char>(code);
	}
	else if (code < 0x800)
	{
		out += static_cast<char>(0xC0 | (code >> 6));
		out += static_cast<char>(0x80 | (code & 0x3F));
	}
	else if (code < 0x10000)
	{
		out += static_cast<char>(0xE0 | (code >> 12));
		out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
		out += static_cast<char>(0x80 | (code & 0x3F));
	}
	else
	{
		out += static_cast<char>(0xF0 | (code >> 18));
		out += static_cast<char>(0x80 | ((code >> 12) & 0x3F));
		out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
		out += static_cast<char>(0x80 | (code & 0x3F));
	}
}

[[nodiscard]] std::optional<uint32_t> ReadHex4(std::string_view text, size_t position)
{
	if (position + 4 > text.size())
	{
		return std::nullopt;
	}
	uint32_t code = 0;
	const auto* first = text.data() + position;
	const auto [last, error] = std::from_chars(first, first + 4, code, 16);
	if (error != std::errc {} || last != first + 4)
	{
		return std::nullopt;
	}
	return code;
}

/// Decode the string that starts with the quote at `position`. Set `end` to the position after the closing quote.
[[nodiscard]] std::optional<std::string> DecodeString(std::string_view text, size_t position, size_t& end)
{
	if (position >= text.size() || text[position] != '"')
	{
		return std::nullopt;
	}
	std::string out;
	size_t i = position + 1;
	while (i < text.size())
	{
		const auto c = text[i];
		if (c == '"')
		{
			end = i + 1;
			return out;
		}
		if (static_cast<unsigned char>(c) < 0x20)
		{
			return std::nullopt;
		}
		if (c != '\\')
		{
			out += c;
			++i;
			continue;
		}
		if (i + 1 >= text.size())
		{
			return std::nullopt;
		}
		const auto escape = text[i + 1];
		i += 2;
		switch (escape)
		{
		case '"':
		case '\\':
		case '/':
			out += escape;
			break;
		case 'b':
			out += '\b';
			break;
		case 'f':
			out += '\f';
			break;
		case 'n':
			out += '\n';
			break;
		case 'r':
			out += '\r';
			break;
		case 't':
			out += '\t';
			break;
		case 'u':
		{
			auto code = ReadHex4(text, i);
			if (!code)
			{
				return std::nullopt;
			}
			i += 4;
			// A pair of surrogates gives one character above the basic plane.
			if (*code >= 0xD800 && *code < 0xDC00 && i + 1 < text.size() && text[i] == '\\' && text[i + 1] == 'u')
			{
				const auto low = ReadHex4(text, i + 2);
				if (low && *low >= 0xDC00 && *low < 0xE000)
				{
					code = 0x10000 + ((*code - 0xD800) << 10) + (*low - 0xDC00);
					i += 6;
				}
			}
			AppendUtf8(out, *code);
			break;
		}
		default:
			return std::nullopt;
		}
	}
	return std::nullopt;
}

class Parser
{
public:
	explicit Parser(std::string_view text)
	    : _text(text)
	{
	}

	Result<Value> ParseDocument()
	{
		auto value = ParseValue(0);
		if (!value)
		{
			return value;
		}
		SkipSpace();
		if (_position != _text.size())
		{
			return Fail("text after the end of the JSON value");
		}
		return value;
	}

private:
	[[nodiscard]] Error Fail(std::string_view what) const
	{
		return MakeError("the JSON text is not valid at byte {}: {}", _position, what);
	}

	void SkipSpace()
	{
		while (_position < _text.size() && IsSpace(_text[_position]))
		{
			++_position;
		}
	}

	bool ReadWord(std::string_view word)
	{
		if (_text.substr(_position, word.size()) != word)
		{
			return false;
		}
		_position += word.size();
		return true;
	}

	Result<Value> ParseValue(int depth)
	{
		if (depth > k_MaxDepth)
		{
			return Fail("the values are nested too deeply");
		}
		SkipSpace();
		if (_position >= _text.size())
		{
			return Fail("the text stops before a value");
		}
		Value value;
		value.begin = _position;
		const auto c = _text[_position];
		if (c == '{')
		{
			if (auto result = ParseObject(value, depth); !result)
			{
				return result.GetError();
			}
		}
		else if (c == '[')
		{
			if (auto result = ParseArray(value, depth); !result)
			{
				return result.GetError();
			}
		}
		else if (c == '"')
		{
			size_t end = 0;
			if (!DecodeString(_text, _position, end))
			{
				return Fail("a string is not valid");
			}
			value.kind = Kind::String;
			_position = end;
		}
		else if (c == '-' || IsDigit(c))
		{
			if (!ReadNumber())
			{
				return Fail("a number is not valid");
			}
			value.kind = Kind::Number;
		}
		else if (ReadWord("true"))
		{
			value.kind = Kind::True;
		}
		else if (ReadWord("false"))
		{
			value.kind = Kind::False;
		}
		else if (ReadWord("null"))
		{
			value.kind = Kind::Null;
		}
		else
		{
			return Fail("an unknown value");
		}
		value.end = _position;
		return value;
	}

	/// Read a number with the grammar of JSON: -?(0|[1-9][0-9]*)(.[0-9]+)?([eE][+-]?[0-9]+)?
	bool ReadNumber()
	{
		auto i = _position;
		const auto digits = [&]() {
			const auto start = i;
			while (i < _text.size() && IsDigit(_text[i]))
			{
				++i;
			}
			return i - start;
		};
		if (i < _text.size() && _text[i] == '-')
		{
			++i;
		}
		if (i < _text.size() && _text[i] == '0')
		{
			++i;
		}
		else if (digits() == 0)
		{
			return false;
		}
		if (i < _text.size() && _text[i] == '.')
		{
			++i;
			if (digits() == 0)
			{
				return false;
			}
		}
		if (i < _text.size() && (_text[i] == 'e' || _text[i] == 'E'))
		{
			++i;
			if (i < _text.size() && (_text[i] == '+' || _text[i] == '-'))
			{
				++i;
			}
			if (digits() == 0)
			{
				return false;
			}
		}
		_position = i;
		return true;
	}

	Result<void> ParseObject(Value& value, int depth)
	{
		value.kind = Kind::Object;
		++_position;
		SkipSpace();
		if (_position < _text.size() && _text[_position] == '}')
		{
			++_position;
			return {};
		}
		while (true)
		{
			SkipSpace();
			size_t end = 0;
			auto key = DecodeString(_text, _position, end);
			if (!key)
			{
				return Fail("an object key is not a valid string");
			}
			_position = end;
			SkipSpace();
			if (_position >= _text.size() || _text[_position] != ':')
			{
				return Fail("a colon is necessary after an object key");
			}
			++_position;
			auto item = ParseValue(depth + 1);
			if (!item)
			{
				return item.GetError();
			}
			value.members.push_back({.key = std::move(*key), .value = std::move(*item)});
			SkipSpace();
			if (_position < _text.size() && _text[_position] == ',')
			{
				++_position;
				continue;
			}
			if (_position < _text.size() && _text[_position] == '}')
			{
				++_position;
				return {};
			}
			return Fail("a comma or a closing brace is necessary in an object");
		}
	}

	Result<void> ParseArray(Value& value, int depth)
	{
		value.kind = Kind::Array;
		++_position;
		SkipSpace();
		if (_position < _text.size() && _text[_position] == ']')
		{
			++_position;
			return {};
		}
		while (true)
		{
			auto item = ParseValue(depth + 1);
			if (!item)
			{
				return item.GetError();
			}
			value.items.push_back(std::move(*item));
			SkipSpace();
			if (_position < _text.size() && _text[_position] == ',')
			{
				++_position;
				continue;
			}
			if (_position < _text.size() && _text[_position] == ']')
			{
				++_position;
				return {};
			}
			return Fail("a comma or a closing bracket is necessary in an array");
		}
	}

	std::string_view _text;
	size_t _position = 0;
};
} // namespace

const Value* Value::Find(std::string_view key) const
{
	const auto it = std::ranges::find(members, key, &Member::key);
	return it == members.end() ? nullptr : &it->value;
}

Result<Document> Document::Parse(std::string_view text)
{
	auto root = Parser(text).ParseDocument();
	if (!root)
	{
		return root.GetError();
	}
	Document document;
	document._text = text;
	document._root = std::move(*root);
	if (text.find("\r\n") != std::string_view::npos)
	{
		document._newline = "\r\n";
	}
	// The indent of the first line that starts with spaces is one level.
	for (auto line = text.find('\n'); line != std::string_view::npos; line = text.find('\n', line + 1))
	{
		auto end = line + 1;
		while (end < text.size() && (text[end] == ' ' || text[end] == '\t'))
		{
			++end;
		}
		if (end > line + 1)
		{
			document._indentUnit = std::string(text.substr(line + 1, end - line - 1));
			break;
		}
	}
	return document;
}

std::string_view Document::Span(const Value& value) const
{
	return _text.substr(value.begin, value.end - value.begin);
}

std::optional<double> Document::Number(const Value& value) const
{
	if (value.kind != Kind::Number)
	{
		return std::nullopt;
	}
	const auto span = Span(value);
	double number = 0.0;
	const auto [last, error] = std::from_chars(span.data(), span.data() + span.size(), number);
	// A number that is too large to keep as a double reads as an error; the writer then treats it as changed.
	if (error != std::errc {} || last != span.data() + span.size())
	{
		return std::nullopt;
	}
	return number;
}

std::optional<int64_t> Document::Integer(const Value& value) const
{
	if (value.kind != Kind::Number)
	{
		return std::nullopt;
	}
	const auto span = Span(value);
	int64_t number = 0;
	const auto [last, error] = std::from_chars(span.data(), span.data() + span.size(), number);
	if (error != std::errc {} || last != span.data() + span.size())
	{
		return std::nullopt;
	}
	return number;
}

std::optional<std::string> Document::String(const Value& value) const
{
	if (value.kind != Kind::String)
	{
		return std::nullopt;
	}
	size_t end = 0;
	return DecodeString(_text, value.begin, end);
}

std::optional<bool> Document::Bool(const Value& value) const
{
	if (!value.IsBool())
	{
		return std::nullopt;
	}
	return value.kind == Kind::True;
}

std::string_view Document::LineIndent(size_t position) const
{
	const auto newline = position == 0 ? std::string_view::npos : _text.rfind('\n', position - 1);
	const auto start = newline == std::string_view::npos ? 0 : newline + 1;
	auto end = start;
	while (end < _text.size() && (_text[end] == ' ' || _text[end] == '\t'))
	{
		++end;
	}
	return _text.substr(start, end - start);
}

std::string FormatNumber(double value)
{
	if (!std::isfinite(value))
	{
		// JSON has no text for these values.
		return "0.0";
	}
	if (value == 0.0)
	{
		return std::signbit(value) ? "-0.0" : "0.0";
	}
	// The shortest digits that read back to the same double, and their decimal exponent.
	std::array<char, 64> buffer {};
	const auto [last, error] =
	    std::to_chars(buffer.data(), buffer.data() + buffer.size(), std::abs(value), std::chars_format::scientific);
	assert(error == std::errc {});
	const std::string_view scientific(buffer.data(), static_cast<size_t>(last - buffer.data()));
	const auto e = scientific.find('e');
	std::string digits;
	for (const auto c : scientific.substr(0, e))
	{
		if (c != '.')
		{
			digits += c;
		}
	}
	const auto exponent = std::atoi(std::string(scientific.substr(e + 1)).c_str());
	const auto k = static_cast<int>(digits.size());
	const auto n = exponent + 1; // The number of digits before the decimal point.

	std::string out = value < 0.0 ? "-" : "";
	if (k <= n && n <= 21)
	{
		out += digits;
		out.append(static_cast<size_t>(n - k), '0');
		out += ".0";
	}
	else if (0 < n && n <= 21)
	{
		out += digits.substr(0, static_cast<size_t>(n));
		out += '.';
		out += digits.substr(static_cast<size_t>(n));
	}
	else if (-6 < n && n <= 0)
	{
		out += "0.";
		out.append(static_cast<size_t>(-n), '0');
		out += digits;
	}
	else
	{
		out += digits[0];
		if (k > 1)
		{
			out += '.';
			out += digits.substr(1);
		}
		out += std::format("e{}{}", n - 1 >= 0 ? "+" : "-", std::abs(n - 1));
	}
	return out;
}

std::string FormatInteger(int64_t value)
{
	return std::to_string(value);
}

std::string FormatString(std::string_view value)
{
	std::string out = "\"";
	for (const auto c : value)
	{
		switch (c)
		{
		case '"':
			out += "\\\"";
			break;
		case '\\':
			out += "\\\\";
			break;
		case '\b':
			out += "\\b";
			break;
		case '\f':
			out += "\\f";
			break;
		case '\n':
			out += "\\n";
			break;
		case '\r':
			out += "\\r";
			break;
		case '\t':
			out += "\\t";
			break;
		default:
			if (static_cast<unsigned char>(c) < 0x20)
			{
				out += std::format("\\u{:04x}", static_cast<unsigned>(c));
			}
			else
			{
				out += c;
			}
		}
	}
	out += '"';
	return out;
}

std::string FormatObject(const Document& style, std::span<const std::pair<std::string_view, std::string>> members,
                         std::string_view indent)
{
	if (members.empty())
	{
		return "{}";
	}
	std::string out = "{";
	for (size_t i = 0; i < members.size(); ++i)
	{
		out += i == 0 ? "" : ",";
		out += style.Newline();
		out += indent;
		out += style.IndentUnit();
		out += FormatString(members[i].first);
		out += ": ";
		out += members[i].second;
	}
	out += style.Newline();
	out += indent;
	out += '}';
	return out;
}

std::string ItemIndent(const Document& document, const Value& array)
{
	if (!array.items.empty())
	{
		return std::string(document.LineIndent(array.items.front().begin));
	}
	return std::string(document.LineIndent(array.begin)) + std::string(document.IndentUnit());
}

std::string FormatArray(const Document& document, const Value& array, std::span<const std::string> items)
{
	if (items.empty())
	{
		return "[]";
	}
	const auto text = document.Text();
	const auto& original = array.items;
	std::string lead;
	std::string trail;
	if (original.empty())
	{
		lead = std::string(document.Newline()) + ItemIndent(document, array);
		trail = std::string(document.Newline()) + std::string(document.LineIndent(array.begin));
	}
	else
	{
		lead = std::string(text.substr(array.begin + 1, original.front().begin - array.begin - 1));
		trail = std::string(text.substr(original.back().end, array.end - 1 - original.back().end));
	}
	std::string out = "[";
	out += lead;
	for (size_t i = 0; i < items.size(); ++i)
	{
		if (i > 0)
		{
			// Use the separator of the original at the same place, or a comma and the text before the first item.
			if (i < original.size())
			{
				out += text.substr(original[i - 1].end, original[i].begin - original[i - 1].end);
			}
			else
			{
				out += ',';
				out += lead;
			}
		}
		out += items[i];
	}
	out += trail;
	out += ']';
	return out;
}

Patch::Patch(const Document& document)
    : _document(document)
    , _begin(0)
    , _end(document.Text().size())
{
}

Patch::Patch(const Document& document, const Value& value)
    : _document(document)
    , _begin(value.begin)
    , _end(value.end)
{
}

void Patch::Replace(const Value& value, std::string text)
{
	assert(value.begin >= _begin && value.end <= _end);
	_changes.push_back({.begin = value.begin, .end = value.end, .text = std::move(text)});
}

void Patch::AddMember(const Value& object, std::string_view key, std::string valueText)
{
	assert(object.IsObject());
	if (object.members.empty())
	{
		const std::array members {std::pair<std::string_view, std::string> {key, std::move(valueText)}};
		Replace(object, FormatObject(_document, members, _document.LineIndent(object.begin)));
		return;
	}
	const auto& last = object.members.back().value;
	// The key of the last member starts its line, so the new member takes the indent of that line.
	auto text = std::format(",{}{}{}: {}", _document.Newline(), _document.LineIndent(last.begin), FormatString(key), valueText);
	_changes.push_back({.begin = last.end, .end = last.end, .text = std::move(text)});
}

std::string Patch::Render() const
{
	auto changes = _changes;
	std::ranges::stable_sort(changes, {}, &Change::begin);
	const auto text = _document.Text();
	std::string out;
	out.reserve(_end - _begin);
	auto position = _begin;
	for (const auto& change : changes)
	{
		assert(change.begin >= position);
		out += text.substr(position, change.begin - position);
		out += change.text;
		position = change.end;
	}
	out += text.substr(position, _end - position);
	return out;
}

} // namespace moa::gamestate::json
