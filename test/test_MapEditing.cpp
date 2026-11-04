/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

// This test makes its own command system, so it can include the implementation.
#define LOCATOR_IMPLEMENTATIONS

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <gtest/gtest.h>
#include <moa/gamestate/GameState.h>
#include <moa/gamestate/GameStateWriter.h>
#include <nlohmann/json.hpp>

#include "ECS/Archetypes/MapObjectArchetypes.h"
#include "ECS/Commands/Commands.h"
#include "ECS/Components/Editing.h"
#include "ECS/Components/MapObject.h"
#include "ECS/Components/MapObjects.h"
#include "ECS/Components/ObjectModel.h"
#include "ECS/Components/Transform.h"
#include "ECS/Registry.h"
#include "ECS/Systems/Implementations/CommandSystem.h"
#include "Editor/MapSaver.h"
#include "TestData.h"

using namespace moa;
using Ordered = nlohmann::ordered_json;

namespace
{
/// A small GameState with the keys of the game in the order of the game, and keys that the editor does not know.
constexpr auto k_GameState = R"({
    "m_header": 815991328,
    "m_version": 65540,
    "m_buildings": [
        {"m_buildingDesign": {"rid": 1000}, "m_name": "CottersHouse", "m_title": "Cotter", "m_setPiecePrefab": "",
         "m_x": -33.03504943847656, "m_z": 36.4727897644043, "m_direction": 507.0, "m_id": 43, "m_plantLevel": 2.5},
        {"m_buildingDesign": {"rid": 1001}, "m_name": "Mill", "m_title": "", "m_setPiecePrefab": "",
         "m_x": 10.0, "m_z": 20.0, "m_direction": 0.0, "m_id": 101, "m_plantLevel": 0.0}
    ],
    "m_decorations": [
        {"m_name": "Bench", "m_displayName": "A bench", "m_position": {"x": 1.5, "y": 2.0, "z": 3.25},
         "m_rotation": {"x": 0.0, "y": 90.0, "z": 0.0}, "m_scale": {"x": 1.0, "y": 1.0, "z": 1.0}, "m_health": 7}
    ],
    "m_namedPoints": [
        {"m_name": "Spawn", "m_position": {"x": 4.0, "y": 5.0}, "m_yRotation": 0.0, "m_subScene": ""}
    ],
    "m_buildHelpers": [
        {"m_wildBlockID": 333, "m_buildingID": 101, "m_padIndex": 5},
        {"m_wildBlockID": 334, "m_buildingID": 43, "m_padIndex": 1}
    ],
    "references": {"version": 2, "RefIds": [
        {"rid": 1000, "type": {"class": "GameState_Design"}, "data": {"m_design": "a|b"}},
        {"rid": 1001, "type": {"class": "GameState_Design"}, "data": {"m_design": "c|d"}}
    ]},
    "m_debug": [1, 2, 3]
})";

gamestate::GameState Parse(std::string_view json)
{
	auto state = gamestate::ParseGameState(json);
	EXPECT_TRUE(state) << (state ? "" : state.GetError().message);
	return state ? std::move(*state) : gamestate::GameState {};
}

Ordered Write(std::string_view original, const gamestate::EditedGameState& edited)
{
	auto json = gamestate::WriteGameState(original, edited);
	EXPECT_TRUE(json) << (json ? "" : json.GetError().message);
	return json ? Ordered::parse(*json) : Ordered();
}

/// Load the small GameState into a registry, as the editor does.
void Load(ecs::Registry& registry, const gamestate::GameState& state)
{
	ecs::archetypes::CreateMapObjects(registry, state);
}

entt::entity FindByName(ecs::Registry& registry, std::string_view name)
{
	for (const auto& [entity, object] : registry.View<const ecs::components::MapObject>().each())
	{
		if (object.name == name)
		{
			return entity;
		}
	}
	return entt::null;
}
} // namespace

// ---- The writer -------------------------------------------------------------------------------------------------

TEST(GameStateWriter, WritesTheOriginalWhenNothingChanged)
{
	const auto state = Parse(k_GameState);
	const auto written = Write(k_GameState, gamestate::Unchanged(state));
	const auto original = Ordered::parse(k_GameState);
	EXPECT_EQ(written, original);
	// The order of the keys stays the order of the original.
	EXPECT_EQ(written.begin().key(), "m_header");
	EXPECT_EQ(std::prev(written.end()).key(), "m_debug");
}

TEST(GameStateWriter, WritesOnlyTheChangedField)
{
	const auto state = Parse(k_GameState);
	auto edited = gamestate::Unchanged(state);
	edited.buildings[0].value.x = -40.0f;
	const auto written = Write(k_GameState, edited);
	auto expected = Ordered::parse(k_GameState);
	expected["m_buildings"][0]["m_x"] = -40.0f;
	EXPECT_EQ(written, expected);
}

TEST(GameStateWriter, DeletingABuildingRemovesItsBuildHelpers)
{
	const auto state = Parse(k_GameState);
	auto edited = gamestate::Unchanged(state);
	edited.buildings.erase(edited.buildings.begin() + 1); // The mill, id 101.
	const auto written = Write(k_GameState, edited);
	ASSERT_EQ(written["m_buildings"].size(), 1u);
	ASSERT_EQ(written["m_buildHelpers"].size(), 1u);
	EXPECT_EQ(written["m_buildHelpers"][0]["m_buildingID"], 43);
}

TEST(GameStateWriter, ACopiedBuildingGetsItsOwnDesign)
{
	const auto state = Parse(k_GameState);
	auto edited = gamestate::Unchanged(state);
	auto copy = edited.buildings[0];
	copy.sourceIndex = -1;
	copy.copyOf = 0;
	copy.value.id = 580;
	copy.value.x += 5.0f;
	edited.buildings.push_back(copy);
	const auto written = Write(k_GameState, edited);
	ASSERT_EQ(written["m_buildings"].size(), 3u);
	const auto& added = written["m_buildings"][2];
	EXPECT_EQ(added["m_id"], 580);
	EXPECT_EQ(added["m_plantLevel"], 2.5); // A field that the editor does not know comes from the original.
	EXPECT_EQ(added["m_buildingDesign"]["rid"], 1002);
	ASSERT_EQ(written["references"]["RefIds"].size(), 3u);
	EXPECT_EQ(written["references"]["RefIds"][2]["data"]["m_design"], "a|b");
	// The original keeps its own design.
	EXPECT_EQ(written["m_buildings"][0]["m_buildingDesign"]["rid"], 1000);
}

TEST(GameStateWriter, RefusesANewNamedPointWithTheNameOfAnother)
{
	const auto state = Parse(k_GameState);
	auto edited = gamestate::Unchanged(state);
	auto copy = edited.namedPoints[0];
	copy.sourceIndex = -1;
	copy.copyOf = 0;
	edited.namedPoints.push_back(copy);
	EXPECT_FALSE(gamestate::WriteGameState(k_GameState, edited));
}

TEST(GameStateWriter, RefusesBadInput)
{
	EXPECT_FALSE(gamestate::WriteGameState("not json", {}));
	const auto state = Parse(k_GameState);
	auto edited = gamestate::Unchanged(state);
	edited.buildings[0].sourceIndex = 99;
	EXPECT_FALSE(gamestate::WriteGameState(k_GameState, edited));
}

/// The start map of the game, when the cache has it. The test does not need the game data.
TEST(GameStateWriter, RealStartMapRoundTrip)
{
	const std::filesystem::path path = moa::test::ExtractedFolder() / "seedmoa.bytes";
	if (!std::filesystem::exists(path))
	{
		GTEST_SKIP() << "no extracted seedmoa at " << path.string();
	}
	std::ifstream file(path, std::ios::binary);
	const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
	const auto state = Parse(text);
	EXPECT_EQ(state.buildings.size(), 168u);
	EXPECT_EQ(Write(text, gamestate::Unchanged(state)), Ordered::parse(text));
}

// ---- The commands -----------------------------------------------------------------------------------------------

TEST(MapCommands, ADragIsOneEntryOfTheHistory)
{
	ecs::Registry registry;
	Load(registry, Parse(k_GameState));
	ecs::systems::CommandSystem commands(registry);
	const auto mill = FindByName(registry, "Mill");
	const std::vector<entt::entity> selection {mill};

	for (int frame = 0; frame < 5; ++frame)
	{
		commands.Execute(ecs::commands::MakeMove(registry, selection, {1.0f, 0.0f, 0.0f}, 7));
	}
	commands.EndMerge();
	EXPECT_EQ(commands.Descriptions().size(), 1u);
	EXPECT_FLOAT_EQ(registry.Get<ecs::components::Transform>(mill).position.x, 15.0f);

	EXPECT_TRUE(commands.Undo());
	EXPECT_FLOAT_EQ(registry.Get<ecs::components::Transform>(mill).position.x, 10.0f);
	EXPECT_TRUE(commands.Redo());
	EXPECT_FLOAT_EQ(registry.Get<ecs::components::Transform>(mill).position.x, 15.0f);

	// After the end of the drag, a new move is a new entry.
	commands.Execute(ecs::commands::MakeMove(registry, selection, {0.0f, 0.0f, 1.0f}, 7));
	EXPECT_EQ(commands.Descriptions().size(), 2u);
}

TEST(MapCommands, DeleteHidesTheObjectAndUndoBringsItBack)
{
	ecs::Registry registry;
	Load(registry, Parse(k_GameState));
	ecs::systems::CommandSystem commands(registry);
	const auto bench = FindByName(registry, "Bench");
	registry.Assign<ecs::components::Selected>(bench);

	commands.Execute(std::make_unique<ecs::commands::RemoveObjects>(std::vector<entt::entity> {bench}));
	EXPECT_TRUE(registry.Has<ecs::components::Removed>(bench));
	EXPECT_FALSE(registry.Has<ecs::components::Selected>(bench));
	const auto visible = registry.View<ecs::components::MapObject>(entt::exclude<ecs::components::Removed>);
	EXPECT_FALSE(visible.contains(bench));

	EXPECT_TRUE(commands.Undo());
	EXPECT_FALSE(registry.Has<ecs::components::Removed>(bench));
}

TEST(MapCommands, ACopyOfABuildingGetsANewId)
{
	ecs::Registry registry;
	Load(registry, Parse(k_GameState));
	ecs::systems::CommandSystem commands(registry);
	const auto cotter = FindByName(registry, "CottersHouse");
	const std::vector<entt::entity> selection {cotter};

	auto copies = ecs::commands::MakeCopies(registry, selection, {5.0f, 0.0f, 0.0f});
	ASSERT_TRUE(copies);
	auto* command = copies->get();
	commands.Execute(std::move(*copies));
	ASSERT_EQ(command->Copies().size(), 1u);
	const auto copy = command->Copies()[0];
	EXPECT_EQ(registry.Get<ecs::components::Building>(copy).id, 102); // The highest id was 101.
	EXPECT_EQ(registry.Get<ecs::components::Source>(copy).copyOf, 0);
	EXPECT_FLOAT_EQ(registry.Get<ecs::components::Transform>(copy).position.x, -33.03504943847656f + 5.0f);

	commands.Undo();
	EXPECT_TRUE(registry.Has<ecs::components::Removed>(copy));
	commands.Redo();
	EXPECT_FALSE(registry.Has<ecs::components::Removed>(copy));
}

TEST(MapCommands, ACopyOfANamedPointGetsANewName)
{
	ecs::Registry registry;
	Load(registry, Parse(k_GameState));
	ecs::systems::CommandSystem commands(registry);
	const std::vector<entt::entity> selection {FindByName(registry, "Spawn")};
	auto copies = ecs::commands::MakeCopies(registry, selection, {1.0f, 0.0f, 0.0f});
	ASSERT_TRUE(copies);
	auto* command = copies->get();
	commands.Execute(std::move(*copies));
	ASSERT_EQ(command->Copies().size(), 1u);
	EXPECT_EQ(registry.Get<ecs::components::MapObject>(command->Copies()[0]).name, "Spawn_1");
}

TEST(MapCommands, TheSaveMarkFollowsTheHistory)
{
	ecs::Registry registry;
	Load(registry, Parse(k_GameState));
	ecs::systems::CommandSystem commands(registry);
	const std::vector<entt::entity> selection {FindByName(registry, "Mill")};
	EXPECT_FALSE(commands.IsModified());
	commands.Execute(ecs::commands::MakeMove(registry, selection, {1.0f, 0.0f, 0.0f}, 0));
	EXPECT_TRUE(commands.IsModified());
	commands.MarkSaved();
	EXPECT_FALSE(commands.IsModified());
	commands.Undo();
	EXPECT_TRUE(commands.IsModified());
	commands.Redo();
	EXPECT_FALSE(commands.IsModified());
}

// ---- From the registry to the JSON --------------------------------------------------------------------------------

TEST(MapSaver, AMoveInTheEditorShowsInTheJson)
{
	const auto state = Parse(k_GameState);
	ecs::Registry registry;
	Load(registry, state);
	ecs::systems::CommandSystem commands(registry);
	const std::vector<entt::entity> selection {FindByName(registry, "Mill")};
	commands.Execute(ecs::commands::MakeMove(registry, selection, {2.0f, 0.0f, -3.0f}, 0));

	const auto written = Write(k_GameState, editor::CollectEdits(registry, state));
	EXPECT_EQ(written["m_buildings"][1]["m_x"], 12.0);
	EXPECT_EQ(written["m_buildings"][1]["m_z"], 17.0);

	// Load the written JSON again: the move is there.
	const auto again = Parse(written.dump());
	EXPECT_FLOAT_EQ(again.buildings[1].x, 12.0f);
	EXPECT_FLOAT_EQ(again.buildings[1].z, 17.0f);
}

TEST(MapSaver, NoEditGivesTheOriginalJson)
{
	const auto state = Parse(k_GameState);
	ecs::Registry registry;
	Load(registry, state);
	EXPECT_EQ(Write(k_GameState, editor::CollectEdits(registry, state)), Ordered::parse(k_GameState));
}

TEST(MapSaver, DeletedAndCopiedObjectsInTheJson)
{
	const auto state = Parse(k_GameState);
	ecs::Registry registry;
	Load(registry, state);
	ecs::systems::CommandSystem commands(registry);
	commands.Execute(std::make_unique<ecs::commands::RemoveObjects>(std::vector<entt::entity> {FindByName(registry, "Mill")}));
	const std::vector<entt::entity> bench {FindByName(registry, "Bench")};
	auto copies = ecs::commands::MakeCopies(registry, bench, {1.0f, 0.0f, 0.0f});
	ASSERT_TRUE(copies);
	commands.Execute(std::move(*copies));

	const auto written = Write(k_GameState, editor::CollectEdits(registry, state));
	EXPECT_EQ(written["m_buildings"].size(), 1u);
	EXPECT_EQ(written["m_buildHelpers"].size(), 1u);
	ASSERT_EQ(written["m_decorations"].size(), 2u);
	EXPECT_EQ(written["m_decorations"][1]["m_health"], 7);
	EXPECT_EQ(written["m_decorations"][1]["m_position"]["x"], 2.5);
}

// ---- New decorations ----------------------------------------------------------------------------------------------

TEST(MapCommands, APlacedDecorationIsOneEntryAndUndoRemovesIt)
{
	ecs::Registry registry;
	Load(registry, Parse(k_GameState));
	ecs::systems::CommandSystem commands(registry);
	auto command = ecs::commands::MakeAddDecoration({.name = "MA_Barrel",
	                                                 .prefab = "MA_Barrel",
	                                                 .displayName = "Barrel",
	                                                 .position = {10.0f, 2.5f, -4.0f},
	                                                 .yaw = 30.0f,
	                                                 .templateIndex = 0});
	const auto* added = command.get();
	commands.Execute(std::move(command));
	ASSERT_EQ(added->Added().size(), 1u);
	const auto entity = added->Added()[0];
	EXPECT_EQ(registry.Get<ecs::components::MapObject>(entity).kind, ecs::components::MapObjectKind::Decoration);
	EXPECT_EQ(registry.Get<ecs::components::Decoration>(entity).displayName, "Barrel");
	EXPECT_EQ(registry.Get<ecs::components::Appearance>(entity).prefab, "MA_Barrel");
	EXPECT_EQ(registry.Get<ecs::components::Source>(entity).index, -1);
	EXPECT_EQ(registry.Get<ecs::components::Source>(entity).copyOf, 0);
	EXPECT_FLOAT_EQ(registry.Get<ecs::components::Transform>(entity).rotation.y, 30.0f);
	EXPECT_EQ(commands.Descriptions().size(), 1u);

	commands.Undo();
	EXPECT_TRUE(registry.Has<ecs::components::Removed>(entity));
	commands.Redo();
	EXPECT_FALSE(registry.Has<ecs::components::Removed>(entity));
}

TEST(MapSaver, APlacedDecorationIsANewRecordAtTheEnd)
{
	const auto state = Parse(k_GameState);
	ecs::Registry registry;
	Load(registry, state);
	ecs::systems::CommandSystem commands(registry);
	commands.Execute(ecs::commands::MakeAddDecoration({.name = "MA_Barrel",
	                                                   .prefab = "MA_Barrel",
	                                                   .displayName = "Barrel",
	                                                   .position = {10.0f, 2.5f, -4.0f},
	                                                   .yaw = 30.0f,
	                                                   .templateIndex = 0}));
	const auto written = Write(k_GameState, editor::CollectEdits(registry, state));
	auto expected = Ordered::parse(k_GameState);
	// Only the list of decorations changes, and it gets one record at the end.
	ASSERT_EQ(written["m_decorations"].size(), 2u);
	EXPECT_EQ(written["m_decorations"][0], expected["m_decorations"][0]);
	const auto& record = written["m_decorations"][1];
	EXPECT_EQ(record["m_name"], "MA_Barrel");
	EXPECT_EQ(record["m_displayName"], "Barrel");
	EXPECT_EQ(record["m_position"]["x"], 10.0);
	EXPECT_EQ(record["m_position"]["y"], 2.5);
	EXPECT_EQ(record["m_position"]["z"], -4.0);
	EXPECT_EQ(record["m_rotation"]["y"], 30.0);
	EXPECT_EQ(record["m_health"], 7); // A field that the editor does not know comes from the record that it copies.
	expected["m_decorations"] = written["m_decorations"];
	EXPECT_EQ(written, expected);

	// Undo: the JSON is the original again.
	commands.Undo();
	EXPECT_EQ(Write(k_GameState, editor::CollectEdits(registry, state)), Ordered::parse(k_GameState));
}

TEST(GameState, ANewDecorationCopiesARecordWithNoStateOfItsOwn)
{
	std::vector<gamestate::Decoration> decorations(4);
	decorations[0].name = "MA_Barrel";
	decorations[0].impactCount = 3; // Hit: not a good copy.
	decorations[1].name = "MA_Crate";
	decorations[2].name = "MA_Barrel";
	decorations[3].name = "MA_Barrel";
	EXPECT_EQ(gamestate::DecorationTemplateIndex(decorations, "MA_Barrel"), 2);
	// A name that is not in the map takes the first plain record.
	EXPECT_EQ(gamestate::DecorationTemplateIndex(decorations, "MA_Bench"), 1);
	decorations[2].derivedStateRid = 1005;
	decorations[3].lockedInPlaceState = 2;
	EXPECT_EQ(gamestate::DecorationTemplateIndex(decorations, "MA_Barrel"), 1);
	EXPECT_EQ(gamestate::DecorationTemplateIndex({}, "MA_Barrel"), -1);
}
