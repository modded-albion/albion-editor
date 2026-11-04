/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/gamestate/SaveText.h"

#include <charconv>

#include <algorithm>
#include <ranges>
#include <utility>

namespace moa::gamestate::savetext
{

namespace
{
constexpr std::string_view k_ObjectStart = ":<:";
constexpr std::string_view k_ObjectEnd = ":>:";
constexpr std::string_view k_ListStart = ":[:";
constexpr std::string_view k_ListEnd = ":]:";
constexpr std::string_view k_Assign = ":=:";
constexpr std::string_view k_Next = ":.:";
constexpr std::string_view k_Type = ":T:";

/// The deepest nest of objects and lists that the reader accepts. Real data has fewer than 10 levels.
constexpr int k_MaxDepth = 64;

class Reader
{
public:
	explicit Reader(std::string_view text)
	    : _text(text)
	{
	}

	Result<Value> ReadValue(int depth)
	{
		if (depth > k_MaxDepth)
		{
			return MakeError("the save text has too many levels at byte {}", _position);
		}
		const auto begin = _position;
		if (Accept(k_Type))
		{
			const auto end = _text.find(':', _position);
			if (end == std::string_view::npos)
			{
				return MakeError("the type at byte {} has no end", begin);
			}
			std::string typeName(_text.substr(_position, end - _position));
			_position = end;
			auto object = ReadObject(depth);
			if (!object)
			{
				return object;
			}
			object->begin = begin;
			object->typeName = std::move(typeName);
			return object;
		}
		if (At(k_ObjectStart))
		{
			return ReadObject(depth);
		}
		if (Accept(k_ListStart))
		{
			Value list {.kind = Kind::List, .begin = begin};
			while (!Accept(k_ListEnd))
			{
				auto item = ReadValue(depth + 1);
				if (!item)
				{
					return item;
				}
				if (!Accept(k_Next))
				{
					return MakeError("a list item at byte {} has no end marker", item->begin);
				}
				list.items.push_back(std::move(*item));
			}
			list.end = _position;
			return list;
		}
		// A scalar continues to the next colon. The game encodes each colon in a string.
		const auto end = _text.find(':', _position);
		if (end == std::string_view::npos)
		{
			return MakeError("the value at byte {} has no end", begin);
		}
		_position = end;
		return Value {.kind = Kind::Scalar, .begin = begin, .end = end};
	}

	[[nodiscard]] bool Accept(std::string_view marker)
	{
		if (At(marker))
		{
			_position += marker.size();
			return true;
		}
		return false;
	}

	[[nodiscard]] size_t Position() const { return _position; }

private:
	[[nodiscard]] bool At(std::string_view marker) const { return _text.substr(_position).starts_with(marker); }

	Result<Value> ReadObject(int depth)
	{
		Value object {.kind = Kind::Object, .begin = _position};
		if (!Accept(k_ObjectStart))
		{
			return MakeError("an object must start at byte {}", _position);
		}
		while (!Accept(k_ObjectEnd))
		{
			const auto keyEnd = _text.find(':', _position);
			if (keyEnd == std::string_view::npos)
			{
				return MakeError("the key at byte {} has no end", _position);
			}
			std::string key(_text.substr(_position, keyEnd - _position));
			_position = keyEnd;
			if (!Accept(k_Assign))
			{
				return MakeError("the key '{}' at byte {} has no value", key, keyEnd);
			}
			auto value = ReadValue(depth + 1);
			if (!value)
			{
				return value;
			}
			if (!Accept(k_Next))
			{
				return MakeError("the field '{}' has no end marker", key);
			}
			object.fields.push_back({.key = std::move(key), .value = std::move(*value)});
		}
		object.end = _position;
		return object;
	}

	std::string_view _text;
	size_t _position = 0;
};

[[nodiscard]] bool IsPlain(char16_t unit)
{
	return unit == u' ' || unit == u'_' || (unit >= u'0' && unit <= u'9') || (unit >= u'A' && unit <= u'Z') ||
	       (unit >= u'a' && unit <= u'z');
}

void AppendUtf8(std::string& out, char32_t code)
{
	if (code < 0x80)
	{
		out.push_back(static_cast<char>(code));
	}
	else if (code < 0x800)
	{
		out.push_back(static_cast<char>(0xC0 | (code >> 6)));
		out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
	}
	else if (code < 0x10000)
	{
		out.push_back(static_cast<char>(0xE0 | (code >> 12)));
		out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
		out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
	}
	else
	{
		out.push_back(static_cast<char>(0xF0 | (code >> 18)));
		out.push_back(static_cast<char>(0x80 | ((code >> 12) & 0x3F)));
		out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
		out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
	}
}

/// Read one code point of UTF-8 text. A byte that is not valid UTF-8 gives the replacement character.
char32_t NextCodePoint(std::string_view text, size_t& position)
{
	const auto lead = static_cast<unsigned char>(text[position++]);
	int extra = 0;
	char32_t code = 0;
	if (lead < 0x80)
	{
		return lead;
	}
	if ((lead & 0xE0) == 0xC0)
	{
		extra = 1;
		code = lead & 0x1F;
	}
	else if ((lead & 0xF0) == 0xE0)
	{
		extra = 2;
		code = lead & 0x0F;
	}
	else if ((lead & 0xF8) == 0xF0)
	{
		extra = 3;
		code = lead & 0x07;
	}
	else
	{
		return 0xFFFD;
	}
	for (int i = 0; i < extra; ++i)
	{
		if (position >= text.size() || (static_cast<unsigned char>(text[position]) & 0xC0) != 0x80)
		{
			return 0xFFFD;
		}
		code = (code << 6) | (static_cast<unsigned char>(text[position++]) & 0x3F);
	}
	return code;
}

void AppendUnit(std::string& out, char16_t unit)
{
	if (IsPlain(unit))
	{
		out.push_back(static_cast<char>(unit));
		return;
	}
	out.push_back('[');
	out += std::to_string(static_cast<unsigned>(unit));
	out.push_back(']');
}
} // namespace

const Value* Value::Find(std::string_view key) const
{
	const auto found = std::ranges::find(fields | std::views::reverse, key, &Field::key);
	return found == (fields | std::views::reverse).end() ? nullptr : &found->value;
}

Result<Document> Document::Parse(std::string_view text)
{
	Reader reader(text);
	auto root = reader.ReadValue(0);
	if (!root)
	{
		return root.GetError();
	}
	if (!reader.Accept(k_Next) || reader.Position() != text.size())
	{
		return MakeError("the save text has more text after its value, at byte {}", root->end);
	}
	Document document;
	document._text = text;
	document._root = std::move(*root);
	return document;
}

std::string_view Document::Span(const Value& value) const
{
	return _text.substr(value.begin, value.end - value.begin);
}

std::string Document::String(const Value& value) const
{
	return value.IsScalar() ? Decode(Span(value)) : std::string {};
}

std::string Encode(std::string_view text)
{
	std::string out;
	out.reserve(text.size());
	size_t position = 0;
	while (position < text.size())
	{
		const auto code = NextCodePoint(text, position);
		if (code >= 0x10000)
		{
			const auto value = code - 0x10000;
			AppendUnit(out, static_cast<char16_t>(0xD800 + (value >> 10)));
			AppendUnit(out, static_cast<char16_t>(0xDC00 + (value & 0x3FF)));
		}
		else
		{
			AppendUnit(out, static_cast<char16_t>(code));
		}
	}
	return out;
}

std::string Decode(std::string_view text)
{
	std::string out;
	out.reserve(text.size());
	char16_t highSurrogate = 0;
	size_t position = 0;
	while (position < text.size())
	{
		char32_t code = static_cast<unsigned char>(text[position]);
		size_t next = position + 1;
		if (text[position] == '[')
		{
			const auto close = text.find(']', position + 1);
			unsigned value = 0;
			const auto digits =
			    close == std::string_view::npos ? std::string_view {} : text.substr(position + 1, close - position - 1);
			const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), value);
			if (!digits.empty() && error == std::errc {} && end == digits.data() + digits.size() && value <= 0xFFFF)
			{
				code = value;
				next = close + 1;
			}
		}
		else if (code >= 0x80)
		{
			// The game writes all characters outside ASCII in brackets. Keep other UTF-8 text as it is.
			out.push_back(text[position]);
			position = next;
			continue;
		}
		position = next;
		if (code >= 0xD800 && code < 0xDC00)
		{
			highSurrogate = static_cast<char16_t>(code);
			continue;
		}
		if (code >= 0xDC00 && code < 0xE000 && highSurrogate != 0)
		{
			code = 0x10000 + ((static_cast<char32_t>(highSurrogate) - 0xD800) << 10) + (code - 0xDC00);
		}
		highSurrogate = 0;
		AppendUtf8(out, code);
	}
	return out;
}

std::string Summary(const Document& document, const Value& value, size_t limit)
{
	std::string out;
	const auto append = [&](auto&& self, const Value& part) -> void {
		if (out.size() > limit)
		{
			return;
		}
		switch (part.kind)
		{
		case Kind::Scalar:
			out += document.String(part);
			break;
		case Kind::Object:
			out += '{';
			for (size_t i = 0; i < part.fields.size(); ++i)
			{
				out += i == 0 ? "" : ", ";
				out += part.fields[i].key;
				out += ": ";
				self(self, part.fields[i].value);
			}
			out += '}';
			break;
		case Kind::List:
			out += '[';
			for (size_t i = 0; i < part.items.size(); ++i)
			{
				out += i == 0 ? "" : ", ";
				self(self, part.items[i]);
			}
			out += ']';
			break;
		}
	};
	append(append, value);
	if (out.size() > limit)
	{
		out.resize(limit);
		out += "...";
	}
	return out;
}

Patch::Patch(const Document& document)
    : _document(document)
{
}

void Patch::Replace(const Value& value, std::string text)
{
	_changes.push_back({.begin = value.begin, .end = value.end, .text = std::move(text)});
}

std::string Patch::Render() const
{
	auto changes = _changes;
	std::ranges::sort(changes, {}, &Change::begin);
	const auto text = _document.Text();
	std::string out;
	out.reserve(text.size());
	size_t position = 0;
	for (const auto& change : changes)
	{
		out.append(text.substr(position, change.begin - position));
		out += change.text;
		position = change.end;
	}
	out.append(text.substr(position));
	return out;
}

} // namespace moa::gamestate::savetext
