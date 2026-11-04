/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/gamestate/RegionTable.h"

#include <cctype>
#include <charconv>

#include <algorithm>
#include <array>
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

constexpr size_t k_IdDigits = 24;
constexpr size_t k_MaxExcerpt = 120;

[[nodiscard]] std::string ReadText(const Document& document, const Value& record, std::string_view key)
{
	const auto* value = record.Find(key);
	return value != nullptr ? document.String(*value).value_or(std::string {}) : std::string {};
}

/// Read a whole number: a JSON number, or a text with a number. Other values give 0.
[[nodiscard]] int32_t ReadInteger(const Document& document, const Value& record, std::string_view key)
{
	const auto* value = record.Find(key);
	if (value == nullptr)
	{
		return 0;
	}
	if (value->IsNumber())
	{
		return static_cast<int32_t>(document.Integer(*value).value_or(0));
	}
	const auto text = document.String(*value).value_or(std::string {});
	int32_t number = 0;
	std::from_chars(text.data(), text.data() + text.size(), number);
	return number;
}

/// Read a flag: the text `True` (any case), or a JSON flag.
[[nodiscard]] bool ReadFlag(const Document& document, const Value& record, std::string_view key)
{
	const auto* value = record.Find(key);
	if (value == nullptr)
	{
		return false;
	}
	if (value->IsBool())
	{
		return document.Bool(*value).value_or(false);
	}
	auto text = document.String(*value).value_or(std::string {});
	std::ranges::transform(text, text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
	return text == "true";
}

[[nodiscard]] Region ReadRegion(const Document& document, const Value& record)
{
	return Region {
	    .id = ReadText(document, record, "id"),
	    .districtId = ReadText(document, record, "m_districtID"),
	    .name = ReadText(document, record, "m_districtName"),
	    .manufactures = ReadText(document, record, "m_districtManufactures"),
	    .flavourText = ReadText(document, record, "m_districtFlavourText"),
	    .moneyCost = ReadInteger(document, record, "m_moneyCost"),
	    .legacyGemCost = ReadInteger(document, record, "m_legacyGemCost"),
	    .locked = ReadFlag(document, record, "m_isDistrictLocked"),
	    .imageName = ReadText(document, record, "m_imageName"),
	    .unlockScript = ReadText(document, record, "m_regionUnlockScript"),
	};
}

/// Write a whole number in the form of the original value: a text stays a text.
void SetInteger(json::RecordEdit& edit, const Document& document, const Value& record, std::string_view key, int32_t value)
{
	const auto* field = record.Find(key);
	if (field != nullptr && field->IsString())
	{
		if (ReadInteger(document, record, key) != value)
		{
			edit.Set(key, json::FormatString(std::to_string(value)));
		}
		return;
	}
	edit.SetInt(key, value);
}

/// Write the flag in the form of the original value: the text `True` or `False`, or a JSON flag.
void SetLocked(json::RecordEdit& edit, const Document& document, const Value& record, bool value)
{
	constexpr std::string_view key = "m_isDistrictLocked";
	const auto* field = record.Find(key);
	if (field != nullptr && field->IsBool())
	{
		edit.SetFlag(key, value);
		return;
	}
	if (field == nullptr || ReadFlag(document, record, key) != value)
	{
		edit.Set(key, json::FormatString(value ? "True" : "False"));
	}
}

/// Write the fields of a row of the original text.
void WriteFields(json::RecordEdit& edit, const Document& document, const Value& record, const Region& region)
{
	edit.SetText("id", region.id);
	edit.SetText("m_districtID", region.districtId);
	edit.SetText("m_districtName", region.name);
	edit.SetText("m_districtManufactures", region.manufactures);
	SetInteger(edit, document, record, "m_moneyCost", region.moneyCost);
	SetInteger(edit, document, record, "m_legacyGemCost", region.legacyGemCost);
	edit.SetText("m_districtFlavourText", region.flavourText);
	SetLocked(edit, document, record, region.locked);
	edit.SetText("m_imageName", region.imageName);
	edit.SetText("m_regionUnlockScript", region.unlockScript);
}

/// Write a new row with only the keys of a region, in the order of the game's rows. A minified text gets a
/// minified row.
[[nodiscard]] std::string NewRow(const Document& document, const Value& list, const Region& region)
{
	const std::array<std::pair<std::string_view, std::string>, 10> members {{
	    {"id", json::FormatString(region.id)},
	    {"m_districtID", json::FormatString(region.districtId)},
	    {"m_districtName", json::FormatString(region.name)},
	    {"m_districtManufactures", json::FormatString(region.manufactures)},
	    {"m_moneyCost", json::FormatInteger(region.moneyCost)},
	    {"m_legacyGemCost", json::FormatInteger(region.legacyGemCost)},
	    {"m_districtFlavourText", json::FormatString(region.flavourText)},
	    {"m_isDistrictLocked", json::FormatString(region.locked ? "True" : "False")},
	    {"m_imageName", json::FormatString(region.imageName)},
	    {"m_regionUnlockScript", json::FormatString(region.unlockScript)},
	}};
	const auto text = document.Text();
	const bool minified = text.substr(list.begin, list.end - list.begin).find('\n') == std::string_view::npos;
	if (!minified)
	{
		return json::FormatObject(document, members, json::ItemIndent(document, list));
	}
	std::string out = "{";
	for (size_t i = 0; i < members.size(); ++i)
	{
		out += i == 0 ? "" : ",";
		out += json::FormatString(members[i].first);
		out += ':';
		out += members[i].second;
	}
	out += '}';
	return out;
}

[[nodiscard]] bool IsWordCharacter(char c)
{
	return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_';
}

[[nodiscard]] char Lower(char c)
{
	return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
}
} // namespace

Result<std::vector<Region>> ParseRegionTable(std::string_view json)
{
	const auto document = Document::Parse(json);
	if (!document)
	{
		return document.GetError();
	}
	if (!document->Root().IsArray())
	{
		return MakeError("the region table is not a JSON list");
	}
	std::vector<Region> regions;
	regions.reserve(document->Root().items.size());
	for (const auto& record : document->Root().items)
	{
		if (!record.IsObject())
		{
			return MakeError("the region {} is not an object", regions.size());
		}
		regions.push_back(ReadRegion(*document, record));
	}
	return regions;
}

Result<std::string> WriteRegionTable(std::string_view originalJson, std::span<const EditedRegion> edited)
{
	const auto parsed = Document::Parse(originalJson);
	if (!parsed || !parsed->Root().IsArray())
	{
		return MakeError("the original region table is not a JSON list");
	}
	const auto& document = *parsed;
	const auto& list = document.Root();
	const auto& records = list.items;
	std::vector<std::string> rows;
	rows.reserve(edited.size());
	int32_t lastSource = -1;
	bool newRows = false;
	for (const auto& row : edited)
	{
		if (row.value.id.empty())
		{
			return MakeError("the region '{}' has no record id", row.value.districtId);
		}
		if (row.sourceIndex >= 0)
		{
			if (newRows || row.sourceIndex <= lastSource || static_cast<size_t>(row.sourceIndex) >= records.size() ||
			    !records[static_cast<size_t>(row.sourceIndex)].IsObject())
			{
				return MakeError("the original regions must come first, in their original order");
			}
			lastSource = row.sourceIndex;
			const auto& record = records[static_cast<size_t>(row.sourceIndex)];
			json::Patch item(document, record);
			json::RecordEdit edit(item, record);
			WriteFields(edit, document, record, row.value);
			rows.push_back(item.Render());
			continue;
		}
		newRows = true;
		if (row.copyOf >= 0 && static_cast<size_t>(row.copyOf) < records.size() &&
		    records[static_cast<size_t>(row.copyOf)].IsObject())
		{
			const auto& record = records[static_cast<size_t>(row.copyOf)];
			json::Patch item(document, record);
			json::RecordEdit edit(item, record);
			WriteFields(edit, document, record, row.value);
			rows.push_back(item.Render());
			continue;
		}
		rows.push_back(NewRow(document, list, row.value));
	}
	auto text = json::FormatArray(document, list, rows);
	if (text == document.Span(list))
	{
		return std::string(originalJson);
	}
	json::Patch patch(document);
	patch.Replace(list, std::move(text));
	return patch.Render();
}

std::string NewRegionId(std::span<const Region> regions)
{
	// Count up from the largest id that is a hexadecimal number of 24 digits.
	std::array<uint8_t, k_IdDigits> largest {};
	for (const auto& region : regions)
	{
		if (region.id.size() != k_IdDigits)
		{
			continue;
		}
		std::array<uint8_t, k_IdDigits> digits {};
		bool valid = true;
		for (size_t i = 0; i < k_IdDigits && valid; ++i)
		{
			uint8_t digit = 0;
			const auto c = Lower(region.id[i]);
			valid = std::from_chars(&c, &c + 1, digit, 16).ec == std::errc {};
			digits[i] = digit;
		}
		if (valid && digits > largest)
		{
			largest = digits;
		}
	}
	for (size_t i = k_IdDigits; i-- > 0;)
	{
		if (++largest[i] < 16)
		{
			break;
		}
		largest[i] = 0;
	}
	std::string id;
	for (const auto digit : largest)
	{
		id += "0123456789abcdef"[digit];
	}
	return id;
}

std::vector<TextReference> FindIdReferences(std::string_view text, std::string_view id)
{
	std::vector<TextReference> references;
	if (id.empty() || text.size() < id.size())
	{
		return references;
	}
	size_t line = 1;
	size_t lineStart = 0;
	size_t counted = 0;
	for (size_t i = 0; i + id.size() <= text.size(); ++i)
	{
		const bool same = std::ranges::equal(text.substr(i, id.size()), id, {}, Lower, Lower);
		if (!same || (i > 0 && IsWordCharacter(text[i - 1])) ||
		    (i + id.size() < text.size() && IsWordCharacter(text[i + id.size()])))
		{
			continue;
		}
		for (; counted < i; ++counted)
		{
			if (text[counted] == '\n')
			{
				++line;
				lineStart = counted + 1;
			}
		}
		auto lineEnd = text.find_first_of("\r\n", i);
		lineEnd = lineEnd == std::string_view::npos ? text.size() : lineEnd;
		auto excerpt = text.substr(lineStart, lineEnd - lineStart);
		// A long line (a minified JSON text) shows only the part around the id.
		if (excerpt.size() > k_MaxExcerpt)
		{
			const auto from = i - lineStart > k_MaxExcerpt / 2 ? i - lineStart - k_MaxExcerpt / 2 : 0;
			excerpt = excerpt.substr(from, k_MaxExcerpt);
		}
		const auto first = excerpt.find_first_not_of(" \t");
		const auto last = excerpt.find_last_not_of(" \t");
		excerpt = first == std::string_view::npos ? std::string_view {} : excerpt.substr(first, last - first + 1);
		references.push_back({.offset = i, .line = line, .excerpt = std::string(excerpt)});
		i += id.size() - 1;
	}
	return references;
}

} // namespace moa::gamestate
