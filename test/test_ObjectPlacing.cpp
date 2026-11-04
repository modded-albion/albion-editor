/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

// This test makes its own command system, so it can include the implementation.
#define LOCATOR_IMPLEMENTATIONS

#include <algorithm>
#include <string>
#include <vector>

#include <gtest/gtest.h>
#include <moa/gamestate/GameState.h>
#include <moa/gamestate/GameStateWriter.h>
#include <moa/gamestate/MapCheck.h>
#include <moa/gamestate/ObjectCatalogue.h>
#include <nlohmann/json.hpp>

#include "ECS/Archetypes/MapObjectArchetypes.h"
#include "ECS/Archetypes/PopulationArchetypes.h"
#include "ECS/Commands/Commands.h"
#include "ECS/Components/Editing.h"
#include "ECS/Components/MapObject.h"
#include "ECS/Components/MapObjects.h"
#include "ECS/Components/ObjectModel.h"
#include "ECS/Components/Placement.h"
#include "ECS/Components/Transform.h"
#include "ECS/Registry.h"
#include "ECS/Systems/Implementations/CommandSystem.h"
#include "Editor/ExportCheck.h"
#include "Editor/MapSaver.h"
#include "Editor/Placing.h"

using namespace moa;
using Ordered = nlohmann::ordered_json;
using gamestate::CheckLevel;
using gamestate::ObjectKind;
using MapObjectKind = ecs::components::MapObjectKind;

namespace
{
/// A small GameState with one object of each kind that the editor can add, in the form of the game.
constexpr auto k_GameState = R"({
    "m_version": 65540,
    "m_roadPieces": [{}, {}],
    "m_buildings": [
        {"m_buildingDesign": {"rid": 1000}, "m_name": "CottersHouse", "m_title": "", "m_setPiecePrefab": "",
         "m_x": 0.0, "m_z": 0.0, "m_direction": 0.0, "m_id": 43, "m_cachedWidth": 2, "m_cachedHeight": 2,
         "m_lastWildBlocks": [426]},
        {"m_buildingDesign": {"rid": 1001}, "m_name": "", "m_title": "", "m_setPiecePrefab": "",
         "m_x": 20.0, "m_z": 0.0, "m_direction": 0.0, "m_id": 44, "m_cachedWidth": 1, "m_cachedHeight": 1,
         "m_lastWildBlocks": []},
        {"m_buildingDesign": {"rid": 1002}, "m_name": "QuestTable", "m_title": "", "m_setPiecePrefab": "QuestTableV3",
         "m_x": 40.0, "m_z": 0.0, "m_direction": 90.0, "m_id": 260, "m_cachedWidth": 0, "m_cachedHeight": 0,
         "m_lastWildBlocks": []},
        {"m_buildingDesign": {"rid": 1003}, "m_name": "", "m_title": "", "m_setPiecePrefab": "",
         "m_x": 60.0, "m_z": 0.0, "m_direction": 0.0, "m_id": 45, "m_cachedWidth": 1, "m_cachedHeight": 1,
         "m_lastWildBlocks": []}
    ],
    "m_decorations": [
        {"m_name": "MA_Barrel", "m_displayName": "Barrel", "m_position": {"x": 1.0, "y": 2.0, "z": 3.0},
         "m_rotation": {"x": 0.0, "y": 0.0, "z": 0.0}, "m_scale": {"x": 1.0, "y": 1.0, "z": 1.0}, "m_health": 1.0,
         "m_impactCount": 0, "m_lockedInPlaceState": 1, "m_derrivedState": {"rid": -2}}
    ],
    "m_namedPoints": [
        {"m_name": "CaveInside", "m_position": {"x": 1.0, "y": 1.0}, "m_yRotation": 0.0, "m_spawnedGroupID": 4,
         "m_spawnedNestID": -1, "m_daySpawnedGroupDied": -1, "m_subScene": "Cave1"},
        {"m_name": "BanditSpawn_1", "m_position": {"x": 4.0, "y": 5.0}, "m_yRotation": 0.0, "m_spawnedGroupID": 7,
         "m_spawnedNestID": 260, "m_daySpawnedGroupDied": 3, "m_subScene": ""}
    ],
    "m_grotesques": [
        {"m_prefab": "MA_Grotesque", "m_explodeSaveId": "Grotesque_1", "m_position": {"x": 1.0, "y": 2.0, "z": 3.0},
         "m_rotation": 10.0, "m_isDestroyed": 1},
        {"m_prefab": "MA_Grotesque_Dragon", "m_explodeSaveId": "Grotesque_2", "m_position": {"x": 1.0, "y": 2.0, "z": 3.0},
         "m_rotation": 10.0, "m_isDestroyed": 0}
    ],
    "m_wildBlocks": [
        {"m_id": 426, "m_blockDesign": "1|MA_Beacon_3@|0|", "m_position": {"x": 1.0, "y": 2.0, "z": 3.0},
         "m_rotation": {"x": 12.0, "y": 47.0, "z": 187.0}, "m_velocity": {"x": 0.25, "y": 0.0, "z": 0.5},
         "m_angularVelocity": {"x": 0.5, "y": 0.0, "z": 0.0}, "m_doNotAllowDelete": true,
         "m_componentIds": {"m_keys": [0], "m_values": [{"m_array": [512]}]}, "m_plantLevel": 0.5,
         "m_hasEverBeenUnlocked": true}
    ],
    "m_nextWildBlockId": 711,
    "m_highestComponentId": 512,
    "m_maComponentData": {"m_keys": [57, 519, 513], "m_values": [
        {"m_uid": 57, "m_blockIndex": 2, "m_componentType": "BCEntrance", "m_blockName": "MA_WorkerHouse_Door_A",
         "m_saveString": ":T:BCEntrance:<:m_stock:=::<:m_items:=::[::<:m_carriableResourceName:=:Timber:.::>::.::]::.::>::.::>::.:",
         "m_loadSeedData": true},
        {"m_uid": 519, "m_blockIndex": 0, "m_componentType": "BCResourceNeededRepair", "m_blockName": "",
         "m_saveString": "", "m_loadSeedData": false},
        {"m_uid": 513, "m_blockIndex": 0, "m_componentType": "BCResourceNeededRepair", "m_blockName": "",
         "m_saveString": "", "m_loadSeedData": false}]},
    "m_terrainPopulationState": {"m_deletes": [1310730, 99]},
    "references": {"version": 2, "RefIds": [
        {"rid": 1000, "type": {"class": "GameState_Design"},
         "data": {"m_design": "2|MABase2x2@|MA_WorkerHouse_Door_A@|1|1.1.0.2.0|",
                  "m_componentIds": {"m_keys": [1, 2], "m_values": [{"m_array": [0]}, {"m_array": [57]}]}}},
        {"rid": 1001, "type": {"class": "GameState_Design"},
         "data": {"m_design": "2|MABase2x2@|MA_WorkerHouse_Door_A@|1|1.1.0.2.0|",
                  "m_componentIds": {"m_keys": [], "m_values": []}}},
        {"rid": 1002, "type": {"class": "GameState_Design"}, "data": {"m_design": ""}},
        {"rid": 1003, "type": {"class": "GameState_Design"},
         "data": {"m_design": "1|Factory_Input@|0|", "m_componentIds": {"m_keys": [0], "m_values": [{"m_array": [77]}]}}}
    ]}
})";

constexpr auto k_Blocks = R"([
    {"id": "a1", "m_prefabName": "MA_Plinth", "m_displayName": "Plinth", "m_buildingPartType": "", "m_prefabPath": "_MA/Base"},
    {"id": "a2", "m_prefabName": "MA_WorkerHouse_Door_A", "m_displayName": "Door", "m_buildingPartType": "NGHouse",
     "m_prefabPath": "_MA/Door"},
    {"id": "a3", "m_prefabName": "MA_Beacon_3", "m_displayName": "Beacon", "m_buildingPartType": "", "m_prefabPath": "_MA/B"}
])";

gamestate::GameState Parse()
{
	auto state = gamestate::ParseGameState(k_GameState);
	EXPECT_TRUE(state) << (state ? "" : state.GetError().message);
	return state ? std::move(*state) : gamestate::GameState {};
}

std::vector<gamestate::BlockInfo> Blocks()
{
	auto blocks = gamestate::ParseBlockInfo(k_Blocks);
	EXPECT_TRUE(blocks);
	return blocks ? std::move(*blocks) : std::vector<gamestate::BlockInfo> {};
}

std::vector<gamestate::DecorationInfo> Decorations()
{
	return {{.name = "MA_Barrel",
	         .prefabName = "MA_Barrel",
	         .displayName = "Barrel",
	         .description = {},
	         .type = "Throwable",
	         .onDecorationStrip = true},
	        {.name = "MA_Bench",
	         .prefabName = "MA_Bench",
	         .displayName = "Bench",
	         .description = {},
	         .type = "Aesthetic",
	         .onDecorationStrip = true}};
}

gamestate::ObjectCatalogue Catalogue(const gamestate::GameState& state)
{
	const auto blocks = Blocks();
	const auto decorations = Decorations();
	return gamestate::MakeObjectCatalogue(state, decorations, blocks);
}

Ordered Write(const gamestate::EditedGameState& edited)
{
	auto json = gamestate::WriteGameState(k_GameState, edited);
	EXPECT_TRUE(json) << (json ? "" : json.GetError().message);
	return json ? Ordered::parse(*json) : Ordered();
}

std::vector<const gamestate::CatalogueEntry*> OfKind(const gamestate::ObjectCatalogue& catalogue, ObjectKind kind)
{
	std::vector<const gamestate::CatalogueEntry*> entries;
	for (const auto& entry : catalogue.entries)
	{
		if (entry.kind == kind)
		{
			entries.push_back(&entry);
		}
	}
	return entries;
}

/// Place one object of a catalogue entry with the commands, as a click in the 3D view does.
entt::entity Place(ecs::systems::CommandSystem& commands, const gamestate::CatalogueEntry& entry, glm::vec3 position)
{
	ecs::components::Placement placement;
	editor::Pick(placement, entry);
	auto command = ecs::commands::MakeAddObject(editor::MakeNewObject(placement, position));
	EXPECT_TRUE(command);
	if (!command)
	{
		return entt::null;
	}
	const auto* added = command->get();
	commands.Execute(std::move(*command));
	return added->Added().empty() ? entt::null : added->Added()[0];
}
} // namespace

// ---- The tables of the game -------------------------------------------------------------------------------------

TEST(ObjectCatalogue, ReadsTheBlockTable)
{
	const auto blocks = Blocks();
	ASSERT_EQ(blocks.size(), 3u);
	EXPECT_EQ(blocks[1].id, "MA_WorkerHouse_Door_A");
	EXPECT_EQ(blocks[1].displayName, "Door");
	EXPECT_EQ(blocks[1].partType, "NGHouse");
	EXPECT_EQ(blocks[1].prefabPath, "_MA/Door");
	EXPECT_FALSE(gamestate::ParseBlockInfo("{}"));
	EXPECT_FALSE(gamestate::ParseBlockInfo(R"([{"m_displayName": "no name"}])"));
}

TEST(ObjectCatalogue, ReadsTheBlocksOfADesign)
{
	EXPECT_EQ(gamestate::DesignBlockIds("2|MABase2x2@|MA_Door@x|1|1.1.0.2.0|"),
	          (std::vector<std::string> {"MABase2x2", "MA_Door"}));
	EXPECT_EQ(gamestate::DesignBlockIds("1|MA_Beacon_3@|0|"), (std::vector<std::string> {"MA_Beacon_3"}));
	EXPECT_TRUE(gamestate::DesignBlockIds("").empty());
	EXPECT_TRUE(gamestate::DesignBlockIds("x|a@|").empty());
	EXPECT_EQ(gamestate::SingleBlockDesign("MA_Beacon_3"), "1|MA_Beacon_3@|0|");
	const auto bases = gamestate::BaseBlockIds();
	EXPECT_EQ(bases.size(), 29u);
	EXPECT_EQ(bases.front(), "MABase1x1");
	EXPECT_NE(std::ranges::find(bases, "MABase3x2"), bases.end());
	EXPECT_EQ(bases.back(), "MABase15x15");
}

TEST(ObjectCatalogue, ListsEachKindFromTheTablesAndTheStartMap)
{
	const auto state = Parse();
	const auto catalogue = Catalogue(state);

	// Decorations: every row of the table that has a record to copy.
	const auto decorations = OfKind(catalogue, ObjectKind::Decoration);
	ASSERT_EQ(decorations.size(), 2u);
	EXPECT_EQ(decorations[1]->name, "MA_Bench");
	EXPECT_EQ(decorations[1]->templateIndex, 0);
	EXPECT_TRUE(catalogue.decorationNames.contains("MA_Bench"));

	// Buildings: one entry for each different design or set piece. The two houses share one design.
	const auto buildings = OfKind(catalogue, ObjectKind::Building);
	ASSERT_EQ(buildings.size(), 3u);
	EXPECT_EQ(buildings[0]->displayName, "CottersHouse (43)");
	EXPECT_EQ(buildings[0]->group, "House");
	EXPECT_EQ(buildings[1]->prefab, "QuestTableV3");
	EXPECT_EQ(buildings[1]->group, "Set piece");
	EXPECT_EQ(buildings[1]->templateIndex, 2);
	EXPECT_EQ(buildings[2]->displayName, "Factory_Input (45)"); // A block that is not in the table shows its id.
	EXPECT_TRUE(catalogue.setPieces.contains("QuestTableV3"));
	// The game adds the base blocks to its table: a check does not report them.
	EXPECT_TRUE(catalogue.blockIds.contains("MABase2x2"));

	// A named point copies a point of the main map, not a point of a sub-scene.
	const auto points = OfKind(catalogue, ObjectKind::NamedPoint);
	ASSERT_EQ(points.size(), 1u);
	EXPECT_EQ(points[0]->templateIndex, 1);

	// Grotesques: each prefab of the game's list. A destroyed grotesque is not a template.
	const auto grotesques = OfKind(catalogue, ObjectKind::Grotesque);
	ASSERT_EQ(grotesques.size(), 4u);
	EXPECT_EQ(grotesques[0]->prefab, "MA_Grotesque");
	EXPECT_EQ(grotesques[0]->templateIndex, 1); // The only whole grotesque: the record 0 is destroyed.
	EXPECT_EQ(grotesques[1]->prefab, "MA_Grotesque_Dragon");
	EXPECT_EQ(grotesques[3]->prefab, "MA_Grotesque_OakridgeCave");
	EXPECT_TRUE(catalogue.grotesquePrefabs.contains("MA_Grotesque_OakridgeCave"));

	// Wild blocks: every block of the table.
	const auto blocks = OfKind(catalogue, ObjectKind::WildBlock);
	ASSERT_EQ(blocks.size(), 3u);
	EXPECT_EQ(blocks[2]->design, "1|MA_Beacon_3@|0|");
}

// ---- The writer -------------------------------------------------------------------------------------------------

TEST(ObjectPlacingWriter, ANewNamedPointHasNoLinks)
{
	const auto state = Parse();
	auto edited = gamestate::Unchanged(state);
	auto point = edited.namedPoints[1];
	point.sourceIndex = -1;
	point.copyOf = 1;
	point.value.name = "MyPoint";
	edited.namedPoints.push_back(point);
	const auto written = Write(edited);
	ASSERT_EQ(written["m_namedPoints"].size(), 3u);
	const auto& added = written["m_namedPoints"][2];
	EXPECT_EQ(added["m_name"], "MyPoint");
	EXPECT_EQ(added["m_spawnedGroupID"], -1);
	EXPECT_EQ(added["m_spawnedNestID"], -1);
	EXPECT_EQ(added["m_daySpawnedGroupDied"], -1);
	EXPECT_EQ(added["m_subScene"], "");
	// The point that it copies keeps its links.
	EXPECT_EQ(written["m_namedPoints"][1]["m_spawnedGroupID"], 7);
}

TEST(ObjectPlacingWriter, ANewWildBlockStartsAsANewBlock)
{
	const auto state = Parse();
	auto edited = gamestate::Unchanged(state);
	auto block = edited.wildBlocks[0];
	block.sourceIndex = -1;
	block.copyOf = 0;
	block.value.id = 900;
	block.value.design = "1|MABase2x2@|0|";
	edited.wildBlocks.push_back(block);
	const auto written = Write(edited);
	ASSERT_EQ(written["m_wildBlocks"].size(), 2u);
	const auto& added = written["m_wildBlocks"][1];
	EXPECT_EQ(added["m_id"], 900);
	EXPECT_EQ(added["m_blockDesign"], "1|MABase2x2@|0|");
	EXPECT_EQ(added["m_velocity"]["x"], 0.0);
	EXPECT_EQ(added["m_angularVelocity"]["x"], 0.0);
	EXPECT_EQ(added["m_doNotAllowDelete"], false);
	EXPECT_EQ(added["m_plantLevel"], 0.0);
	EXPECT_EQ(added["m_hasEverBeenUnlocked"], false);
	EXPECT_TRUE(added["m_componentIds"]["m_keys"].empty());
	EXPECT_TRUE(added["m_componentIds"]["m_values"].empty());
	EXPECT_EQ(written["m_nextWildBlockId"], 901);
	EXPECT_EQ(written["m_highestComponentId"], 512); // No copied design: the value stays.
	// The original block is as it was.
	EXPECT_EQ(written["m_wildBlocks"][0], Ordered::parse(k_GameState)["m_wildBlocks"][0]);
}

/// Add a copy of a building of the fixture to an edit.
void AddCopy(gamestate::EditedGameState& edited, int32_t copyOf, int32_t id)
{
	auto building = edited.buildings[static_cast<size_t>(copyOf)];
	building.sourceIndex = -1;
	building.copyOf = copyOf;
	building.value.id = id;
	edited.buildings.push_back(building);
}

TEST(ObjectPlacingWriter, ACopiedDesignHasNewComponents)
{
	const auto state = Parse();
	auto edited = gamestate::Unchanged(state);
	AddCopy(edited, 0, 600);
	const auto written = Write(edited);
	const auto original = Ordered::parse(k_GameState);
	const auto& added = written["m_buildings"][4];
	EXPECT_TRUE(added["m_lastWildBlocks"].empty());
	const auto& design = written["references"]["RefIds"][4];
	EXPECT_EQ(design["rid"], 1004);
	EXPECT_EQ(design["data"]["m_design"], "2|MABase2x2@|MA_WorkerHouse_Door_A@|1|1.1.0.2.0|");
	// The blocks keep their indices. The component that the game does not save keeps 0; the other one gets the id
	// after the largest id of a saved component.
	EXPECT_EQ(design["data"]["m_componentIds"],
	          Ordered::parse(R"({"m_keys": [1, 2], "m_values": [{"m_array": [0]}, {"m_array": [520]}]})"));
	EXPECT_EQ(written["m_highestComponentId"], 520);
	// The new component has a fresh saved state: the type and block of the source, but no stock and no seed data.
	const auto& data = written["m_maComponentData"];
	EXPECT_EQ(data["m_keys"], Ordered::parse("[57, 519, 513, 520]"));
	ASSERT_EQ(data["m_values"].size(), 4u);
	EXPECT_EQ(data["m_values"][3], Ordered::parse(R"({"m_uid": 520, "m_blockIndex": 2, "m_componentType": "BCEntrance",
	    "m_blockName": "MA_WorkerHouse_Door_A", "m_saveString": "", "m_loadSeedData": false})"));
	// The source keeps its design, its ids and its saved states.
	EXPECT_EQ(written["references"]["RefIds"][0], original["references"]["RefIds"][0]);
	for (size_t i = 0; i < 3; ++i)
	{
		EXPECT_EQ(data["m_values"][i], original["m_maComponentData"]["m_values"][i]);
	}
}

TEST(ObjectPlacingWriter, EachCopyGetsItsOwnComponentIds)
{
	const auto state = Parse();
	auto edited = gamestate::Unchanged(state);
	AddCopy(edited, 0, 600);
	AddCopy(edited, 0, 601);
	const auto written = Write(edited);
	EXPECT_EQ(written["references"]["RefIds"][4]["data"]["m_componentIds"]["m_values"][1]["m_array"][0], 520);
	EXPECT_EQ(written["references"]["RefIds"][5]["data"]["m_componentIds"]["m_values"][1]["m_array"][0], 521);
	EXPECT_EQ(written["m_maComponentData"]["m_keys"], Ordered::parse("[57, 519, 513, 520, 521]"));
	EXPECT_EQ(written["m_maComponentData"]["m_values"][4]["m_uid"], 521);
	EXPECT_EQ(written["m_highestComponentId"], 521);
}

TEST(ObjectPlacingWriter, ACopyOfADesignWithAnUnknownComponentHasNoComponentIds)
{
	// The id 77 of the design of building 45 has no saved state: the writer cannot make a state for the copy.
	const auto state = Parse();
	auto edited = gamestate::Unchanged(state);
	AddCopy(edited, 3, 600);
	const auto written = Write(edited);
	const auto& design = written["references"]["RefIds"][4];
	EXPECT_EQ(design["data"]["m_design"], "1|Factory_Input@|0|");
	EXPECT_TRUE(design["data"]["m_componentIds"]["m_keys"].empty());
	EXPECT_EQ(written["m_maComponentData"], Ordered::parse(k_GameState)["m_maComponentData"]);
	// The game gives the new components the ids after the largest saved id.
	EXPECT_EQ(written["m_highestComponentId"], 519);
}

TEST(ObjectPlacingWriter, KeepsTheFormOfTheComponentData)
{
	// The game writes the start map with an indent of 4 spaces and one item on each line.
	const auto pretty = Ordered::parse(k_GameState).dump(4);
	const auto state = gamestate::ParseGameState(pretty);
	ASSERT_TRUE(state);
	auto edited = gamestate::Unchanged(*state);
	AddCopy(edited, 0, 600);
	const auto json = gamestate::WriteGameState(pretty, edited);
	ASSERT_TRUE(json);
	// The new key and the new state are on their own lines, with the indent of the other items.
	EXPECT_NE(json->find("            513,\n            520\n        ]"), std::string::npos);
	EXPECT_NE(json->find("            {\n                \"m_uid\": 520,\n                \"m_blockIndex\": 2,"),
	          std::string::npos);
	// The writer changes no other text of the original.
	const auto unchanged = gamestate::WriteGameState(pretty, gamestate::Unchanged(*state));
	ASSERT_TRUE(unchanged);
	EXPECT_EQ(*unchanged, pretty);
}

TEST(ObjectPlacingWriter, RefusesNewKeysThatOtherObjectsHave)
{
	const auto state = Parse();
	{
		auto edited = gamestate::Unchanged(state);
		auto block = edited.wildBlocks[0];
		block.sourceIndex = -1;
		block.copyOf = 0;
		edited.wildBlocks.push_back(block); // The same id 426.
		EXPECT_FALSE(gamestate::WriteGameState(k_GameState, edited));
	}
	{
		auto edited = gamestate::Unchanged(state);
		auto grotesque = edited.grotesques[1];
		grotesque.sourceIndex = -1;
		grotesque.copyOf = 1;
		edited.grotesques.push_back(grotesque); // The same save id.
		EXPECT_FALSE(gamestate::WriteGameState(k_GameState, edited));
		edited.grotesques.back().value.saveId = "Grotesque_3";
		EXPECT_TRUE(gamestate::WriteGameState(k_GameState, edited));
	}
}

// ---- The check before a write -----------------------------------------------------------------------------------

TEST(MapCheck, TheOriginalHasOnlyTheIssuesOfItsData)
{
	const auto state = Parse();
	const auto catalogue = Catalogue(state);
	const auto issues = gamestate::CheckMap(gamestate::Unchanged(state), catalogue, std::nullopt);
	// The block Factory_Input is not in the small block table.
	ASSERT_EQ(issues.size(), 1u);
	EXPECT_EQ(issues[0].kind, ObjectKind::Building);
	EXPECT_EQ(issues[0].level, CheckLevel::Warning);
	EXPECT_NE(issues[0].message.find("Factory_Input"), std::string::npos);
}

TEST(MapCheck, FindsTheObjectsThatTheGameCanRefuse)
{
	const auto state = Parse();
	const auto catalogue = Catalogue(state);
	auto edited = gamestate::Unchanged(state);
	edited.decorations[0].value.name = "MA_NotInTheTable";
	edited.grotesques[1].value.prefab = "MA_Grotesque_Unknown";
	edited.namedPoints[0].value.name = "BanditSpawn_1";
	edited.wildBlocks[0].value.design = "1|MA_NoBlock@|0|";
	edited.buildings[2].value.setPiecePrefab = "NoSetPiece";
	const auto issues = gamestate::CheckMap(edited, catalogue, std::nullopt);
	const auto has = [&](ObjectKind kind, CheckLevel level, std::string_view part) {
		return std::ranges::any_of(issues, [&](const gamestate::CheckIssue& issue) {
			return issue.kind == kind && issue.level == level && issue.message.find(part) != std::string::npos;
		});
	};
	EXPECT_TRUE(has(ObjectKind::Decoration, CheckLevel::Warning, "decoration table"));
	EXPECT_TRUE(has(ObjectKind::Grotesque, CheckLevel::Error, "MA_Grotesque_Unknown"));
	EXPECT_TRUE(has(ObjectKind::NamedPoint, CheckLevel::Error, "same name"));
	EXPECT_TRUE(has(ObjectKind::WildBlock, CheckLevel::Warning, "MA_NoBlock"));
	EXPECT_TRUE(has(ObjectKind::Building, CheckLevel::Warning, "NoSetPiece"));
}

TEST(MapCheck, FindsObjectsOutsideTheMapAndOverlappingPlots)
{
	const auto state = Parse();
	const auto catalogue = Catalogue(state);
	auto edited = gamestate::Unchanged(state);
	const gamestate::MapArea area {.minX = -10.0f, .minZ = -10.0f, .maxX = 100.0f, .maxZ = 100.0f};
	EXPECT_EQ(gamestate::CheckMap(edited, catalogue, area).size(), 1u); // Only the unknown block.

	// A new house 3 metres from the house of 2 x 2 cells (8 metres): the plots overlap.
	auto copy = edited.buildings[0];
	copy.sourceIndex = -1;
	copy.copyOf = 0;
	copy.value.id = 700;
	copy.value.x = 3.0f;
	edited.buildings.push_back(copy);
	// A decoration far outside the land.
	edited.decorations[0].value.position.x = 500.0f;
	const auto issues = gamestate::CheckMap(edited, catalogue, area);
	ASSERT_EQ(issues.size(), 3u);
	// The issues of the new objects come first.
	EXPECT_TRUE(issues[0].added);
	EXPECT_EQ(issues[0].index, 4);
	EXPECT_NE(issues[0].message.find("overlaps"), std::string::npos);
	EXPECT_TRUE(std::ranges::any_of(
	    issues, [](const gamestate::CheckIssue& issue) { return issue.message.find("outside") != std::string::npos; }));

	// Two plots that touch do not overlap: 8 metres apart, each 8 metres wide.
	edited.buildings.back().value.x = 8.0f;
	edited.decorations[0].value.position.x = 1.0f;
	EXPECT_EQ(gamestate::CheckMap(edited, catalogue, area).size(), 1u);
	// A turn of 45 degrees makes the corner reach into the other plot.
	edited.buildings.back().value.direction = 45.0f;
	EXPECT_EQ(gamestate::CheckMap(edited, catalogue, area).size(), 2u);
}

TEST(MapCheck, RemovesTheIssuesOfTheOriginal)
{
	auto make = [](std::string name, std::string message) {
		return gamestate::CheckIssue {.level = CheckLevel::Warning,
		                              .kind = ObjectKind::Decoration,
		                              .index = 0,
		                              .added = false,
		                              .name = std::move(name),
		                              .message = std::move(message)};
	};
	std::vector<gamestate::CheckIssue> issues {make("a", "x"), make("a", "x"), make("b", "y")};
	const std::vector<gamestate::CheckIssue> original {make("a", "x")};
	EXPECT_EQ(editor::RemoveOriginalIssues(issues, original), 1u);
	ASSERT_EQ(issues.size(), 2u); // One issue of "a" is new: the original has it one time.
	EXPECT_EQ(issues[1].name, "b");
}

// ---- Commands and the save --------------------------------------------------------------------------------------

TEST(ObjectPlacing, EachKindGetsItsOwnKeys)
{
	const auto state = Parse();
	const auto catalogue = Catalogue(state);
	ecs::Registry registry;
	ecs::archetypes::CreateMapObjects(registry, state);
	ecs::systems::CommandSystem commands(registry);
	EXPECT_EQ(registry.Context().get<ecs::components::IdAllocator>().nextWildBlockId, 711);

	const auto grotesque = Place(commands, *OfKind(catalogue, ObjectKind::Grotesque)[1], {1.0f, 2.0f, 3.0f});
	EXPECT_EQ(registry.Get<ecs::components::MapObject>(grotesque).name, "Grotesque_3");
	EXPECT_EQ(registry.Get<ecs::components::Appearance>(grotesque).prefab, "MA_Grotesque_Dragon");

	const auto point = Place(commands, *OfKind(catalogue, ObjectKind::NamedPoint)[0], {5.0f, 9.0f, 6.0f});
	EXPECT_EQ(registry.Get<ecs::components::MapObject>(point).name, "NamedPoint_1");
	EXPECT_EQ(registry.Get<ecs::components::Transform>(point).position.y, 0.0f); // The game keeps the ground only.

	const auto block = Place(commands, *OfKind(catalogue, ObjectKind::WildBlock)[0], {7.0f, 1.0f, 7.0f});
	EXPECT_EQ(registry.Get<ecs::components::WildBlock>(block).id, 711);
	EXPECT_EQ(registry.Get<ecs::components::Appearance>(block).design, "1|MA_Plinth@|0|");

	const auto building = Place(commands, *OfKind(catalogue, ObjectKind::Building)[1], {30.0f, 4.0f, 30.0f});
	EXPECT_EQ(registry.Get<ecs::components::Building>(building).id, 261);
	EXPECT_EQ(registry.Get<ecs::components::Appearance>(building).prefab, "QuestTableV3");

	// An undo and a new placement do not give a key two times.
	commands.Undo();
	commands.Undo();
	const auto second = Place(commands, *OfKind(catalogue, ObjectKind::WildBlock)[0], {7.0f, 1.0f, 7.0f});
	EXPECT_EQ(registry.Get<ecs::components::WildBlock>(second).id, 712);
	const auto grotesque2 = Place(commands, *OfKind(catalogue, ObjectKind::Grotesque)[1], {1.0f, 2.0f, 3.0f});
	EXPECT_EQ(registry.Get<ecs::components::MapObject>(grotesque2).name, "Grotesque_4");
}

TEST(ObjectPlacing, ANewObjectNeedsARecordToCopy)
{
	EXPECT_FALSE(ecs::commands::MakeAddObject({.kind = MapObjectKind::Grotesque, .templateIndex = -1}));
}

TEST(ObjectPlacing, PlacedObjectsAreNewRecordsInTheJson)
{
	const auto state = Parse();
	const auto catalogue = Catalogue(state);
	ecs::Registry registry;
	ecs::archetypes::CreateMapObjects(registry, state);
	ecs::systems::CommandSystem commands(registry);
	Place(commands, *OfKind(catalogue, ObjectKind::Grotesque)[1], {1.0f, 2.0f, 3.0f});
	Place(commands, *OfKind(catalogue, ObjectKind::NamedPoint)[0], {5.0f, 9.0f, 6.0f});
	Place(commands, *OfKind(catalogue, ObjectKind::WildBlock)[2], {7.0f, 1.0f, 7.0f});

	const auto edits = editor::CollectEdits(registry, state);
	const auto written = Write(edits);
	ASSERT_EQ(written["m_grotesques"].size(), 3u);
	EXPECT_EQ(written["m_grotesques"][2]["m_explodeSaveId"], "Grotesque_3");
	EXPECT_EQ(written["m_grotesques"][2]["m_prefab"], "MA_Grotesque_Dragon");
	EXPECT_EQ(written["m_grotesques"][2]["m_isDestroyed"], 0);
	ASSERT_EQ(written["m_namedPoints"].size(), 3u);
	EXPECT_EQ(written["m_namedPoints"][2]["m_name"], "NamedPoint_1");
	EXPECT_EQ(written["m_namedPoints"][2]["m_position"]["x"], 5.0);
	EXPECT_EQ(written["m_namedPoints"][2]["m_position"]["y"], 6.0);
	EXPECT_EQ(written["m_namedPoints"][2]["m_spawnedGroupID"], -1);
	ASSERT_EQ(written["m_wildBlocks"].size(), 2u);
	EXPECT_EQ(written["m_wildBlocks"][1]["m_id"], 711);
	EXPECT_EQ(written["m_wildBlocks"][1]["m_blockDesign"], "1|MA_Beacon_3@|0|");
	EXPECT_EQ(written["m_nextWildBlockId"], 712);
	// The check finds no new issue: the placed objects are in the tables.
	EXPECT_EQ(gamestate::CheckMap(edits, catalogue, std::nullopt).size(), 1u);
}

TEST(ObjectPlacing, UndoAndRedoOfACopiedBuildingGiveNoSavedComponentIdTwice)
{
	const auto state = Parse();
	const auto catalogue = Catalogue(state);
	ecs::Registry registry;
	ecs::archetypes::CreateMapObjects(registry, state);
	ecs::systems::CommandSystem commands(registry);
	const auto original = Ordered::parse(k_GameState);
	const auto house = *OfKind(catalogue, ObjectKind::Building)[0];
	const auto idsOfCopy = [](const Ordered& written, size_t index) {
		return written["references"]["RefIds"][index]["data"]["m_componentIds"]["m_values"][1]["m_array"][0];
	};

	Place(commands, house, {30.0f, 4.0f, 30.0f});
	auto written = Write(editor::CollectEdits(registry, state));
	EXPECT_EQ(idsOfCopy(written, 4), 520);

	// An undo removes the copy, its design and its component states.
	ASSERT_TRUE(commands.Undo());
	written = Write(editor::CollectEdits(registry, state));
	EXPECT_EQ(written["references"], original["references"]);
	EXPECT_EQ(written["m_maComponentData"], original["m_maComponentData"]);
	EXPECT_EQ(written["m_highestComponentId"], 512);

	// A redo gives the copy a new id again, and two copies get different ids.
	ASSERT_TRUE(commands.Redo());
	Place(commands, house, {60.0f, 4.0f, 60.0f});
	written = Write(editor::CollectEdits(registry, state));
	EXPECT_EQ(idsOfCopy(written, 4), 520);
	EXPECT_EQ(idsOfCopy(written, 5), 521);
	EXPECT_EQ(written["m_maComponentData"]["m_keys"], Ordered::parse("[57, 519, 513, 520, 521]"));
	EXPECT_EQ(written["m_highestComponentId"], 521);
}

// ---- The placement and its ghost --------------------------------------------------------------------------------

TEST(ObjectPlacing, TheGhostFollowsThePickAndStaysOutOfTheMap)
{
	const auto state = Parse();
	const auto catalogue = Catalogue(state);
	ecs::Registry registry;
	ecs::components::Placement placement;
	editor::UpdatePlacementGhost(registry, &placement, glm::vec3(1.0f));
	EXPECT_TRUE(registry.View<ecs::components::PlacementGhost>().empty()); // No pick: no ghost.

	editor::Pick(placement, *OfKind(catalogue, ObjectKind::Decoration)[1]);
	placement.yaw = 90.0f;
	editor::UpdatePlacementGhost(registry, &placement, glm::vec3(1.0f, 2.0f, 3.0f));
	const auto ghosts = registry.View<ecs::components::PlacementGhost>();
	ASSERT_EQ(ghosts.size(), 1u);
	const auto ghost = *ghosts.begin();
	EXPECT_FALSE(registry.Has<ecs::components::MapObject>(ghost));
	EXPECT_EQ(registry.Get<ecs::components::Appearance>(ghost).prefab, "MA_Bench");
	EXPECT_TRUE(registry.Get<ecs::components::PlacementGhost>(ghost).visible);
	EXPECT_FLOAT_EQ(registry.Get<ecs::components::PlacementGhost>(ghost).yaw, 90.0f);

	// A new pick changes the model; the old model goes away.
	registry.Assign<ecs::components::ObjectModel>(ghost);
	editor::Pick(placement, *OfKind(catalogue, ObjectKind::WildBlock)[2]);
	editor::UpdatePlacementGhost(registry, &placement, glm::vec3(0.0f));
	EXPECT_EQ(registry.Get<ecs::components::Appearance>(ghost).design, "1|MA_Beacon_3@|0|");
	EXPECT_FALSE(registry.Has<ecs::components::ObjectModel>(ghost));
	EXPECT_FLOAT_EQ(placement.yaw, 90.0f); // A new pick keeps the turn.

	// No point on the land: the ghost hides.
	editor::UpdatePlacementGhost(registry, &placement, std::nullopt);
	EXPECT_FALSE(registry.Get<ecs::components::PlacementGhost>(ghost).visible);
	EXPECT_EQ(registry.View<ecs::components::PlacementGhost>().size(), 1u);
}

// ---- Population and roads ---------------------------------------------------------------------------------------

TEST(Population, TheKeyOfARemovedTreeIsItsPositionInTenthsOfAMetre)
{
	EXPECT_EQ(gamestate::PopulationKey(1.0f, 2.0f), 20 * 65536 + 10);
	EXPECT_EQ(gamestate::PopulationKey(1.06f, 0.0f), 10); // The game cuts the rest.
	EXPECT_EQ(gamestate::PopulationKey(-1.0f, 0.0f), -10);
}

TEST(Population, FindsTheTreesThatTheStartMapRemoved)
{
	const auto state = Parse();
	EXPECT_EQ(state.roadPieces, 2u);
	ASSERT_EQ(state.populationDeletes.size(), 2u);
	std::vector<terrain::TreeInstance> trees(2);
	trees[0].position = {0.5f, 0.0f, 0.5f}; // (1, 2) on a land at (0, 1) of size 2 x 2.
	trees[1].position = {0.0f, 0.0f, 0.0f};
	const auto population = ecs::archetypes::MakePopulation(trees, {0.0f, 1.0f}, {2.0f, 2.0f}, state);
	ASSERT_EQ(population.trees.size(), 2u);
	EXPECT_FLOAT_EQ(population.trees[0].x, 1.0f);
	EXPECT_FLOAT_EQ(population.trees[0].y, 2.0f);
	EXPECT_TRUE(population.removed[0]); // 1310730 is the key of (1, 2).
	EXPECT_FALSE(population.removed[1]);
	EXPECT_EQ(population.unmatchedDeletes, 1u); // 99 matches no tree.
	EXPECT_EQ(population.roadPieces, 2u);
}

TEST(ObjectPlacing, AGrotesqueOfAPrefabThatTheStartMapDoesNotUse)
{
	const auto state = Parse();
	const auto catalogue = Catalogue(state);
	ecs::Registry registry;
	ecs::archetypes::CreateMapObjects(registry, state);
	ecs::systems::CommandSystem commands(registry);
	Place(commands, *OfKind(catalogue, ObjectKind::Grotesque)[3], {1.0f, 2.0f, 3.0f});
	const auto edits = editor::CollectEdits(registry, state);
	const auto written = Write(edits);
	ASSERT_EQ(written["m_grotesques"].size(), 3u);
	EXPECT_EQ(written["m_grotesques"][2]["m_prefab"], "MA_Grotesque_OakridgeCave");
	EXPECT_EQ(written["m_grotesques"][2]["m_isDestroyed"], 0);
	// The prefab is in the list of the game, so the check finds no new issue.
	EXPECT_EQ(gamestate::CheckMap(edits, catalogue, std::nullopt).size(), 1u);
}
