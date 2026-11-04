/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>
#include <moa/gamestate/GameState.h>
#include <moa/gamestate/GameStateWriter.h>
#include <moa/gamestate/QuestSave.h>
#include <moa/gamestate/SaveText.h>

#include "TestData.h"

using namespace moa;
namespace savetext = moa::gamestate::savetext;

namespace
{
/// Two quests in the form of the game: a quest with the shared record, and a quest with its own record type. The
/// record type has the shared fields two times, as the game writes them.
constexpr std::string_view k_Shared = ":.:m_resourceReward:=::[::]::.:m_giftReward:=::[:Gift1:.::]::.:m_nightCardReward:=::["
                                      "::]::.:m_status:=:Intro:.:m_questGiver:=:W1:.:m_sectionFlowFileName:=::.:"
                                      "m_sectionFlowFileNames:=::[::]::.:m_hasSpawnedQuestGiver:=:1:.:m_challengeText:=::"
                                      ".:m_challengeSpriteName:=::.:";

std::string QuestText()
{
	std::string text = ":<:m_allQuests:=::[::<:m_id:=:MAQuestWoodChopping:.:m_resourceReward:=::[::]::.:m_giftReward:="
	                   "::[::]::.:m_nightCardReward:=::[::]::.:m_status:=:Completed:.:m_questGiver:=::.:"
	                   "m_sectionFlowFileName:=::.:m_sectionFlowFileNames:=::[:Flows[47]Quests[47]QuestWoodChopping:.::"
	                   "]::.:m_hasSpawnedQuestGiver:=:0:.:m_challengeText:=::.:m_challengeSpriteName:=::.::>::.::T:"
	                   "MAQuestPirate+SaveLoadQuestPirateContainer:<:m_isEnabled:=:0:.:m_stones:=::[::<:m_stoneNum:=:7:"
	                   ".:m_position:=::<:x:=:-198.2141:.:y:=:110.3121:.:z:=:-32.72268:.::>::.::>::.::]::.:m_id:=:"
	                   "MAQuestPirate";
	text += k_Shared;
	text += "m_id:=:MAQuestPirate";
	text += k_Shared;
	text += ":>::.::]::.::>::.:";
	return text;
}

/// The text of a GameState JSON with a quest save text, in the layout of the game.
std::string GameStateText(std::string_view quests)
{
	return std::string("{\n    \"m_version\": 1,\n    \"m_questSaveData\": \"") + std::string(quests) +
	       "\",\n    \"m_lipSyncSaveData\": \":<:m_lipSyncers:=::[::]::.::>::.:\"\n}\n";
}

std::string ReadFile(const std::filesystem::path& path)
{
	std::ifstream file(path, std::ios::binary);
	return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

const std::filesystem::path k_Extracted = moa::test::ExtractedFolder();

} // namespace

// ---- The text form of the serializer ------------------------------------------------------------------------------

TEST(SaveText, ReadsObjectsListsAndTypes)
{
	const auto text = QuestText();
	auto document = savetext::Document::Parse(text);
	ASSERT_TRUE(document) << document.GetError().message;
	const auto& root = document->Root();
	ASSERT_TRUE(root.IsObject());
	const auto* quests = root.Find("m_allQuests");
	ASSERT_NE(quests, nullptr);
	ASSERT_TRUE(quests->IsList());
	ASSERT_EQ(quests->items.size(), 2u);
	EXPECT_EQ(quests->items[0].typeName, "");
	EXPECT_EQ(quests->items[1].typeName, "MAQuestPirate+SaveLoadQuestPirateContainer");
	EXPECT_TRUE(document->Span(quests->items[1]).starts_with(":T:MAQuestPirate+"));
	EXPECT_TRUE(document->Span(quests->items[1]).ends_with(":>:"));
	const auto* flows = quests->items[0].Find("m_sectionFlowFileNames");
	ASSERT_NE(flows, nullptr);
	ASSERT_EQ(flows->items.size(), 1u);
	EXPECT_EQ(document->String(flows->items[0]), "Flows/Quests/QuestWoodChopping");
	const auto* stones = quests->items[1].Find("m_stones");
	ASSERT_NE(stones, nullptr);
	EXPECT_EQ(savetext::Summary(*document, *stones, 200),
	          "[{m_stoneNum: 7, m_position: {x: -198.2141, y: 110.3121, z: -32.72268}}]");
	EXPECT_EQ(savetext::Summary(*document, *stones, 10), "[{m_stoneN...");
}

TEST(SaveText, FindGivesTheLastFieldWithTheKey)
{
	constexpr std::string_view text = ":<:a:=:1:.:a:=:2:.::>::.:";
	auto document = savetext::Document::Parse(text);
	ASSERT_TRUE(document);
	EXPECT_EQ(document->String(*document->Root().Find("a")), "2");
	EXPECT_EQ(document->Root().Find("b"), nullptr);
}

TEST(SaveText, RefusesBadText)
{
	for (const std::string_view text : {"", ":<:a:=:1:.:", ":<:a:=:1::>::.:", ":[:1:.:", ":<:a:=:1:.::>::.:x", ":<:a:.:"})
	{
		EXPECT_FALSE(savetext::Document::Parse(text)) << text;
	}
	// A deep nest gives an error, not a crash.
	std::string deep;
	for (int i = 0; i < 1000; ++i)
	{
		deep += ":[:";
	}
	EXPECT_FALSE(savetext::Document::Parse(deep));
}

TEST(SaveText, EncodesAndDecodesAsTheGame)
{
	EXPECT_EQ(savetext::Encode("Flows/Quests A_1"), "Flows[47]Quests A_1");
	EXPECT_EQ(savetext::Encode("a:b.c-d"), "a[58]b[46]c[45]d");
	// Characters outside ASCII become UTF-16 codes; a character outside the first plane becomes two codes.
	EXPECT_EQ(savetext::Encode("\xC3\xA9"), "[233]");
	EXPECT_EQ(savetext::Encode("\xF0\x9F\x98\x80"), "[55357][56832]");
	for (const std::string_view text : {"Flows/Quests A_1", "a:b.c-d [x]", "\xC3\xA9", "\xF0\x9F\x98\x80", ""})
	{
		EXPECT_EQ(savetext::Decode(savetext::Encode(text)), text);
	}
	// A bracket with no valid code stays as it is.
	EXPECT_EQ(savetext::Decode("[x] [12"), "[x] [12");
}

TEST(SaveText, APatchChangesOnlyItsSpan)
{
	const auto text = QuestText();
	auto document = savetext::Document::Parse(text);
	ASSERT_TRUE(document);
	EXPECT_EQ(savetext::Patch(*document).Render(), text);
	const auto* quests = document->Root().Find("m_allQuests");
	savetext::Patch patch(*document);
	patch.Replace(*quests->items[0].Find("m_status"), "Active");
	const auto written = patch.Render();
	EXPECT_EQ(written.size() + 3, text.size());
	EXPECT_NE(written.find(":m_status:=:Active:.:m_questGiver:=::.:m_sectionFlowFileName"), std::string::npos);
}

// ---- Quests -------------------------------------------------------------------------------------------------------

TEST(QuestSave, ReadsTheQuests)
{
	auto save = gamestate::ParseQuestSave(QuestText());
	ASSERT_TRUE(save) << save.GetError().message;
	ASSERT_EQ(save->quests.size(), 2u);
	const auto& wood = save->quests[0];
	EXPECT_EQ(wood.id, "MAQuestWoodChopping");
	EXPECT_EQ(wood.recordType, "");
	EXPECT_EQ(wood.status, gamestate::QuestStatus::Completed);
	EXPECT_EQ(wood.sectionFlowFileNames, std::vector<std::string> {"Flows/Quests/QuestWoodChopping"});
	EXPECT_TRUE(wood.recordFields.empty());
	const auto& pirate = save->quests[1];
	EXPECT_EQ(pirate.id, "MAQuestPirate");
	EXPECT_EQ(pirate.status, gamestate::QuestStatus::Intro);
	EXPECT_EQ(pirate.questGiver, "W1");
	EXPECT_EQ(pirate.hasSpawnedQuestGiver, 1);
	EXPECT_EQ(pirate.giftRewards, std::vector<std::string> {"Gift1"});
	ASSERT_EQ(pirate.recordFields.size(), 2u);
	EXPECT_EQ(pirate.recordFields[0].key, "m_isEnabled");
	EXPECT_EQ(pirate.recordFields[0].text, "0");
	EXPECT_EQ(pirate.recordFields[1].key, "m_stones");
}

TEST(QuestSave, StatusNames)
{
	for (const auto status : gamestate::k_QuestStatuses)
	{
		EXPECT_EQ(gamestate::ParseQuestStatus(gamestate::QuestStatusName(status)), status);
	}
	EXPECT_FALSE(gamestate::ParseQuestStatus("Last"));
	EXPECT_FALSE(gamestate::ParseQuestStatus(""));
}

TEST(QuestSave, AnEmptyTextHasNoQuests)
{
	auto save = gamestate::ParseQuestSave("");
	ASSERT_TRUE(save);
	EXPECT_TRUE(save->quests.empty());
	EXPECT_FALSE(gamestate::ParseQuestSave(":<:m_other:=:1:.::>::.:"));
}

TEST(QuestSave, NoEditGivesTheSameText)
{
	const auto text = QuestText();
	auto written = gamestate::WriteQuestSave(text, {});
	ASSERT_TRUE(written);
	EXPECT_EQ(*written, text);
	// A status that does not change keeps the text too.
	const std::array same {gamestate::QuestStatusEdit {.index = 1, .status = gamestate::QuestStatus::Intro}};
	written = gamestate::WriteQuestSave(text, same);
	ASSERT_TRUE(written);
	EXPECT_EQ(*written, text);
}

TEST(QuestSave, ANewStatusChangesEachStatusFieldOfTheQuest)
{
	const auto text = QuestText();
	const std::array edits {gamestate::QuestStatusEdit {.index = 1, .status = gamestate::QuestStatus::Completed}};
	auto written = gamestate::WriteQuestSave(text, edits);
	ASSERT_TRUE(written) << written.GetError().message;
	// Both copies of the shared fields change from Intro to Completed; nothing else changes.
	std::string expected = text;
	for (auto at = expected.find("m_status:=:Intro"); at != std::string::npos; at = expected.find("m_status:=:Intro"))
	{
		expected.replace(at, 16, "m_status:=:Completed");
	}
	EXPECT_EQ(*written, expected);
	auto save = gamestate::ParseQuestSave(*written);
	ASSERT_TRUE(save);
	EXPECT_EQ(save->quests[0].status, gamestate::QuestStatus::Completed);
	EXPECT_EQ(save->quests[1].status, gamestate::QuestStatus::Completed);
	EXPECT_EQ(save->quests[1].recordFields.size(), 2u);
}

TEST(QuestSave, RefusesBadEdits)
{
	const auto text = QuestText();
	const std::array outside {gamestate::QuestStatusEdit {.index = 2, .status = gamestate::QuestStatus::Active}};
	EXPECT_FALSE(gamestate::WriteQuestSave(text, outside));
	const std::array twice {gamestate::QuestStatusEdit {.index = 0, .status = gamestate::QuestStatus::Active},
	                        gamestate::QuestStatusEdit {.index = 0, .status = gamestate::QuestStatus::Intro}};
	EXPECT_FALSE(gamestate::WriteQuestSave(text, twice));
}

TEST(QuestSave, TheGameStateWriterChangesOnlyTheQuestText)
{
	const auto quests = QuestText();
	const auto json = GameStateText(quests);
	auto state = gamestate::ParseGameState(json);
	ASSERT_TRUE(state) << state.GetError().message;
	EXPECT_EQ(state->questSaveData, quests);
	auto unchanged = gamestate::WriteGameState(json, gamestate::Unchanged(*state));
	ASSERT_TRUE(unchanged);
	EXPECT_EQ(*unchanged, json);

	const std::array edits {gamestate::QuestStatusEdit {.index = 0, .status = gamestate::QuestStatus::Active}};
	auto edited = gamestate::Unchanged(*state);
	edited.questSaveData = *gamestate::WriteQuestSave(quests, edits);
	auto written = gamestate::WriteGameState(json, edited);
	ASSERT_TRUE(written) << written.GetError().message;
	auto expected = json;
	const auto at = expected.find("m_status:=:Completed");
	expected.replace(at, 20, "m_status:=:Active");
	EXPECT_EQ(*written, expected);
}

// ---- The data of the game, where the extracted files are ----------------------------------------------------------

TEST(QuestSaveRealData, TheStartMapQuestsReadAndWriteBack)
{
	const auto path = k_Extracted / "seedmoa.bytes";
	if (!std::filesystem::exists(path))
	{
		GTEST_SKIP() << "no extracted seedmoa";
	}
	const auto json = ReadFile(path);
	auto state = gamestate::ParseGameState(json);
	ASSERT_TRUE(state);
	auto save = gamestate::ParseQuestSave(state->questSaveData);
	ASSERT_TRUE(save) << save.GetError().message;
	EXPECT_EQ(save->quests.size(), 23u);
	EXPECT_TRUE(std::ranges::all_of(save->quests, [](const auto& quest) { return quest.status.has_value(); }));

	// A new status for one quest changes only the bytes of its status words in the JSON.
	const auto index =
	    static_cast<size_t>(std::ranges::find(save->quests, "MAQuestPirate", &gamestate::Quest::id) - save->quests.begin());
	ASSERT_LT(index, save->quests.size());
	ASSERT_EQ(save->quests[index].status, gamestate::QuestStatus::Active);
	const std::array edits {gamestate::QuestStatusEdit {.index = index, .status = gamestate::QuestStatus::Intro}};
	auto edited = gamestate::Unchanged(*state);
	edited.questSaveData = *gamestate::WriteQuestSave(state->questSaveData, edits);
	auto written = gamestate::WriteGameState(json, edited);
	ASSERT_TRUE(written) << written.GetError().message;
	// "Active" becomes "Intro" two times: the text is 2 bytes shorter, and only the quest text changes.
	ASSERT_EQ(written->size() + 2, json.size());
	auto expected = json;
	expected.replace(json.find(state->questSaveData), state->questSaveData.size(), *edited.questSaveData);
	EXPECT_TRUE(*written == expected);
	auto reread = gamestate::ParseQuestSave(gamestate::ParseGameState(*written)->questSaveData);
	ASSERT_TRUE(reread);
	for (size_t i = 0; i < save->quests.size(); ++i)
	{
		EXPECT_EQ(reread->quests[i].status, i == index ? gamestate::QuestStatus::Intro : save->quests[i].status);
		EXPECT_EQ(reread->quests[i].recordFields.size(), save->quests[i].recordFields.size());
	}
}
