/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/gamestate/KnackTable.h"

#include <cstdint>

#include <algorithm>
#include <format>
#include <set>

#include "moa/gamestate/JsonText.h"

namespace moa::gamestate
{

namespace
{
/// Decode one UTF-8 character at a position. Return the code point and move the position past it. A byte that does
/// not start a valid character gives itself.
[[nodiscard]] uint32_t DecodeUtf8(std::string_view text, size_t& position)
{
	const auto lead = static_cast<unsigned char>(text[position]);
	size_t size = 1;
	uint32_t code = lead;
	if ((lead & 0xE0u) == 0xC0u)
	{
		size = 2;
		code = lead & 0x1Fu;
	}
	else if ((lead & 0xF0u) == 0xE0u)
	{
		size = 3;
		code = lead & 0x0Fu;
	}
	else if ((lead & 0xF8u) == 0xF0u)
	{
		size = 4;
		code = lead & 0x07u;
	}
	if (size == 1 || position + size > text.size())
	{
		++position;
		return lead;
	}
	for (size_t i = 1; i < size; ++i)
	{
		const auto next = static_cast<unsigned char>(text[position + i]);
		if ((next & 0xC0u) != 0x80u)
		{
			++position;
			return lead;
		}
		code = (code << 6u) | (next & 0x3Fu);
	}
	position += size;
	return code;
}
} // namespace

std::string_view KnackRow::Get(std::string_view key) const
{
	const auto it = std::ranges::find(fields, key, &std::pair<std::string, std::string>::first);
	return it != fields.end() ? std::string_view(it->second) : std::string_view();
}

Result<std::vector<KnackRow>> ParseKnackTable(std::string_view json)
{
	auto document = json::Document::Parse(json);
	if (!document)
	{
		return document.GetError();
	}
	const auto& root = document->Root();
	if (!root.IsArray())
	{
		return MakeError("the table is not a JSON list");
	}
	std::vector<KnackRow> rows;
	rows.reserve(root.items.size());
	for (const auto& item : root.items)
	{
		if (!item.IsObject())
		{
			return MakeError("the row {} of the table is not a JSON object", rows.size());
		}
		KnackRow row;
		row.fields.reserve(item.members.size());
		for (const auto& member : item.members)
		{
			auto value = document->String(member.value);
			row.fields.emplace_back(member.key, value ? std::move(*value) : std::string(document->Span(member.value)));
		}
		rows.push_back(std::move(row));
	}
	return rows;
}

Result<std::string> WriteKnackTable(std::string_view json, std::span<const KnackTextEdit> edits)
{
	if (edits.empty())
	{
		return std::string(json);
	}
	auto document = json::Document::Parse(json);
	if (!document)
	{
		return document.GetError();
	}
	const auto& root = document->Root();
	if (!root.IsArray())
	{
		return MakeError("the table is not a JSON list");
	}
	json::Patch patch(*document);
	std::set<std::pair<size_t, std::string_view>> changed;
	for (const auto& edit : edits)
	{
		if (edit.row >= root.items.size())
		{
			return MakeError("the table has no row {}", edit.row);
		}
		const auto* field = root.items[edit.row].Find(edit.key);
		if (field == nullptr || !field->IsString())
		{
			return MakeError("the row {} has no text field '{}'", edit.row, edit.key);
		}
		if (!changed.emplace(edit.row, edit.key).second)
		{
			return MakeError("two edits change the field '{}' of the row {}", edit.key, edit.row);
		}
		if (document->String(*field) != edit.value)
		{
			patch.Replace(*field, FormatKnackString(edit.value));
		}
	}
	return patch.Render();
}

std::string FormatKnackString(std::string_view value)
{
	const auto escaped = json::FormatString(value);
	std::string out;
	out.reserve(escaped.size());
	size_t position = 0;
	while (position < escaped.size())
	{
		if ((static_cast<unsigned char>(escaped[position]) & 0x80u) == 0u)
		{
			out += escaped[position++];
			continue;
		}
		auto code = DecodeUtf8(escaped, position);
		if (code >= 0x10000u)
		{
			code -= 0x10000u;
			out += std::format("\\u{:04x}\\u{:04x}", 0xD800u + (code >> 10u), 0xDC00u + (code & 0x3FFu));
		}
		else
		{
			out += std::format("\\u{:04x}", code);
		}
	}
	return out;
}

} // namespace moa::gamestate
