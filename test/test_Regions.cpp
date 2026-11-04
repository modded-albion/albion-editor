/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <array>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <glm/vec2.hpp>
#include <gtest/gtest.h>
#include <moa/gamestate/DistrictsWriter.h>
#include <moa/gamestate/GameState.h>
#include <moa/gamestate/RegionTable.h>
#include <nlohmann/json.hpp>

#include "ECS/Archetypes/DistrictArchetypes.h"
#include "ECS/Archetypes/RegionArchetypes.h"
#include "ECS/Commands/DistrictCommands.h"
#include "ECS/Components/DistrictEntities.h"
#include "ECS/Components/Editing.h"
#include "ECS/Components/MapObject.h"
#include "ECS/Components/Regions.h"
#include "ECS/Components/Transform.h"
#include "ECS/Registry.h"
#include "Editor/MapSaver.h"
#include "Editor/RegionReferences.h"
#include "TestData.h"

using namespace moa;
using Ordered = nlohmann::ordered_json;
using ecs::components::DistrictEdge;
using ecs::components::DistrictPolygon;
using ecs::components::DistrictVertex;
using ecs::components::RegionRow;
using ecs::components::Removed;

namespace
{
constexpr entt::entity k_NoEntity {entt::null};

/// A region table in the form of the game: one line, flags as texts, and a number as a text in the last row. The
/// last row has a key that the editor does not know.
constexpr std::string_view k_Table =
    R"([{"id":"613615ce6248af11145283b6","m_districtID":"A","m_districtName":"Oakridge","m_districtManufactures":"Food",)"
    R"("m_moneyCost":0,"m_legacyGemCost":0,"m_districtFlavourText":"The Acorn \u00e9","m_isDistrictLocked":"False",)"
    R"("m_imageName":"","m_regionUnlockScript":""},)"
    R"({"id":"613615cf6248af11145283c8","m_districtID":"B","m_districtName":"Oakshade Crossing",)"
    R"("m_districtManufactures":"All","m_moneyCost":"25","m_legacyGemCost":0,"m_districtFlavourText":"",)"
    R"("m_isDistrictLocked":"True","m_imageName":"","m_regionUnlockScript":"UnlockOakshadeCrossing","m_extra":7}])";

/// Two squares, A (0..10) and B (10..20), that share the edge from (10, 0) to (10, 10), as in the district tests.
constexpr auto k_Districts = R"({
    "m_districtPolygons": [
        {"m_edges": [0, 1, 2, 3], "m_name": "A", "m_audioID": "A:ONE"},
        {"m_edges": [1, 4, 5, 6], "m_name": "B", "m_audioID": ""}
    ],
    "m_districtEdges": [
        {"m_vertex1": 0, "m_vertex2": 1, "m_district1": 0, "m_district2": -1, "m_district1EdgePerpendicular": {"x": 0.0, "y": 1.0}},
        {"m_vertex1": 1, "m_vertex2": 2, "m_district1": 0, "m_district2": 1, "m_district1EdgePerpendicular": {"x": -1.0, "y": 0.0}},
        {"m_vertex1": 2, "m_vertex2": 3, "m_district1": 0, "m_district2": -1, "m_district1EdgePerpendicular": {"x": 0.0, "y": -1.0}},
        {"m_vertex1": 0, "m_vertex2": 3, "m_district1": 0, "m_district2": -1, "m_district1EdgePerpendicular": {"x": 1.0, "y": 0.0}},
        {"m_vertex1": 1, "m_vertex2": 4, "m_district1": 1, "m_district2": -1, "m_district1EdgePerpendicular": {"x": 0.0, "y": 1.0}},
        {"m_vertex1": 4, "m_vertex2": 5, "m_district1": 1, "m_district2": -1, "m_district1EdgePerpendicular": {"x": -1.0, "y": 0.0}},
        {"m_vertex1": 5, "m_vertex2": 2, "m_district1": 1, "m_district2": -1, "m_district1EdgePerpendicular": {"x": 0.0, "y": -1.0}}
    ],
    "m_districtVertices": [
        {"x": 0.0, "y": 0.0}, {"x": 10.0, "y": 0.0}, {"x": 10.0, "y": 10.0}, {"x": 0.0, "y": 10.0},
        {"x": 20.0, "y": 0.0}, {"x": 20.0, "y": 10.0}
    ],
    "m_unlockAnimationSpeed": 0.5
})";

[[nodiscard]] gamestate::Region Row(const Ordered& json, size_t index)
{
	auto table = gamestate::ParseRegionTable(json.dump());
	return table ? table->at(index) : gamestate::Region {};
}

class Regions: public ::testing::Test
{
protected:
	void SetUp() override
	{
		auto parsed = gamestate::ParseDistricts(k_Districts);
		ASSERT_TRUE(parsed) << parsed.GetError().message;
		map = std::move(*parsed);
		ecs::archetypes::CreateDistricts(registry, map);
		auto table = gamestate::ParseRegionTable(k_Table);
		ASSERT_TRUE(table) << table.GetError().message;
		ecs::archetypes::CreateRegions(registry, *table);
	}

	entt::entity District(std::string_view name) { return ecs::commands::DistrictNamed(registry, name); }

	Ordered WriteDistricts()
	{
		auto json = gamestate::WriteDistricts(k_Districts, editor::CollectDistrictEdits(registry, map));
		EXPECT_TRUE(json) << (json ? "" : json.GetError().message);
		return json ? Ordered::parse(*json) : Ordered {};
	}

	std::string WriteTable()
	{
		auto json = gamestate::WriteRegionTable(k_Table, editor::CollectRegionEdits(registry));
		EXPECT_TRUE(json) << (json ? "" : json.GetError().message);
		return json ? *json : std::string {};
	}

	template <typename Command>
	void Run(Command& command)
	{
		ASSERT_TRUE(command) << command.GetError().message;
		(*command)->Do(registry);
	}

	size_t Live(auto component) const
	{
		using Component = decltype(component);
		const auto view = registry.View<const Component>(entt::exclude<Removed>);
		return static_cast<size_t>(std::distance(view.begin(), view.end()));
	}

	gamestate::DistrictMap map;
	ecs::Registry registry;
};
} // namespace

TEST(RegionTable, ReadsTheFormsOfTheGame)
{
	auto table = gamestate::ParseRegionTable(k_Table);
	ASSERT_TRUE(table) << table.GetError().message;
	ASSERT_EQ(table->size(), 2u);
	EXPECT_EQ(table->at(0).districtId, "A");
	EXPECT_EQ(table->at(0).flavourText, "The Acorn \xc3\xa9");
	EXPECT_FALSE(table->at(0).locked);
	EXPECT_TRUE(table->at(1).locked);
	EXPECT_EQ(table->at(1).moneyCost, 25);
	EXPECT_EQ(table->at(1).unlockScript, "UnlockOakshadeCrossing");
}

TEST(RegionTable, NoEditWritesTheSameBytes)
{
	auto table = gamestate::ParseRegionTable(k_Table);
	ASSERT_TRUE(table);
	std::vector<gamestate::EditedRegion> rows;
	for (size_t i = 0; i < table->size(); ++i)
	{
		rows.push_back({.value = table->at(i), .sourceIndex = static_cast<int32_t>(i), .copyOf = -1});
	}
	auto json = gamestate::WriteRegionTable(k_Table, rows);
	ASSERT_TRUE(json) << json.GetError().message;
	EXPECT_EQ(*json, k_Table);
}

TEST(RegionTable, AnEditKeepsTheFormOfEachValue)
{
	auto table = gamestate::ParseRegionTable(k_Table);
	ASSERT_TRUE(table);
	std::vector<gamestate::EditedRegion> rows;
	for (size_t i = 0; i < table->size(); ++i)
	{
		rows.push_back({.value = table->at(i), .sourceIndex = static_cast<int32_t>(i), .copyOf = -1});
	}
	rows[0].value.moneyCost = 150;
	rows[0].value.locked = true;
	rows[1].value.moneyCost = 40;
	rows[1].value.name = "Oakshade";
	auto json = gamestate::WriteRegionTable(k_Table, rows);
	ASSERT_TRUE(json) << json.GetError().message;
	EXPECT_NE(json->find(R"("m_moneyCost":150,)"), std::string::npos);
	EXPECT_NE(json->find(R"("m_isDistrictLocked":"True","m_imageName":"","m_regionUnlockScript":""})"), std::string::npos);
	EXPECT_NE(json->find(R"("m_moneyCost":"40")"), std::string::npos);
	EXPECT_NE(json->find(R"("m_districtName":"Oakshade",)"), std::string::npos);
	// The escape of the text that did not change stays.
	EXPECT_NE(json->find(R"(The Acorn \u00e9)"), std::string::npos);
	EXPECT_EQ(json->find('\n'), std::string::npos);
}

TEST(RegionTable, ANewRowFollowsTheOriginalRows)
{
	auto table = gamestate::ParseRegionTable(k_Table);
	ASSERT_TRUE(table);
	std::vector<gamestate::EditedRegion> rows;
	for (size_t i = 0; i < table->size(); ++i)
	{
		rows.push_back({.value = table->at(i), .sourceIndex = static_cast<int32_t>(i), .copyOf = -1});
	}
	gamestate::Region added {.id = gamestate::NewRegionId(*table), .districtId = "C", .name = "Cove", .locked = true};
	rows.push_back({.value = added, .sourceIndex = -1, .copyOf = -1});
	rows.push_back({.value = added, .sourceIndex = -1, .copyOf = 1});
	rows.back().value.districtId = "D";
	auto json = gamestate::WriteRegionTable(k_Table, rows);
	ASSERT_TRUE(json) << json.GetError().message;
	EXPECT_EQ(json->substr(0, k_Table.size() - 1), k_Table.substr(0, k_Table.size() - 1));
	const auto parsed = Ordered::parse(*json);
	ASSERT_EQ(parsed.size(), 4u);
	EXPECT_EQ(parsed[2]["id"], "613615cf6248af11145283c9");
	EXPECT_EQ(parsed[2]["m_districtID"], "C");
	EXPECT_EQ(parsed[2]["m_isDistrictLocked"], "True");
	EXPECT_EQ(parsed[2]["m_moneyCost"], 0);
	// A copy keeps the keys and the forms of its original row.
	EXPECT_EQ(parsed[3]["m_districtID"], "D");
	EXPECT_EQ(parsed[3]["m_extra"], 7);
	EXPECT_EQ(parsed[3]["m_moneyCost"], "0");
	EXPECT_EQ(Row(parsed, 3).name, "Cove");
}

TEST(RegionTable, TheOriginalRowsMustKeepTheirOrder)
{
	auto table = gamestate::ParseRegionTable(k_Table);
	ASSERT_TRUE(table);
	const std::array rows {gamestate::EditedRegion {.value = table->at(1), .sourceIndex = 1, .copyOf = -1},
	                       gamestate::EditedRegion {.value = table->at(0), .sourceIndex = 0, .copyOf = -1}};
	EXPECT_FALSE(gamestate::WriteRegionTable(k_Table, rows));
}

TEST(RegionTable, AnIdReferenceIsAWholeIdWithNoCase)
{
	constexpr std::string_view text = "Unlock(District1)\r\n  UnlockRegion(district1) District14 xDistrict1\nDISTRICT1";
	const auto found = gamestate::FindIdReferences(text, "District1");
	ASSERT_EQ(found.size(), 3u);
	EXPECT_EQ(found[0].line, 1u);
	EXPECT_EQ(found[0].excerpt, "Unlock(District1)");
	EXPECT_EQ(found[1].line, 2u);
	EXPECT_EQ(found[1].excerpt, "UnlockRegion(district1) District14 xDistrict1");
	EXPECT_EQ(found[2].line, 3u);
}

TEST_F(Regions, NoEditWritesTheOriginals)
{
	EXPECT_EQ(WriteTable(), k_Table);
	EXPECT_EQ(WriteDistricts(), Ordered::parse(k_Districts));
}

TEST_F(Regions, ARegionEditIsOneUndoableCommand)
{
	const auto row = ecs::commands::RegionOfDistrict(registry, "B");
	ASSERT_NE(row, k_NoEntity);
	auto value = registry.Get<RegionRow>(row).value;
	value.moneyCost = 4;
	auto first = ecs::commands::MakeSetRegion(registry, row, value, 7);
	Run(first);
	value.moneyCost = 45;
	auto second = ecs::commands::MakeSetRegion(registry, row, value, 7);
	Run(second);
	ASSERT_TRUE((*first)->Merge(**second));
	EXPECT_EQ(registry.Get<RegionRow>(row).value.moneyCost, 45);
	EXPECT_NE(WriteTable().find(R"("m_moneyCost":"45")"), std::string::npos);
	(*first)->Undo(registry);
	EXPECT_EQ(registry.Get<RegionRow>(row).value.moneyCost, 25);
	EXPECT_EQ(WriteTable(), k_Table);
}

TEST_F(Regions, ARegionEditChecksItsValues)
{
	const auto row = ecs::commands::RegionOfDistrict(registry, "B");
	auto value = registry.Get<RegionRow>(row).value;
	EXPECT_FALSE(ecs::commands::MakeSetRegion(registry, row, value, 0)); // no change
	value.legacyGemCost = -1;
	EXPECT_FALSE(ecs::commands::MakeSetRegion(registry, row, value, 0));
	value.legacyGemCost = 0;
	value.districtId = "A";
	EXPECT_FALSE(ecs::commands::MakeSetRegion(registry, row, value, 0));
	value.districtId.clear();
	EXPECT_FALSE(ecs::commands::MakeSetRegion(registry, row, value, 0));
	value.districtId = "B2";
	value.id = "changed";
	auto command = ecs::commands::MakeSetRegion(registry, row, value, 0);
	Run(command);
	// The record id does not change.
	EXPECT_EQ(registry.Get<RegionRow>(row).value.id, "613615cf6248af11145283c8");
}

TEST_F(Regions, TheLoopOfADistrictFollowsItsBorder)
{
	const auto loop = ecs::commands::DistrictLoop(registry, District("B"));
	ASSERT_EQ(loop.size(), 4u);
	for (size_t i = 0; i < loop.size(); ++i)
	{
		const auto a = registry.Get<DistrictVertex>(loop[i]).position;
		const auto b = registry.Get<DistrictVertex>(loop[(i + 1) % loop.size()]).position;
		// Each step goes along one side of the square.
		EXPECT_FLOAT_EQ(std::abs(a.x - b.x) + std::abs(a.y - b.y), 10.0f);
	}
}

TEST_F(Regions, ANewDistrictSharesTheBorderOfItsNeighbour)
{
	// Clockwise corners: the command puts them in the other order. The first and the last corner snap to B.
	const std::array<glm::vec2, 4> corners {glm::vec2 {20.2f, 10.1f}, {30.0f, 10.0f}, {30.0f, 0.0f}, {19.9f, 0.1f}};
	auto add = ecs::commands::MakeAddDistrict(registry, corners, 0.5f, "C", true);
	Run(add);
	const auto c = District("C");
	ASSERT_NE(c, k_NoEntity);
	EXPECT_EQ(Live(DistrictPolygon {}), 3u);
	EXPECT_EQ(Live(DistrictVertex {}), 8u);
	EXPECT_EQ(Live(DistrictEdge {}), 10u);
	EXPECT_EQ(registry.Get<DistrictPolygon>(c).edges.size(), 4u);
	EXPECT_NE(ecs::commands::RegionOfDistrict(registry, "C"), k_NoEntity);
	EXPECT_EQ(ecs::commands::DistrictAt(registry, {25.0f, 5.0f}), c);

	const auto json = WriteDistricts();
	ASSERT_EQ(json["m_districtPolygons"].size(), 3u);
	EXPECT_EQ(json["m_districtPolygons"][2]["m_name"], "C");
	EXPECT_EQ(json["m_districtPolygons"][2]["m_audioID"], "");
	// The edge from (20, 0) to (20, 10) has B on its normal side and C on the other side.
	EXPECT_EQ(json["m_districtEdges"][5]["m_district1"], 1);
	EXPECT_EQ(json["m_districtEdges"][5]["m_district2"], 2);
	EXPECT_EQ(json["m_districtEdges"][5]["m_district1EdgePerpendicular"]["x"], -1.0);
	// Each new edge has its normal into C.
	for (size_t i = 7; i < 10; ++i)
	{
		const auto& edge = json["m_districtEdges"][i];
		const auto& a = json["m_districtVertices"][edge["m_vertex1"].get<size_t>()];
		const auto& b = json["m_districtVertices"][edge["m_vertex2"].get<size_t>()];
		const glm::vec2 middle {(a["x"].get<float>() + b["x"].get<float>()) / 2.0f,
		                        (a["y"].get<float>() + b["y"].get<float>()) / 2.0f};
		const glm::vec2 normal {edge["m_district1EdgePerpendicular"]["x"].get<float>(),
		                        edge["m_district1EdgePerpendicular"]["y"].get<float>()};
		EXPECT_EQ(edge["m_district1"], 2);
		EXPECT_EQ(ecs::commands::DistrictAt(registry, middle + normal * 0.5f), c);
	}
	const auto table = Ordered::parse(WriteTable());
	ASSERT_EQ(table.size(), 3u);
	EXPECT_EQ(table[2]["m_districtID"], "C");

	(*add)->Undo(registry);
	EXPECT_EQ(District("C"), k_NoEntity);
	EXPECT_EQ(WriteDistricts(), Ordered::parse(k_Districts));
	EXPECT_EQ(WriteTable(), k_Table);
}

TEST_F(Regions, ANewDistrictCannotCoverADistrict)
{
	const auto refused = [&](std::vector<glm::vec2> corners, std::string name = "C") {
		return !ecs::commands::MakeAddDistrict(registry, corners, 0.5f, std::move(name), true);
	};
	EXPECT_TRUE(refused({{5.0f, 5.0f}, {15.0f, 5.0f}, {15.0f, 15.0f}}));                    // crosses borders
	EXPECT_TRUE(refused({{-5.0f, -5.0f}, {40.0f, -5.0f}, {40.0f, 40.0f}, {-5.0f, 40.0f}})); // holds A and B
	EXPECT_TRUE(refused({{2.0f, 2.0f}, {4.0f, 2.0f}, {4.0f, 4.0f}}));                       // inside A
	EXPECT_TRUE(refused({{10.0f, 0.0f}, {10.0f, 10.0f}, {5.0f, 5.0f}}));                    // on the other side of A
	EXPECT_TRUE(refused({{20.0f, 0.0f}, {30.0f, 10.0f}, {30.0f, 0.0f}, {20.0f, 10.0f}}));   // crosses itself
	EXPECT_TRUE(refused({{20.0f, 0.0f}, {30.0f, 0.0f}}));                                   // too few corners
	EXPECT_TRUE(refused({{20.0f, 0.0f}, {30.0f, 0.0f}, {30.0f, 10.0f}}, "b"));              // name of B
	EXPECT_TRUE(refused({{20.0f, 0.0f}, {30.0f, 0.0f}, {30.0f, 10.0f}}, ""));               // no name
	EXPECT_EQ(Live(DistrictPolygon {}), 2u);
	// A refused add leaves no entity that the writer sees.
	EXPECT_EQ(WriteDistricts(), Ordered::parse(k_Districts));
}

TEST_F(Regions, ADeleteKeepsTheSharedBorderForTheNeighbour)
{
	auto remove = ecs::commands::MakeDeleteDistrict(registry, District("A"));
	Run(remove);
	EXPECT_EQ(Live(DistrictPolygon {}), 1u);
	EXPECT_EQ(Live(DistrictEdge {}), 4u);
	EXPECT_EQ(Live(DistrictVertex {}), 4u);
	EXPECT_EQ(ecs::commands::DistrictAt(registry, {5.0f, 5.0f}), k_NoEntity);
	// The region row stays.
	EXPECT_NE(ecs::commands::RegionOfDistrict(registry, "A"), k_NoEntity);

	const auto json = WriteDistricts();
	ASSERT_EQ(json["m_districtPolygons"].size(), 1u);
	EXPECT_EQ(json["m_districtPolygons"][0]["m_name"], "B");
	EXPECT_EQ(json["m_districtPolygons"][0]["m_edges"], Ordered::parse("[0, 1, 2, 3]"));
	ASSERT_EQ(json["m_districtEdges"].size(), 4u);
	// The shared edge is now an edge of B at the edge of the map, with its normal into B.
	EXPECT_EQ(json["m_districtEdges"][0]["m_district1"], 0);
	EXPECT_EQ(json["m_districtEdges"][0]["m_district2"], -1);
	EXPECT_EQ(json["m_districtEdges"][0]["m_district1EdgePerpendicular"]["x"], 1.0);
	EXPECT_EQ(json["m_districtVertices"].size(), 4u);

	(*remove)->Undo(registry);
	EXPECT_EQ(WriteDistricts(), Ordered::parse(k_Districts));
}

TEST_F(Regions, TheLastDistrictCannotGo)
{
	auto first = ecs::commands::MakeDeleteDistrict(registry, District("B"));
	Run(first);
	EXPECT_FALSE(ecs::commands::MakeDeleteDistrict(registry, District("A")));
}

TEST_F(Regions, ReferencesFindObjectsRowsAndTexts)
{
	using namespace ecs::components;
	const auto inside = registry.Create();
	registry.Assign<MapObject>(inside, MapObject {.kind = MapObjectKind::Building, .name = "Mill"});
	registry.Assign<Transform>(inside, Transform {.position = {15.0f, 0.0f, 5.0f}});
	const auto outside = registry.Create();
	registry.Assign<MapObject>(outside, MapObject {.kind = MapObjectKind::Building, .name = "Far"});
	registry.Assign<Transform>(outside, Transform {.position = {50.0f, 0.0f, 5.0f}});
	const std::string script = "section UnlockB\n{\n    UnlockRegion(b)\n}\n";
	const std::array texts {editor::NamedText {.where = "flows/test", .text = script}};
	const auto found = editor::FindDistrictReferences(registry, District("B"), texts);
	ASSERT_EQ(found.size(), 3u);
	EXPECT_EQ(found[0].where, "map object");
	EXPECT_NE(found[0].detail.find("Mill"), std::string::npos);
	EXPECT_EQ(found[1].where, "region row");
	EXPECT_EQ(found[2].where, "flows/test");
	EXPECT_EQ(found[2].detail, "line 3: UnlockRegion(b)");
}

TEST(RegionTable, TheRealTableWritesBackWithNoChange)
{
	// The real table is not part of the repository. The test runs where the extracted file is.
	const std::filesystem::path path = moa::test::ExtractedFolder() / "ReactDistrictTable.bytes";
	if (!std::filesystem::exists(path))
	{
		GTEST_SKIP() << "no extracted ReactDistrictTable";
	}
	std::ifstream file(path, std::ios::binary);
	const std::string text {std::istreambuf_iterator<char>(file), {}};
	auto table = gamestate::ParseRegionTable(text);
	ASSERT_TRUE(table) << table.GetError().message;
	EXPECT_EQ(table->size(), 20u);
	ecs::Registry registry;
	ecs::archetypes::CreateRegions(registry, *table);
	auto json = gamestate::WriteRegionTable(text, editor::CollectRegionEdits(registry));
	ASSERT_TRUE(json) << json.GetError().message;
	EXPECT_TRUE(*json == text);
}
