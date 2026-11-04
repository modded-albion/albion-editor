/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/gamestate/QuestSave.h"

#include <charconv>

#include <algorithm>
#include <utility>

#include "moa/gamestate/SaveText.h"

namespace moa::gamestate
{

namespace
{
using savetext::Document;
using savetext::Value;

/// The fields of the save record that all quests share (`MAQuestBase.SaveLoadQuestBaseContainer`).
constexpr std::array<std::string_view, 11> k_SharedFields {
    "m_id",
    "m_resourceReward",
    "m_giftReward",
    "m_nightCardReward",
    "m_status",
    "m_questGiver",
    "m_sectionFlowFileName",
    "m_sectionFlowFileNames",
    "m_hasSpawnedQuestGiver",
    "m_challengeText",
    "m_challengeSpriteName",
};

/// The longest text that the editor keeps for a field of a record type.
constexpr size_t k_SummaryLimit = 240;

constexpr std::array<std::string_view, 5> k_StatusNames {"Active", "InProgress", "Completed", "Invalid", "Intro"};

[[nodiscard]] std::string Text(const Document& document, const Value& record, std::string_view key)
{
	const auto* value = record.Find(key);
	return value != nullptr ? document.String(*value) : std::string {};
}

[[nodiscard]] std::vector<std::string> Texts(const Document& document, const Value& record, std::string_view key)
{
	std::vector<std::string> texts;
	if (const auto* list = record.Find(key); list != nullptr && list->IsList())
	{
		for (const auto& item : list->items)
		{
			texts.push_back(document.String(item));
		}
	}
	return texts;
}

[[nodiscard]] int32_t Integer(const Document& document, const Value& record, std::string_view key)
{
	const auto text = Text(document, record, key);
	int32_t value = 0;
	std::from_chars(text.data(), text.data() + text.size(), value);
	return value;
}

/// Find the list of quests in the root of the text.
Result<const Value*> QuestList(const Document& document)
{
	const auto* list = document.Root().Find("m_allQuests");
	if (!document.Root().IsObject() || list == nullptr || !list->IsList())
	{
		return MakeError("the quest save text has no m_allQuests list");
	}
	for (const auto& item : list->items)
	{
		if (!item.IsObject())
		{
			return MakeError("an item of m_allQuests is not an object");
		}
	}
	return list;
}
} // namespace

std::string_view QuestStatusName(QuestStatus status)
{
	return k_StatusNames.at(static_cast<size_t>(status));
}

std::optional<QuestStatus> ParseQuestStatus(std::string_view name)
{
	const auto found = std::ranges::find(k_StatusNames, name);
	if (found == k_StatusNames.end())
	{
		return std::nullopt;
	}
	return k_QuestStatuses.at(static_cast<size_t>(found - k_StatusNames.begin()));
}

Result<QuestSave> ParseQuestSave(std::string_view text)
{
	QuestSave save;
	if (text.empty())
	{
		return save;
	}
	const auto document = Document::Parse(text);
	if (!document)
	{
		return document.GetError();
	}
	const auto list = QuestList(*document);
	if (!list)
	{
		return list.GetError();
	}
	for (const auto& record : (*list)->items)
	{
		Quest quest {
		    .id = Text(*document, record, "m_id"),
		    .recordType = record.typeName,
		    .statusText = Text(*document, record, "m_status"),
		    .questGiver = Text(*document, record, "m_questGiver"),
		    .hasSpawnedQuestGiver = Integer(*document, record, "m_hasSpawnedQuestGiver"),
		    .sectionFlowFileName = Text(*document, record, "m_sectionFlowFileName"),
		    .sectionFlowFileNames = Texts(*document, record, "m_sectionFlowFileNames"),
		    .challengeText = Text(*document, record, "m_challengeText"),
		    .challengeSpriteName = Text(*document, record, "m_challengeSpriteName"),
		    .giftRewards = Texts(*document, record, "m_giftReward"),
		    .nightCardRewards = Texts(*document, record, "m_nightCardReward"),
		};
		quest.status = ParseQuestStatus(quest.statusText);
		if (const auto* rewards = record.Find("m_resourceReward"); rewards != nullptr && rewards->IsList())
		{
			quest.resourceRewards = rewards->items.size();
		}
		for (const auto& field : record.fields)
		{
			if (std::ranges::find(k_SharedFields, field.key) == k_SharedFields.end())
			{
				quest.recordFields.push_back(
				    {.key = field.key, .text = savetext::Summary(*document, field.value, k_SummaryLimit)});
			}
		}
		save.quests.push_back(std::move(quest));
	}
	return save;
}

Result<std::string> WriteQuestSave(std::string_view original, std::span<const QuestStatusEdit> edits)
{
	if (edits.empty())
	{
		return std::string(original);
	}
	const auto document = Document::Parse(original);
	if (!document)
	{
		return document.GetError();
	}
	const auto list = QuestList(*document);
	if (!list)
	{
		return list.GetError();
	}
	const auto& records = (*list)->items;
	savetext::Patch patch(*document);
	std::vector<bool> edited(records.size(), false);
	for (const auto& edit : edits)
	{
		if (edit.index >= records.size())
		{
			return MakeError("the quest {} is not in the save text", edit.index);
		}
		if (edited[edit.index])
		{
			return MakeError("the quest {} has more than one new status", edit.index);
		}
		edited[edit.index] = true;
		const auto name = std::string(QuestStatusName(edit.status));
		bool found = false;
		for (const auto& field : records[edit.index].fields)
		{
			if (field.key != "m_status" || !field.value.IsScalar())
			{
				continue;
			}
			found = true;
			if (document->String(field.value) != name)
			{
				patch.Replace(field.value, savetext::Encode(name));
			}
		}
		if (!found)
		{
			return MakeError("the quest {} has no m_status field", edit.index);
		}
	}
	return patch.Render();
}

} // namespace moa::gamestate
