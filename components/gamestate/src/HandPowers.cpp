/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/gamestate/HandPowers.h"

#include <charconv>
#include <cmath>

#include <format>
#include <utility>

#include "JsonRecord.h"
#include "moa/gamestate/JsonText.h"

namespace moa::gamestate
{

namespace
{
using json::Document;
using json::Value;

/// Read a number field: a JSON number, or a text with a number. An empty text, a missing field and other values give
/// no value.
[[nodiscard]] std::optional<float> ReadNumber(const Document& document, const Value* value)
{
	if (value == nullptr)
	{
		return std::nullopt;
	}
	if (value->IsNumber())
	{
		const auto number = document.Number(*value);
		return number ? std::optional(static_cast<float>(*number)) : std::nullopt;
	}
	const auto text = value->IsString() ? document.String(*value) : std::nullopt;
	if (!text || text->empty())
	{
		return std::nullopt;
	}
	float number = 0.0f;
	const auto [end, error] = std::from_chars(text->data(), text->data() + text->size(), number);
	if (error != std::errc {} || end != text->data() + text->size())
	{
		return std::nullopt;
	}
	return number;
}

[[nodiscard]] std::string ReadText(const Document& document, const Value& record, std::string_view key)
{
	const auto* value = record.Find(key);
	return value != nullptr ? document.String(*value).value_or(std::string {}) : std::string {};
}

/// The text of a number in the form of the original value.
[[nodiscard]] std::string NumberText(const Value& original, std::optional<float> value)
{
	if (!value)
	{
		return "\"\"";
	}
	if (original.IsNumber())
	{
		const auto whole = std::round(*value);
		return whole == *value && std::abs(whole) < 1.0e9f ? std::format("{}", static_cast<int64_t>(whole))
		                                                   : json::FormatNumber(*value);
	}
	// The game writes its texts with two decimals. Use more digits only when two decimals change the value.
	auto text = std::format("{:.2f}", *value);
	float back = 0.0f;
	std::from_chars(text.data(), text.data() + text.size(), back);
	if (back != *value)
	{
		text = std::format("{}", *value);
	}
	return json::FormatString(text);
}
} // namespace

Result<std::vector<HandPower>> ParseHandPowers(std::string_view json)
{
	const auto document = Document::Parse(json);
	if (!document || !document->Root().IsArray())
	{
		return MakeError("the hand power list is not a JSON list");
	}
	std::vector<HandPower> powers;
	for (const auto& item : document->Root().items)
	{
		if (!item.IsObject())
		{
			return MakeError("an item of the hand power list is not an object");
		}
		HandPower power {
		    .id = ReadText(*document, item, "id"),
		    .indexer = ReadText(*document, item, "m_indexer"),
		    .name = ReadText(*document, item, "m_name"),
		    .level = static_cast<int32_t>(ReadNumber(*document, item.Find("m_level")).value_or(0.0f)),
		    .title = ReadText(*document, item, "m_title"),
		    .description = ReadText(*document, item, "m_description"),
		    .targetAnimOverride = ReadText(*document, item, "m_targetAnimOverride"),
		};
		for (size_t i = 0; i < k_HandPowerFieldKeys.size(); ++i)
		{
			power.values.at(i) = ReadNumber(*document, item.Find(k_HandPowerFieldKeys.at(i)));
		}
		powers.push_back(std::move(power));
	}
	return powers;
}

Result<std::string> WriteHandPowers(std::string_view originalJson, std::span<const HandPower> edited)
{
	const auto document = Document::Parse(originalJson);
	if (!document || !document->Root().IsArray())
	{
		return MakeError("the original hand power list is not a JSON list");
	}
	const auto& items = document->Root().items;
	if (items.size() != edited.size())
	{
		return MakeError("the hand power list has {} records, not {}", edited.size(), items.size());
	}
	json::Patch patch(*document);
	for (size_t i = 0; i < items.size(); ++i)
	{
		const auto& record = items[i];
		const auto& power = edited[i];
		if (!record.IsObject() || ReadText(*document, record, "id") != power.id)
		{
			return MakeError("the hand power {} is not the record of the original list", i);
		}
		json::RecordEdit edit(patch, record);
		edit.SetText("m_title", power.title);
		edit.SetText("m_description", power.description);
		for (size_t field = 0; field < k_HandPowerFieldKeys.size(); ++field)
		{
			const auto key = k_HandPowerFieldKeys.at(field);
			const auto* value = record.Find(key);
			const auto& wanted = power.values.at(field);
			if (value == nullptr)
			{
				if (wanted)
				{
					return MakeError("the hand power {} has no field {}", power.indexer, key);
				}
				continue;
			}
			if (ReadNumber(*document, value) != wanted)
			{
				patch.Replace(*value, NumberText(*value, wanted));
			}
		}
	}
	return patch.Render();
}

} // namespace moa::gamestate
