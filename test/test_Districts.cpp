/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <gtest/gtest.h>
#include <moa/gamestate/DistrictsWriter.h>
#include <moa/gamestate/GameState.h>
#include <nlohmann/json.hpp>

#include "ECS/Archetypes/DistrictArchetypes.h"
#include "ECS/Commands/DistrictCommands.h"
#include "ECS/Components/DistrictEntities.h"
#include "ECS/Components/Editing.h"
#include "ECS/Registry.h"
#include "Editor/DistrictGeometry.h"
#include "Editor/MapSaver.h"
#include "TestData.h"

using namespace moa;
using Ordered = nlohmann::ordered_json;
using ecs::components::DistrictEdge;
using ecs::components::DistrictPolygon;
using ecs::components::DistrictVertex;
using ecs::components::Removed;

namespace
{
/// Two squares, A (0..10) and B (10..20), that share the edge from (10, 0) to (10, 10). The normal of each edge points
/// into its first district. Edge 3 runs from vertex 0 to vertex 3, so its normal is on the right. The keys that the
/// editor does not know must stay.
constexpr auto k_Districts = R"({
    "m_districtPolygons": [
        {"m_edges": [0, 1, 2, 3], "m_name": "A", "m_audioID": "A:ONE"},
        {"m_edges": [1, 4, 5, 6], "m_name": "B", "m_audioID": ""}
    ],
    "m_districtEdges": [
        {"m_vertex1": 0, "m_vertex2": 1, "m_district1": 0, "m_district2": -1, "m_district1EdgePerpendicular": {"x": 0.0, "y": 1.0}},
        {"m_vertex1": 1, "m_vertex2": 2, "m_district1": 0, "m_district2": 1, "m_district1EdgePerpendicular": {"x": -1.0, "y": 0.0}, "m_extra": 5},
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
    "m_districtAudioOverrideSpheres": [{"m_pos": {"x": 1.0, "y": 2.0, "z": 3.0}, "m_radius": 70.0}],
    "m_localDistrictUnlocks": [{"x": -82.1025390625, "y": 8.0, "z": 294.341552734375}],
    "m_unlockAnimationSpeed": 0.5
})";

class Districts: public ::testing::Test
{
protected:
	void SetUp() override
	{
		auto parsed = gamestate::ParseDistricts(k_Districts);
		ASSERT_TRUE(parsed) << parsed.GetError().message;
		map = std::move(*parsed);
		ecs::archetypes::CreateDistricts(registry, map);
	}

	/// The entity of the vertex, the edge or the district with this original index.
	template <typename Component>
	entt::entity Find(int32_t sourceIndex)
	{
		for (const auto& [entity, item] : registry.View<const Component>().each())
		{
			if (item.sourceIndex == sourceIndex)
			{
				return entity;
			}
		}
		return entt::null;
	}

	Ordered Write()
	{
		auto json = gamestate::WriteDistricts(k_Districts, editor::CollectDistrictEdits(registry, map));
		EXPECT_TRUE(json) << (json ? "" : json.GetError().message);
		return json ? Ordered::parse(*json) : Ordered {};
	}

	void Run(moa::Result<std::unique_ptr<ecs::commands::ChangeDistricts>>& command)
	{
		ASSERT_TRUE(command) << command.GetError().message;
		(*command)->Do(registry);
	}

	gamestate::DistrictMap map;
	ecs::Registry registry;
};
} // namespace

TEST_F(Districts, NoEditWritesTheOriginal)
{
	EXPECT_EQ(Write(), Ordered::parse(k_Districts));
}

TEST_F(Districts, TheWriterKeepsTheLineEnds)
{
	std::string crlf;
	for (const auto c : std::string_view(k_Districts))
	{
		if (c == '\n')
		{
			crlf += '\r';
		}
		crlf += c;
	}
	auto json = gamestate::WriteDistricts(crlf, editor::CollectDistrictEdits(registry, map));
	ASSERT_TRUE(json);
	EXPECT_NE(json->find("\r\n"), std::string::npos);
	EXPECT_EQ(Ordered::parse(*json), Ordered::parse(k_Districts));
}

TEST_F(Districts, TheNormalSideComesFromTheData)
{
	EXPECT_EQ(registry.Get<DistrictEdge>(Find<DistrictEdge>(0)).normalSide, 1);
	EXPECT_EQ(registry.Get<DistrictEdge>(Find<DistrictEdge>(3)).normalSide, -1);
}

TEST_F(Districts, AMoveOfASharedVertexChangesOnlyItsNumbers)
{
	const std::array vertices {Find<DistrictVertex>(1)};
	auto move = ecs::commands::MakeMoveVertices(registry, vertices, {1.0f, 0.0f}, 1);
	Run(move);

	auto expected = Ordered::parse(k_Districts);
	expected["m_districtVertices"][1]["x"] = 11.0f;
	// The three edges at the vertex get new normals; the others keep their numbers.
	const auto output = Write();
	for (const auto edge : {0, 1, 4})
	{
		expected["m_districtEdges"][edge]["m_district1EdgePerpendicular"] =
		    output["m_districtEdges"][edge]["m_district1EdgePerpendicular"];
	}
	EXPECT_EQ(output, expected);
	// Edge 0 now runs from (0, 0) to (11, 0); its normal still points into A.
	EXPECT_FLOAT_EQ(output["m_districtEdges"][0]["m_district1EdgePerpendicular"]["y"].get<float>(), 1.0f);
	// Edge 1 runs from (11, 0) to (10, 10); its normal points into A, to the smaller x.
	EXPECT_LT(output["m_districtEdges"][1]["m_district1EdgePerpendicular"]["x"].get<float>(), 0.0f);

	(*move)->Undo(registry);
	EXPECT_EQ(Write(), Ordered::parse(k_Districts));
}

TEST_F(Districts, DragFramesJoinIntoOneCommand)
{
	const std::array vertices {Find<DistrictVertex>(5)};
	auto first = ecs::commands::MakeMoveVertices(registry, vertices, {1.0f, 0.0f}, 7);
	Run(first);
	auto second = ecs::commands::MakeMoveVertices(registry, vertices, {1.0f, 0.0f}, 7);
	ASSERT_TRUE(second);
	EXPECT_TRUE((*first)->Merge(**second));
	(*second)->Do(registry);
	EXPECT_FLOAT_EQ(registry.Get<DistrictVertex>(vertices[0]).position.x, 22.0f);
	(*first)->Undo(registry);
	EXPECT_FLOAT_EQ(registry.Get<DistrictVertex>(vertices[0]).position.x, 20.0f);
}

TEST_F(Districts, AMoveThatMakesBordersCrossIsRefused)
{
	// Vertex 2 at (10, 10) to (-5, 5) takes edge 2 across edge 3.
	const std::array vertices {Find<DistrictVertex>(2)};
	EXPECT_FALSE(ecs::commands::MakeMoveVertices(registry, vertices, {-15.0f, -5.0f}, 1));
	// A move onto another vertex makes an edge with no length or a touch.
	EXPECT_FALSE(ecs::commands::MakeMoveVertices(registry, vertices, {0.0f, -10.0f}, 1));
}

TEST_F(Districts, AnInsertSplitsTheEdgeOfBothDistricts)
{
	auto insert = ecs::commands::MakeInsertVertex(registry, Find<DistrictEdge>(1), {12.0f, 5.0f});
	Run(insert);
	const auto output = Write();
	ASSERT_EQ(output["m_districtVertices"].size(), 7u);
	ASSERT_EQ(output["m_districtEdges"].size(), 8u);
	EXPECT_FLOAT_EQ(output["m_districtVertices"][6]["x"].get<float>(), 10.0f);
	EXPECT_FLOAT_EQ(output["m_districtVertices"][6]["y"].get<float>(), 5.0f);
	EXPECT_EQ(output["m_districtEdges"][1]["m_vertex2"], 6);
	const auto& added = output["m_districtEdges"][7];
	EXPECT_EQ(added["m_vertex1"], 6);
	EXPECT_EQ(added["m_vertex2"], 2);
	EXPECT_EQ(added["m_district1"], 0);
	EXPECT_EQ(added["m_district2"], 1);
	EXPECT_EQ(added["m_extra"], 5) << "a new edge keeps the unknown keys of the edge that it comes from";
	EXPECT_FLOAT_EQ(added["m_district1EdgePerpendicular"]["x"].get<float>(), -1.0f);
	EXPECT_EQ(output["m_districtPolygons"][0]["m_edges"], Ordered::parse("[0, 1, 7, 2, 3]"));
	EXPECT_EQ(output["m_districtPolygons"][1]["m_edges"], Ordered::parse("[1, 7, 4, 5, 6]"));

	(*insert)->Undo(registry);
	EXPECT_EQ(Write(), Ordered::parse(k_Districts));
	(*insert)->Do(registry);
	EXPECT_EQ(Write(), output) << "a redo brings back the same edit";
}

TEST_F(Districts, ADeleteAfterAnInsertGivesTheOriginalBack)
{
	auto insert = ecs::commands::MakeInsertVertex(registry, Find<DistrictEdge>(1), {10.0f, 5.0f});
	Run(insert);
	const auto added = registry.View<const DistrictVertex>(entt::exclude<Removed>);
	entt::entity vertex = entt::null;
	for (const auto& [entity, item] : added.each())
	{
		if (item.sourceIndex < 0)
		{
			vertex = entity;
		}
	}
	auto remove = ecs::commands::MakeDeleteVertex(registry, vertex);
	Run(remove);
	EXPECT_EQ(Write(), Ordered::parse(k_Districts));
}

TEST_F(Districts, ADeleteKeepsAtLeastThreeVertices)
{
	// Vertex 1 is a corner of three edges.
	EXPECT_FALSE(ecs::commands::MakeDeleteVertex(registry, Find<DistrictVertex>(1)));
	// Vertex 0 can go: A then has the vertices 1, 2 and 3.
	auto remove = ecs::commands::MakeDeleteVertex(registry, Find<DistrictVertex>(0));
	Run(remove);
	const auto output = Write();
	EXPECT_EQ(output["m_districtVertices"].size(), 5u);
	EXPECT_EQ(output["m_districtEdges"].size(), 6u);
	EXPECT_EQ(output["m_districtPolygons"][0]["m_edges"].size(), 3u);
	// A has 3 vertices now, so vertex 3 cannot go.
	EXPECT_FALSE(ecs::commands::MakeDeleteVertex(registry, Find<DistrictVertex>(3)));
	(*remove)->Undo(registry);
	EXPECT_EQ(Write(), Ordered::parse(k_Districts));
}

TEST_F(Districts, ARenameChangesOnlyTheName)
{
	auto rename = ecs::commands::MakeRenameDistrict(registry, Find<DistrictPolygon>(1), "Market", 0);
	Run(rename);
	auto expected = Ordered::parse(k_Districts);
	expected["m_districtPolygons"][1]["m_name"] = "Market";
	EXPECT_EQ(Write(), expected);
	EXPECT_FALSE(ecs::commands::MakeRenameDistrict(registry, Find<DistrictPolygon>(1), "", 0));
}

TEST_F(Districts, APointFindsItsDistrict)
{
	EXPECT_EQ(ecs::commands::DistrictAt(registry, {5.0f, 5.0f}), Find<DistrictPolygon>(0));
	EXPECT_EQ(ecs::commands::DistrictAt(registry, {15.0f, 5.0f}), Find<DistrictPolygon>(1));
	EXPECT_EQ(ecs::commands::DistrictAt(registry, {25.0f, 5.0f}), entt::entity {entt::null});
}

TEST(DistrictGeometry, SegmentsCross)
{
	using editor::geometry::SegmentsCross;
	EXPECT_TRUE(SegmentsCross({0, 0}, {10, 10}, {0, 10}, {10, 0}));
	EXPECT_FALSE(SegmentsCross({0, 0}, {10, 0}, {0, 1}, {10, 1}));
	EXPECT_FALSE(SegmentsCross({0, 0}, {10, 0}, {10, 0}, {10, 10})) << "a shared end is not a crossing";
	EXPECT_TRUE(SegmentsCross({0, 0}, {10, 0}, {5, 0}, {5, 5})) << "an end on the other segment touches it";
	EXPECT_TRUE(SegmentsCross({0, 0}, {10, 0}, {0, 0}, {5, 0})) << "segments on top of each other";
}

TEST(DistrictGeometry, EdgeNormal)
{
	const auto left = editor::geometry::EdgeNormal({0, 0}, {2, 0}, 1);
	EXPECT_FLOAT_EQ(left.x, 0.0f);
	EXPECT_FLOAT_EQ(left.y, 1.0f);
	const auto right = editor::geometry::EdgeNormal({0, 0}, {2, 0}, -1);
	EXPECT_FLOAT_EQ(right.y, -1.0f);
	EXPECT_EQ(editor::geometry::NormalSide({0, 0}, {2, 0}, {0.0f, -1.0f}), -1);
}

TEST(DistrictsWriter, TheRealDistrictsWriteBackWithNoChange)
{
	// The real districts are not part of the repository. The test runs where the extracted file is.
	const std::filesystem::path path = moa::test::ExtractedFolder() / "MOADistricts.bytes";
	if (!std::filesystem::exists(path))
	{
		GTEST_SKIP() << "no extracted MOADistricts";
	}
	std::ifstream file(path, std::ios::binary);
	const std::string text {std::istreambuf_iterator<char>(file), {}};
	auto map = gamestate::ParseDistricts(text);
	ASSERT_TRUE(map);
	ecs::Registry registry;
	ecs::archetypes::CreateDistricts(registry, *map);
	auto json = gamestate::WriteDistricts(text, editor::CollectDistrictEdits(registry, *map));
	ASSERT_TRUE(json) << json.GetError().message;
	// The writer keeps the bytes of the original text.
	EXPECT_TRUE(*json == text);
}
