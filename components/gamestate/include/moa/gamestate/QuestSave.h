/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <array>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <moa/common/Result.h>

namespace moa::gamestate
{

/// The status of a quest (`MAQuestBase.QuestStatus`). The save text gives the name of the value.
enum class QuestStatus : uint8_t
{
	Active,
	InProgress,
	Completed,
	Invalid,
	Intro,
};

/// The statuses in the order of their values in the game.
constexpr std::array k_QuestStatuses {QuestStatus::Active, QuestStatus::InProgress, QuestStatus::Completed,
                                      QuestStatus::Invalid, QuestStatus::Intro};

[[nodiscard]] std::string_view QuestStatusName(QuestStatus status);
[[nodiscard]] std::optional<QuestStatus> ParseQuestStatus(std::string_view name);

/// A field of a quest that the editor shows but does not change: its key and a short text of its value.
struct QuestField
{
	std::string key;
	std::string text;
};

/// The saved state of one quest: one item of `m_allQuests` in the `m_questSaveData` text of a GameState.
struct Quest
{
	std::string id; ///< The quest in the scene that this state is for (`m_id`).
	/// The type of the save record, for example `MAQuestPirate+SaveLoadQuestPirateContainer`, or empty for the record
	/// that all quests share.
	std::string recordType;
	std::string statusText;            ///< The status as the text gives it.
	std::optional<QuestStatus> status; ///< The status, if the text is a known name.
	std::string questGiver;            ///< The text of `m_questGiver`.
	int32_t hasSpawnedQuestGiver = 0;
	std::string sectionFlowFileName;
	std::vector<std::string> sectionFlowFileNames;
	std::string challengeText;
	std::string challengeSpriteName;
	size_t resourceRewards = 0;
	std::vector<std::string> giftRewards;
	std::vector<std::string> nightCardRewards;
	/// The fields of the record type that the shared record does not have, in the order of the text.
	std::vector<QuestField> recordFields;
};

/// The saved quests of a GameState (`m_questSaveData`).
struct QuestSave
{
	std::vector<Quest> quests;
};

/// Read the `m_questSaveData` text of a GameState. An empty text gives no quests.
[[nodiscard]] Result<QuestSave> ParseQuestSave(std::string_view text);

/// A new status for the quest at an index of `QuestSave::quests`.
struct QuestStatusEdit
{
	size_t index = 0;
	QuestStatus status = QuestStatus::Active;
};

/// Write the `m_questSaveData` text with new statuses. Only the status values that change get new text; all other
/// text stays as it is. A record type has the fields of the shared record two times, so the writer changes each
/// `m_status` field of the quest.
[[nodiscard]] Result<std::string> WriteQuestSave(std::string_view original, std::span<const QuestStatusEdit> edits);

} // namespace moa::gamestate
