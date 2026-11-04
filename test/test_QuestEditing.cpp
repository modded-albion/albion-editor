/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

// This test makes its own command system, so it can include the implementation.
#define LOCATOR_IMPLEMENTATIONS

#include <string>
#include <string_view>

#include <gtest/gtest.h>
#include <moa/gamestate/GameState.h>
#include <moa/gamestate/GameStateWriter.h>
#include <moa/gamestate/QuestSave.h>

#include "ECS/Archetypes/QuestArchetypes.h"
#include "ECS/Commands/QuestCommands.h"
#include "ECS/Components/Quests.h"
#include "ECS/Registry.h"
#include "ECS/Systems/Implementations/CommandSystem.h"
#include "Editor/MapSaver.h"
#include "Resources/ResourcesInterface.h"

using namespace moa;
using namespace entt::literals;
using gamestate::QuestStatus;

namespace
{
/// Two quests in the form of the game: the shared record, and a record type with the shared fields two times.
constexpr std::string_view k_Quests =
    ":<:m_allQuests:=::[::<:m_id:=:QuestA:.:m_status:=:Completed:.:m_questGiver:=::.::>::.::T:QuestB+SaveB:<:"
    "m_isEnabled:=:1:.:m_id:=:QuestB:.:m_status:=:Intro:.:m_questGiver:=:W1:.:m_id:=:QuestB:.:m_status:=:Intro:.:"
    "m_questGiver:=:W1:.::>::.::]::.::>::.:";

std::string GameStateText()
{
	return std::string("{\n    \"m_version\": 3,\n    \"m_questSaveData\": \"") + std::string(k_Quests) + "\"\n}\n";
}

gamestate::GameState Parse(std::string_view json)
{
	auto state = gamestate::ParseGameState(json);
	EXPECT_TRUE(state) << state.GetError().message;
	return std::move(*state);
}

entt::entity FindQuest(ecs::Registry& registry, std::string_view id)
{
	for (const auto& [entity, quest] : registry.View<const ecs::components::Quest>().each())
	{
		if (quest.id == id)
		{
			return entity;
		}
	}
	return entt::null;
}

/// Write the start map JSON with the quest edits of the registry, as the editor does for a save or an export.
std::string WriteWithQuestEdits(const std::string& json, const ecs::Registry& registry)
{
	const auto state = Parse(json);
	auto edited = gamestate::Unchanged(state);
	const auto edits = editor::CollectQuestEdits(registry);
	if (!edits.empty())
	{
		edited.questSaveData = *gamestate::WriteQuestSave(state.questSaveData, edits);
	}
	auto written = gamestate::WriteGameState(json, edited);
	EXPECT_TRUE(written) << written.GetError().message;
	return *written;
}
} // namespace

TEST(QuestEditing, TheCacheReadsTheQuestsOfAGameState)
{
	resources::QuestSaveCache cache;
	const auto state = Parse(GameStateText());
	auto quests = resources::LoadResource(cache, "quests"_hs, state);
	ASSERT_TRUE(quests);
	ASSERT_EQ(quests->quests.size(), 2u);
	EXPECT_EQ(quests->quests[1].recordType, "QuestB+SaveB");
	auto again = resources::LoadResource(cache, "quests"_hs, state);
	EXPECT_EQ(again.handle().get(), quests.handle().get());

	// A quest text that does not read gives an empty handle and no entry.
	auto broken = state;
	broken.questSaveData = ":<:m_allQuests:=:";
	EXPECT_FALSE(resources::LoadResource(cache, "broken"_hs, broken));
	EXPECT_FALSE(cache.contains("broken"_hs.value()));
}

TEST(QuestEditing, AStatusChangeIsOneEntryThatUndoReverses)
{
	ecs::Registry registry;
	auto save = gamestate::ParseQuestSave(k_Quests);
	ASSERT_TRUE(save);
	EXPECT_EQ(ecs::archetypes::CreateQuests(registry, *save), 2u);
	ecs::systems::CommandSystem commands(registry);
	const auto questB = FindQuest(registry, "QuestB");
	ASSERT_TRUE(questB != entt::null);
	EXPECT_EQ(registry.Get<ecs::components::Quest>(questB).sourceIndex, 1u);

	auto command = ecs::commands::MakeSetQuestStatus(registry, questB, QuestStatus::Active);
	ASSERT_TRUE(command) << command.GetError().message;
	commands.Execute(std::move(*command));
	EXPECT_EQ(registry.Get<ecs::components::Quest>(questB).status, QuestStatus::Active);
	ASSERT_EQ(commands.Descriptions().size(), 1u);
	EXPECT_EQ(commands.Descriptions()[0], "Set quest QuestB to Active");
	EXPECT_TRUE(commands.IsModified());

	EXPECT_TRUE(commands.Undo());
	EXPECT_EQ(registry.Get<ecs::components::Quest>(questB).status, QuestStatus::Intro);
	EXPECT_TRUE(commands.Redo());
	EXPECT_EQ(registry.Get<ecs::components::Quest>(questB).status, QuestStatus::Active);
}

TEST(QuestEditing, RefusesAnEditThatChangesNothing)
{
	ecs::Registry registry;
	ecs::archetypes::CreateQuests(registry, *gamestate::ParseQuestSave(k_Quests));
	EXPECT_FALSE(ecs::commands::MakeSetQuestStatus(registry, FindQuest(registry, "QuestA"), QuestStatus::Completed));
	EXPECT_FALSE(ecs::commands::MakeSetQuestStatus(registry, registry.Create(), QuestStatus::Active));
	EXPECT_FALSE(ecs::commands::MakeSetQuestStatus(registry, entt::null, QuestStatus::Active));
}

TEST(QuestEditing, TheSavedJsonChangesOnlyTheStatusOfTheEditedQuest)
{
	const auto json = GameStateText();
	ecs::Registry registry;
	ecs::archetypes::CreateQuests(registry, *gamestate::ParseQuestSave(Parse(json).questSaveData));
	ecs::systems::CommandSystem commands(registry);

	// With no edit, the JSON is the original, byte for byte.
	EXPECT_EQ(WriteWithQuestEdits(json, registry), json);

	auto command = ecs::commands::MakeSetQuestStatus(registry, FindQuest(registry, "QuestB"), QuestStatus::Completed);
	ASSERT_TRUE(command);
	commands.Execute(std::move(*command));
	auto expected = json;
	for (auto at = expected.find("m_status:=:Intro"); at != std::string::npos; at = expected.find("m_status:=:Intro"))
	{
		expected.replace(at, 16, "m_status:=:Completed");
	}
	EXPECT_EQ(WriteWithQuestEdits(json, registry), expected);

	// After an undo, the JSON is the original again.
	EXPECT_TRUE(commands.Undo());
	EXPECT_EQ(WriteWithQuestEdits(json, registry), json);
}

TEST(QuestEditing, AQuestWithAnUnknownStatusKeepsItsText)
{
	constexpr std::string_view text = ":<:m_allQuests:=::[::<:m_id:=:Q:.:m_status:=:Later:.::>::.::]::.::>::.:";
	auto save = gamestate::ParseQuestSave(text);
	ASSERT_TRUE(save);
	EXPECT_EQ(save->quests[0].statusText, "Later");
	EXPECT_FALSE(save->quests[0].status);
	ecs::Registry registry;
	ecs::archetypes::CreateQuests(registry, *save);
	EXPECT_TRUE(editor::CollectQuestEdits(registry).empty());
}
