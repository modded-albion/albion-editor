/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <gtest/gtest.h>
#include <moa/gamestate/DecorationInfo.h>
#include <moa/gamestate/GameState.h>

#include "ECS/Archetypes/MapObjectArchetypes.h"
#include "ECS/Components/MapObject.h"
#include "ECS/Components/MapObjects.h"
#include "ECS/Components/Transform.h"
#include "ECS/Registry.h"

using namespace moa;

namespace
{
// A small GameState in the form of the game, with one object of most kinds and a design reference.
constexpr auto k_GameState = R"({
    "m_version": 65540,
    "m_buildings": [{"m_buildingDesign": {"rid": 1000}, "m_name": "CottersHouse", "m_title": "", "m_setPiecePrefab": "",
                     "m_x": -33.5, "m_z": 36.25, "m_direction": 507.0, "m_id": 43, "m_plantLevel": 0.75}],
    "m_decorations": [{"m_name": "MA_Barrel", "m_displayName": "Barrel", "m_position": {"x": 1.0, "y": 2.0, "z": 3.0},
                       "m_rotation": {"x": 0.0, "y": 90.0, "z": 0.0}, "m_scale": {"x": 2.0, "y": 2.0, "z": 2.0}}],
    "m_namedPoints": [{"m_name": "BanditSpawn", "m_position": {"x": -430.5, "y": 258.25}, "m_yRotation": 45.0,
                       "m_subScene": ""}],
    "m_treasureChests": [{"m_prefab": "", "m_position": {"x": 5.0, "y": 6.0, "z": 7.0}, "m_rotation": -3.0,
                          "m_content": "HeroChest350", "m_isOpen": true}],
    "m_grotesques": [{"m_prefab": "MA_Grotesque", "m_explodeSaveId": "Grotesque_1",
                      "m_position": {"x": 0.0, "y": 0.0, "z": 0.0}, "m_rotation": 77.0, "m_isDestroyed": 1}],
    "m_farms": [{"m_radius": 70.0, "m_position": {"x": -103.0, "y": 0.0, "z": 92.0}}],
    "references": {"version": 2, "RefIds": [{"rid": 1000, "type": {"class": "GameState_Design"},
                                            "data": {"m_design": "5|MABase2x2@|"}}]}
})";

constexpr auto k_Districts = R"({
    "m_districtPolygons": [{"m_edges": [0, 1, 2], "m_name": "District1", "m_audioID": ""}],
    "m_districtEdges": [{"m_vertex1": 0, "m_vertex2": 1, "m_district1": 0, "m_district2": -1},
                        {"m_vertex1": 1, "m_vertex2": 2, "m_district1": 0, "m_district2": -1},
                        {"m_vertex1": 2, "m_vertex2": 0, "m_district1": 0, "m_district2": -1}],
    "m_districtVertices": [{"x": 0.0, "y": 0.0}, {"x": 10.0, "y": 0.0}, {"x": 0.0, "y": 10.0}]
})";
} // namespace

TEST(GameState, ReadsTheMapObjects)
{
	auto state = gamestate::ParseGameState(k_GameState);
	ASSERT_TRUE(state) << state.GetError().message;
	EXPECT_EQ(state->version, 65540);
	ASSERT_EQ(state->buildings.size(), 1u);
	EXPECT_EQ(state->buildings[0].name, "CottersHouse");
	EXPECT_EQ(state->buildings[0].id, 43);
	EXPECT_FLOAT_EQ(state->buildings[0].x, -33.5f);
	EXPECT_FLOAT_EQ(state->buildings[0].direction, 507.0f);
	EXPECT_FLOAT_EQ(state->buildings[0].plantLevel, 0.75f);
	EXPECT_EQ(state->buildings[0].design, "5|MABase2x2@|");
	ASSERT_EQ(state->decorations.size(), 1u);
	EXPECT_FLOAT_EQ(state->decorations[0].scale.y, 2.0f);
	ASSERT_EQ(state->namedPoints.size(), 1u);
	EXPECT_FLOAT_EQ(state->namedPoints[0].position.y, 258.25f);
	ASSERT_EQ(state->treasureChests.size(), 1u);
	EXPECT_TRUE(state->treasureChests[0].open);
	ASSERT_EQ(state->grotesques.size(), 1u);
	EXPECT_TRUE(state->grotesques[0].destroyed);
	ASSERT_EQ(state->farms.size(), 1u);
	EXPECT_TRUE(state->treasurePits.empty());
}

TEST(GameState, RefusesBadJson)
{
	EXPECT_FALSE(gamestate::ParseGameState("not json"));
	EXPECT_FALSE(gamestate::ParseGameState("[1, 2]"));
	EXPECT_FALSE(gamestate::ParseGameState(R"({"m_buildings": [{"m_x": "east"}]})"));
}

TEST(GameState, ReadsTheDistricts)
{
	auto map = gamestate::ParseDistricts(k_Districts);
	ASSERT_TRUE(map) << map.GetError().message;
	ASSERT_EQ(map->districts.size(), 1u);
	EXPECT_EQ(map->districts[0].name, "District1");
	EXPECT_EQ(map->districts[0].edges.size(), 3u);
	EXPECT_EQ(map->edges[1].vertex2, 2);
	EXPECT_FLOAT_EQ(map->vertices[1].x, 10.0f);
}

TEST(GameState, RefusesDistrictIndicesOutsideTheLists)
{
	EXPECT_FALSE(gamestate::ParseDistricts(
	    R"({"m_districtVertices": [{"x": 0, "y": 0}], "m_districtEdges": [{"m_vertex1": 0, "m_vertex2": 5}]})"));
	EXPECT_FALSE(gamestate::ParseDistricts(R"({"m_districtPolygons": [{"m_edges": [3], "m_name": "D"}]})"));
}

TEST(MapObjectArchetypes, MakeOneEntityForEachObject)
{
	auto state = gamestate::ParseGameState(k_GameState);
	ASSERT_TRUE(state);
	ecs::Registry registry;
	EXPECT_EQ(ecs::archetypes::CreateMapObjects(registry, *state), 6u);
	EXPECT_EQ(registry.Size(), 6u);

	size_t buildings = 0;
	for (const auto& [entity, object, transform, building] :
	     registry.View<const ecs::components::MapObject, const ecs::components::Transform, const ecs::components::Building>()
	         .each())
	{
		++buildings;
		EXPECT_EQ(object.kind, ecs::components::MapObjectKind::Building);
		EXPECT_FLOAT_EQ(transform.position.x, -33.5f);
		EXPECT_FLOAT_EQ(transform.position.z, 36.25f);
		EXPECT_EQ(building.id, 43);
	}
	EXPECT_EQ(buildings, 1u);

	// A named point keeps its ground position: the y of the game is the world z.
	for (const auto& [entity, object, transform] :
	     registry.View<const ecs::components::MapObject, const ecs::components::Transform>().each())
	{
		if (object.kind == ecs::components::MapObjectKind::NamedPoint)
		{
			EXPECT_FLOAT_EQ(transform.position.z, 258.25f);
			EXPECT_FLOAT_EQ(transform.rotation.y, 45.0f);
		}
	}
}

TEST(GameState, ReadsTheStateOfADecoration)
{
	constexpr auto k_Json = R"({"m_decorations": [
        {"m_name": "MA_Barrel", "m_displayName": "Barrel", "m_position": {"x": 0.0, "y": 0.0, "z": 0.0},
         "m_rotation": {"x": 0.0, "y": 0.0, "z": 0.0}, "m_health": 0.5, "m_impactCount": 2, "m_lockedInPlaceState": 2,
         "m_derrivedState": {"rid": 1004}},
        {"m_name": "MA_Crate", "m_displayName": "", "m_position": {"x": 0.0, "y": 0.0, "z": 0.0},
         "m_rotation": {"x": 0.0, "y": 0.0, "z": 0.0}}]})";
	auto state = gamestate::ParseGameState(k_Json);
	ASSERT_TRUE(state) << state.GetError().message;
	ASSERT_EQ(state->decorations.size(), 2u);
	EXPECT_FLOAT_EQ(state->decorations[0].health, 0.5f);
	EXPECT_EQ(state->decorations[0].impactCount, 2);
	EXPECT_EQ(state->decorations[0].lockedInPlaceState, 2);
	EXPECT_EQ(state->decorations[0].derivedStateRid, 1004);
	EXPECT_FLOAT_EQ(state->decorations[1].health, 1.0f);
	EXPECT_EQ(state->decorations[1].lockedInPlaceState, 1);
	EXPECT_EQ(state->decorations[1].derivedStateRid, -2);
}

TEST(DecorationInfo, ReadsTheListOfTheGame)
{
	constexpr auto k_Json = R"([
        {"id": "a1", "m_name": "MA_Barrel", "m_prefabName": "MA_Barrel", "m_type": "Aesthetic",
         "m_isOnDecorationStrip": "True", "m_price": 100, "m_displayName": "Barrel", "m_description": "Full."},
        {"id": "a2", "m_name": "MA_Rock", "m_prefabName": "", "m_type": "Throwable", "m_isOnDecorationStrip": "False",
         "m_displayName": "Rock"}])";
	auto list = gamestate::ParseDecorationInfo(k_Json);
	ASSERT_TRUE(list) << list.GetError().message;
	ASSERT_EQ(list->size(), 2u);
	EXPECT_EQ((*list)[0].name, "MA_Barrel");
	EXPECT_EQ((*list)[0].displayName, "Barrel");
	EXPECT_EQ((*list)[0].type, "Aesthetic");
	EXPECT_TRUE((*list)[0].onDecorationStrip);
	EXPECT_EQ((*list)[1].prefabName, "MA_Rock"); // No prefab name: the name is the prefab.
	EXPECT_FALSE((*list)[1].onDecorationStrip);
	EXPECT_FALSE(gamestate::ParseDecorationInfo("{}"));
	EXPECT_FALSE(gamestate::ParseDecorationInfo(R"([{"m_type": "Aesthetic"}])"));
}
