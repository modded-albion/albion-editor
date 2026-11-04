/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

// This test makes its own command system, so it can include the implementation.
#define LOCATOR_IMPLEMENTATIONS

#include <cstddef>
#include <cstdint>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>
#include <moa/gamestate/GameState.h>
#include <moa/gamestate/GameStateWriter.h>
#include <moa/unitymesh/RoadSet.h>
#include <nlohmann/json.hpp>

#include "ECS/Archetypes/MapObjectArchetypes.h"
#include "ECS/Archetypes/PathArchetypes.h"
#include "ECS/Commands/PathCommands.h"
#include "ECS/Components/Editing.h"
#include "ECS/Components/MapPaths.h"
#include "ECS/Registry.h"
#include "ECS/Systems/Implementations/CommandSystem.h"
#include "Editor/MapSaver.h"
#include "Editor/PathGeometry.h"
#include "TestData.h"

using namespace moa;
using Ordered = nlohmann::ordered_json;
using ecs::components::MapPath;

namespace
{
/// A small GameState with three paths. The first and the last are fully built; the second is built for 2 m.
constexpr auto k_GameState = R"({
    "m_header": 815991328,
    "m_buildings": [],
    "m_paths": [
        {"m_roadType": 7, "m_path": [{"x": 0.0, "y": 1.0, "z": 0.0}, {"x": 3.0, "y": 1.0, "z": 4.0}],
         "m_isPlayerPath": false, "m_isConstructionValid": true, "m_cachedIndex": 0, "m_finishedDistance": 5.0,
         "m_cachedLength": 5.0, "m_cachedLocStep": 0.16, "m_roadPieces": [{}, {}]},
        {"m_roadType": 10, "m_path": [{"x": 10.0, "y": 2.0, "z": 0.0}, {"x": 10.0, "y": 2.0, "z": 5.0},
                                      {"x": 10.0, "y": 2.0, "z": 10.0}],
         "m_isPlayerPath": true, "m_isConstructionValid": true, "m_cachedIndex": 1, "m_finishedDistance": 2.0,
         "m_cachedLength": 10.0, "m_cachedLocStep": 0.08},
        {"m_roadType": 2, "m_path": [{"x": -5.0, "y": 0.5, "z": -5.0}, {"x": -5.0, "y": 0.5, "z": -1.0}],
         "m_isPlayerPath": false, "m_isConstructionValid": true, "m_cachedIndex": 2, "m_finishedDistance": 4.0,
         "m_cachedLength": 4.0, "m_cachedLocStep": 0.2}
    ],
    "m_pathBreaks": [],
    "m_pathUndo": {"m_entries": [], "m_head": 0},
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

/// The path entities in the order of the original list.
std::vector<entt::entity> Paths(ecs::Registry& registry)
{
	std::vector<entt::entity> paths;
	for (const auto& [entity, path] : registry.View<const MapPath>().each())
	{
		paths.push_back(entity);
	}
	std::ranges::sort(paths, {}, [&](entt::entity entity) { return registry.Get<MapPath>(entity).sourceIndex; });
	return paths;
}

const ecs::commands::LandHeight k_NoLand = [](glm::vec2) { return std::optional<float> {}; };
} // namespace

// ---- The reader and the writer ----------------------------------------------------------------------------------

TEST(Paths, ReadsThePaths)
{
	const auto state = Parse(k_GameState);
	ASSERT_EQ(state.paths.size(), 3u);
	EXPECT_EQ(state.paths[1].roadType, 10);
	ASSERT_EQ(state.paths[1].points.size(), 3u);
	EXPECT_FLOAT_EQ(state.paths[1].points[2].z, 10.0f);
	EXPECT_TRUE(state.paths[1].playerPath);
	EXPECT_FLOAT_EQ(state.paths[1].finishedDistance, 2.0f);
	EXPECT_FLOAT_EQ(state.paths[2].cachedLocStep, 0.2f);
}

TEST(Paths, AnEditorRoundTripWithNoEditWritesTheOriginal)
{
	const auto state = Parse(k_GameState);
	ecs::Registry registry;
	EXPECT_EQ(ecs::archetypes::CreatePaths(registry, state), 3u);
	EXPECT_EQ(Write(k_GameState, editor::CollectEdits(registry, state)), Ordered::parse(k_GameState));
}

TEST(Paths, AMoveChangesOnlyThatPointAndTheValuesTheGameComputes)
{
	const auto state = Parse(k_GameState);
	ecs::Registry registry;
	ecs::archetypes::CreatePaths(registry, state);
	ecs::systems::CommandSystem commands(registry);
	const auto paths = Paths(registry);

	auto move = ecs::commands::MakeMovePathPoint(registry, paths[0], 1, {6.0f, 8.0f}, k_NoLand, 1);
	ASSERT_TRUE(move);
	commands.Execute(std::move(*move));

	auto expected = Ordered::parse(k_GameState);
	auto& path = expected["m_paths"][0];
	path["m_path"][1]["x"] = 6.0f;
	path["m_path"][1]["z"] = 8.0f;
	// The path was fully built, so it stays fully built: the game limits the built distance to the new length.
	path["m_finishedDistance"] = 2.0f * editor::paths::PolylineLength(registry.Get<MapPath>(paths[0]).points);
	path["m_cachedLength"] = 0.0f;
	path["m_cachedLocStep"] = 0.0f;
	EXPECT_EQ(Write(k_GameState, editor::CollectEdits(registry, state)), expected);

	// After an undo, the file is the original again.
	EXPECT_TRUE(commands.Undo());
	EXPECT_EQ(Write(k_GameState, editor::CollectEdits(registry, state)), Ordered::parse(k_GameState));
}

TEST(Paths, APathThatIsNotFullyBuiltKeepsItsBuiltDistance)
{
	const auto state = Parse(k_GameState);
	ecs::Registry registry;
	ecs::archetypes::CreatePaths(registry, state);
	const auto paths = Paths(registry);
	auto saved = editor::SavedPath(registry.Get<MapPath>(paths[1]), state.paths[1], 1);
	EXPECT_FLOAT_EQ(saved.cachedLength, 10.0f); // no change, so the values stay

	auto change = ecs::commands::MakeSetRoadType(registry, paths[1], 11, 27);
	ASSERT_TRUE(change);
	(*change)->Do(registry);
	saved = editor::SavedPath(registry.Get<MapPath>(paths[1]), state.paths[1], 1);
	EXPECT_EQ(saved.roadType, 11);
	EXPECT_FLOAT_EQ(saved.finishedDistance, 2.0f);
	EXPECT_FLOAT_EQ(saved.cachedLength, 0.0f);
	EXPECT_FLOAT_EQ(saved.cachedLocStep, 0.0f);
}

TEST(Paths, ADeletedPathIsNotWrittenAndTheIndicesFollow)
{
	const auto state = Parse(k_GameState);
	ecs::Registry registry;
	ecs::archetypes::CreatePaths(registry, state);
	const auto paths = Paths(registry);
	auto remove = ecs::commands::MakeDeletePath(registry, paths[0]);
	ASSERT_TRUE(remove);
	(*remove)->Do(registry);

	const auto written = Write(k_GameState, editor::CollectEdits(registry, state));
	ASSERT_EQ(written["m_paths"].size(), 2u);
	EXPECT_EQ(written["m_paths"][0]["m_roadType"], 10);
	EXPECT_EQ(written["m_paths"][0]["m_cachedIndex"], 0);
	EXPECT_EQ(written["m_paths"][1]["m_cachedIndex"], 1);
	EXPECT_EQ(written["m_debug"], Ordered::parse(k_GameState)["m_debug"]);
}

TEST(Paths, TheWriterRefusesADeleteWhileBreaksReferToPaths)
{
	auto original = Ordered::parse(k_GameState);
	original["m_pathBreaks"] = Ordered::array({Ordered::object({{"m_pathIndex", 2}})});
	const auto text = original.dump();
	const auto state = Parse(text);
	auto edited = gamestate::Unchanged(state);
	edited.paths->erase(edited.paths->begin());
	EXPECT_FALSE(gamestate::WriteGameState(text, edited));
}

TEST(Paths, RealStartMapRoundTrip)
{
	const std::filesystem::path path = moa::test::ExtractedFolder() / "seedmoa.bytes";
	if (!std::filesystem::exists(path))
	{
		GTEST_SKIP() << "no extracted seedmoa at " << path.string();
	}
	std::ifstream file(path, std::ios::binary);
	const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
	const auto state = Parse(text);
	EXPECT_EQ(state.paths.size(), 158u);
	ecs::Registry registry;
	ecs::archetypes::CreateMapObjects(registry, state);
	ecs::archetypes::CreatePaths(registry, state);
	const auto original = Ordered::parse(text);
	EXPECT_EQ(Write(text, editor::CollectEdits(registry, state)), original);

	// Move one point of one path: only that path changes, and only the point and the values that the game computes.
	const auto paths = Paths(registry);
	const auto& before = registry.Get<MapPath>(paths[40]).points[0];
	auto move = ecs::commands::MakeMovePathPoint(registry, paths[40], 0, {before.x + 2.0f, before.z}, k_NoLand, 1);
	ASSERT_TRUE(move);
	(*move)->Do(registry);
	const auto written = Write(text, editor::CollectEdits(registry, state));
	for (const auto& [key, value] : original.items())
	{
		if (key != "m_paths")
		{
			EXPECT_EQ(written[key], value) << key;
		}
	}
	for (size_t i = 0; i < original["m_paths"].size(); ++i)
	{
		const auto& a = original["m_paths"][i];
		const auto& b = written["m_paths"][i];
		if (i != 40)
		{
			EXPECT_EQ(a, b) << i;
			continue;
		}
		for (const auto& [key, value] : a.items())
		{
			const bool mayChange =
			    key == "m_path" || key == "m_finishedDistance" || key == "m_cachedLength" || key == "m_cachedLocStep";
			if (!mayChange)
			{
				EXPECT_EQ(b[key], value) << key;
			}
		}
		EXPECT_EQ(b["m_cachedLength"], 0.0);
		EXPECT_NE(b["m_path"][0], a["m_path"][0]);
		for (size_t point = 1; point < a["m_path"].size(); ++point)
		{
			EXPECT_EQ(b["m_path"][point], a["m_path"][point]);
		}
	}
}

// ---- The commands -----------------------------------------------------------------------------------------------

TEST(PathCommands, ADragIsOneEntryAndUndoPutsThePointBack)
{
	ecs::Registry registry;
	ecs::archetypes::CreatePaths(registry, Parse(k_GameState));
	ecs::systems::CommandSystem commands(registry);
	const auto path = Paths(registry)[1];
	for (int frame = 1; frame <= 5; ++frame)
	{
		auto move = ecs::commands::MakeMovePathPoint(
		    registry, path, 1, {10.0f + static_cast<float>(frame), 5.0f},
		    [](glm::vec2 ground) { return std::optional<float> {ground.x}; }, 3);
		ASSERT_TRUE(move);
		commands.Execute(std::move(*move));
	}
	commands.EndMerge();
	EXPECT_EQ(commands.Descriptions().size(), 1u);
	EXPECT_FLOAT_EQ(registry.Get<MapPath>(path).points[1].x, 15.0f);
	// The land is 5 m higher at the new position, so the point is 5 m higher.
	EXPECT_FLOAT_EQ(registry.Get<MapPath>(path).points[1].y, 7.0f);
	EXPECT_TRUE(commands.Undo());
	EXPECT_FLOAT_EQ(registry.Get<MapPath>(path).points[1].x, 10.0f);
	EXPECT_FLOAT_EQ(registry.Get<MapPath>(path).points[1].y, 2.0f);
}

TEST(PathCommands, InsertPutsAPointOnTheNearestSegment)
{
	ecs::Registry registry;
	ecs::archetypes::CreatePaths(registry, Parse(k_GameState));
	const auto path = Paths(registry)[1];
	auto insert = ecs::commands::MakeInsertPathPoint(registry, path, {11.0f, 7.5f});
	ASSERT_TRUE(insert);
	(*insert)->Do(registry);
	const auto& points = registry.Get<MapPath>(path).points;
	ASSERT_EQ(points.size(), 4u);
	EXPECT_FLOAT_EQ(points[2].x, 10.0f);
	EXPECT_FLOAT_EQ(points[2].z, 7.5f);
	EXPECT_FLOAT_EQ(points[2].y, 2.0f);
	(*insert)->Undo(registry);
	EXPECT_EQ(registry.Get<MapPath>(path).points.size(), 3u);
}

TEST(PathCommands, APathKeepsTwoPoints)
{
	ecs::Registry registry;
	ecs::archetypes::CreatePaths(registry, Parse(k_GameState));
	const auto paths = Paths(registry);
	EXPECT_FALSE(ecs::commands::MakeDeletePathPoint(registry, paths[0], 0));
	auto remove = ecs::commands::MakeDeletePathPoint(registry, paths[1], 1);
	ASSERT_TRUE(remove);
	(*remove)->Do(registry);
	EXPECT_EQ(registry.Get<MapPath>(paths[1]).points.size(), 2u);
	EXPECT_FALSE(ecs::commands::MakeDeletePathPoint(registry, paths[1], 0));
	EXPECT_FALSE(ecs::commands::MakeDeletePathPoint(registry, paths[1], 5));
}

TEST(PathCommands, TheRoadTypeMustBeARoadSet)
{
	ecs::Registry registry;
	ecs::archetypes::CreatePaths(registry, Parse(k_GameState));
	const auto path = Paths(registry)[0];
	EXPECT_FALSE(ecs::commands::MakeSetRoadType(registry, path, 27, 27));
	EXPECT_FALSE(ecs::commands::MakeSetRoadType(registry, path, -1, 27));
	EXPECT_FALSE(ecs::commands::MakeSetRoadType(registry, path, 7, 27)); // no change
	EXPECT_TRUE(ecs::commands::MakeSetRoadType(registry, path, 8, 27));
}

TEST(PathCommands, DeleteHidesThePathAndUndoBringsItBack)
{
	ecs::Registry registry;
	ecs::archetypes::CreatePaths(registry, Parse(k_GameState));
	const auto path = Paths(registry)[2];
	registry.Assign<ecs::components::SelectedPath>(path);
	auto remove = ecs::commands::MakeDeletePath(registry, path);
	ASSERT_TRUE(remove);
	(*remove)->Do(registry);
	EXPECT_TRUE(registry.Has<ecs::components::Removed>(path));
	EXPECT_FALSE(registry.Has<ecs::components::SelectedPath>(path));
	EXPECT_FALSE(ecs::commands::MakeDeletePath(registry, path));
	(*remove)->Undo(registry);
	EXPECT_FALSE(registry.Has<ecs::components::Removed>(path));
	EXPECT_EQ(registry.Get<MapPath>(path).roadType, 2);
}

// ---- The geometry -----------------------------------------------------------------------------------------------

TEST(PathGeometry, FindsTheNearestPointAndSegment)
{
	const std::vector<glm::vec3> points {{0.0f, 0.0f, 0.0f}, {10.0f, 2.0f, 0.0f}, {10.0f, 2.0f, 10.0f}};
	const auto point = editor::paths::FindNearestPoint(points, {9.0f, 1.0f});
	ASSERT_TRUE(point);
	EXPECT_EQ(point->index, 1u);
	const auto segment = editor::paths::FindNearestSegment(points, {5.0f, 1.0f});
	ASSERT_TRUE(segment);
	EXPECT_EQ(segment->index, 0u);
	EXPECT_FLOAT_EQ(segment->along, 0.5f);
	EXPECT_FLOAT_EQ(segment->position.y, 1.0f);
	EXPECT_FLOAT_EQ(segment->distance, 1.0f);
	EXPECT_FALSE(editor::paths::FindNearestSegment(std::span(points).first(1), {0.0f, 0.0f}));
	EXPECT_FLOAT_EQ(editor::paths::PolylineLength(std::vector<glm::vec3> {{0.0f, 0.0f, 0.0f}, {3.0f, 0.0f, 4.0f}}), 5.0f);
}

// ---- New paths --------------------------------------------------------------------------------------------------

TEST(PathCommands, ANewPathKeepsTheRulesOfTheGame)
{
	using ecs::commands::CheckNewPath;
	const std::vector<glm::vec3> good {{0.0f, 1.0f, 0.0f}, {4.0f, 1.0f, 0.0f}, {8.0f, 1.0f, 3.0f}};
	EXPECT_TRUE(CheckNewPath(good, 7, 27));
	EXPECT_FALSE(CheckNewPath(good, 27, 27));
	EXPECT_FALSE(CheckNewPath(good, -1, 27));
	EXPECT_FALSE(CheckNewPath(std::span(good).first(1), 7, 27));
	const std::vector<glm::vec3> close {{0.0f, 1.0f, 0.0f}, {0.05f, 1.0f, 0.0f}, {4.0f, 1.0f, 0.0f}};
	EXPECT_FALSE(CheckNewPath(close, 7, 27));
	const std::vector<glm::vec3> shortPath {{0.0f, 1.0f, 0.0f}, {2.0f, 1.0f, 0.0f}};
	EXPECT_FALSE(CheckNewPath(shortPath, 7, 27));
	const std::vector<glm::vec3> nan {{0.0f, 1.0f, 0.0f}, {std::numeric_limits<float>::quiet_NaN(), 1.0f, 0.0f}};
	EXPECT_FALSE(CheckNewPath(nan, 7, 27));
}

TEST(PathCommands, AddIsOneCommandAndUndoRemovesThePath)
{
	const auto state = Parse(k_GameState);
	ecs::Registry registry;
	ecs::archetypes::CreatePaths(registry, state);
	ecs::systems::CommandSystem commands(registry);
	auto add = ecs::commands::MakeAddPath(registry, {{20.0f, 3.0f, 0.0f}, {20.0f, 3.0f, 6.0f}, {24.0f, 3.0f, 9.0f}}, 10, 27);
	ASSERT_TRUE(add);
	const auto* command = add->get();
	commands.Execute(std::move(*add));
	const auto entity = command->Added();
	ASSERT_TRUE(registry.Valid(entity));
	const auto& path = registry.Get<MapPath>(entity);
	EXPECT_EQ(path.sourceIndex, -1);
	EXPECT_EQ(path.templateIndex, 1); // the first original path of road type 10
	EXPECT_EQ(path.roadType, 10);
	EXPECT_EQ(commands.Descriptions().size(), 1u);

	EXPECT_TRUE(commands.Undo());
	EXPECT_TRUE(registry.Has<ecs::components::Removed>(entity));
	EXPECT_EQ(Write(k_GameState, editor::CollectEdits(registry, state)), Ordered::parse(k_GameState));
	EXPECT_TRUE(commands.Redo());
	EXPECT_FALSE(registry.Has<ecs::components::Removed>(entity));
}

TEST(Paths, ANewPathIsWrittenAfterTheOriginalPaths)
{
	const auto state = Parse(k_GameState);
	ecs::Registry registry;
	ecs::archetypes::CreatePaths(registry, state);
	const std::vector<glm::vec3> points {{20.0f, 3.0f, 0.0f}, {20.0f, 3.0f, 6.0f}, {28.0f, 3.5f, 12.0f}};
	auto add = ecs::commands::MakeAddPath(registry, points, 4, 27);
	ASSERT_TRUE(add);
	(*add)->Do(registry);

	const auto written = Write(k_GameState, editor::CollectEdits(registry, state));
	ASSERT_EQ(written["m_paths"].size(), 4u);
	const auto original = Ordered::parse(k_GameState);
	for (size_t i = 0; i < 3; ++i)
	{
		EXPECT_EQ(written["m_paths"][i], original["m_paths"][i]);
	}
	const auto& added = written["m_paths"][3];
	EXPECT_EQ(added["m_roadType"], 4);
	EXPECT_EQ(added["m_cachedIndex"], 3);
	ASSERT_EQ(added["m_path"].size(), 3u);
	EXPECT_FLOAT_EQ(added["m_path"][2]["x"].get<float>(), 28.0f);
	EXPECT_FLOAT_EQ(added["m_path"][2]["y"].get<float>(), 3.5f);
	EXPECT_EQ(added["m_isPlayerPath"], false);
	EXPECT_EQ(added["m_isConstructionValid"], true);
	// The game computes the length and the step; the built distance is longer than the path, so it is fully built.
	EXPECT_FLOAT_EQ(added["m_cachedLength"].get<float>(), 0.0f);
	EXPECT_FLOAT_EQ(added["m_cachedLocStep"].get<float>(), 0.0f);
	EXPECT_FLOAT_EQ(added["m_finishedDistance"].get<float>(), 2.0f * editor::paths::PolylineLength(points));
	// The new record copies the keys of the first original path, so it has the same keys in the same order.
	std::vector<std::string> keys;
	std::vector<std::string> templateKeys;
	for (const auto& [key, value] : added.items())
	{
		keys.push_back(key);
	}
	for (const auto& [key, value] : original["m_paths"][0].items())
	{
		templateKeys.push_back(key);
	}
	EXPECT_EQ(keys, templateKeys);
}

TEST(Paths, TheWriterRefusesANewPathBeforeAnOriginalPath)
{
	const auto state = Parse(k_GameState);
	auto edited = gamestate::Unchanged(state);
	gamestate::EditedRecord<gamestate::Path> added {.value = state.paths[0], .sourceIndex = -1, .copyOf = 0};
	edited.paths->insert(edited.paths->begin(), added);
	EXPECT_FALSE(gamestate::WriteGameState(k_GameState, edited));
	edited.paths->erase(edited.paths->begin());
	edited.paths->push_back(added);
	EXPECT_TRUE(gamestate::WriteGameState(k_GameState, edited));
}

// ---- The RoadSet reader -----------------------------------------------------------------------------------------

namespace
{
/// The bytes of the script fields of a RoadSet, in the serialized order, as the game data has them.
class RoadSetBytes
{
public:
	void PPtr(int32_t fileId, int64_t pathId)
	{
		Put(fileId);
		Put(pathId);
	}
	void PPtrs(int count)
	{
		for (int i = 0; i < count; ++i)
		{
			PPtr(0, 0);
		}
	}
	void Array(std::initializer_list<int64_t> pathIds)
	{
		Put(static_cast<int32_t>(pathIds.size()));
		for (const auto id : pathIds)
		{
			PPtr(2, id);
		}
	}
	void Float(float value) { Put(value); }
	void Floats(int count)
	{
		for (int i = 0; i < count; ++i)
		{
			Float(0.5f);
		}
	}
	void Int(int32_t value) { Put(value); }
	void Bool(bool value)
	{
		bytes.push_back(std::byte {value ? uint8_t {1} : uint8_t {0}});
		bytes.resize((bytes.size() + 3) / 4 * 4);
	}
	void Bools(int count)
	{
		for (int i = 0; i < count; ++i)
		{
			Bool(true);
		}
	}
	void Text(std::string_view text)
	{
		Put(static_cast<int32_t>(text.size()));
		for (const char c : text)
		{
			bytes.push_back(static_cast<std::byte>(c));
		}
		bytes.resize((bytes.size() + 3) / 4 * 4);
	}

	std::vector<std::byte> bytes;

private:
	template <typename T>
	void Put(T value)
	{
		const auto* raw = reinterpret_cast<const std::byte*>(&value);
		bytes.insert(bytes.end(), raw, raw + sizeof(T));
	}
};

std::vector<std::byte> MakeRoadSet()
{
	RoadSetBytes b;
	b.PPtr(2, 11); // the end
	b.PPtr(2, 12); // the straight
	b.Array({13, 14});
	b.PPtrs(4);
	b.PPtr(2, 15); // the cap
	b.PPtr(2, 17); // the end cap
	b.PPtrs(3);
	b.PPtr(2, 16); // the construction
	b.Float(-0.45f);
	b.Bool(true);
	b.Bools(3);
	b.Int(3);
	b.PPtrs(6);
	b.Floats(1);
	b.Int(3);
	b.PPtrs(1);
	b.Floats(1);
	b.PPtrs(7);
	b.Floats(1);
	b.Text("Timber");
	b.Bool(true);    // a perimeter
	b.PPtr(3, 1140); // the water material
	b.Array({20});
	b.Array({});
	b.Float(1.7f); // the level of the water
	b.Bool(true);
	b.Floats(4);
	b.Bool(true);
	b.Floats(6);
	b.Bool(true); // a ravine
	b.Floats(3);
	b.Int(1);
	b.Int(2);
	b.Floats(5);
	b.Bool(true);   // only the splat
	b.Float(0.25f); // the terrain adjustment
	b.Floats(1);
	b.Float(1.0f); // the inner height width
	b.Float(4.0f); // the outer height width
	b.Floats(2);
	b.Bool(true);
	b.Bool(true); // a pavement
	b.Bool(true); // blocks navigation
	b.Bools(8);
	b.Bool(false); // a conveyor
	b.Float(3.5f); // the width
	b.Floats(4);
	b.Float(0.2f); // the extrude inset
	b.Floats(1);
	b.Bool(false);
	b.Floats(2);
	b.Float(4.0f); // the handle raise
	b.PPtr(2, 4040);
	b.Int(7);      // the priority
	b.Float(8.0f); // the step size
	// The audio events and the rest follow; the reader stops before them.
	b.Floats(9);
	return std::move(b.bytes);
}
} // namespace

TEST(RoadSet, ReadsTheFieldsThatShowAPath)
{
	const auto bytes = MakeRoadSet();
	const auto set = unitymesh::ReadRoadSet(bytes);
	ASSERT_TRUE(set) << set.GetError().message;
	EXPECT_EQ(set->prefabEnd.pathId, 11);
	EXPECT_EQ(set->prefabStraight.fileId, 2);
	EXPECT_EQ(set->prefabStraight.pathId, 12);
	ASSERT_EQ(set->prefabStraights.size(), 2u);
	EXPECT_EQ(set->prefabStraights[1].pathId, 14);
	EXPECT_EQ(set->prefabCap.pathId, 15);
	EXPECT_EQ(set->prefabCapEnd.pathId, 17);
	EXPECT_TRUE(set->isPerimeterType);
	EXPECT_FLOAT_EQ(set->createSurfaceLevel, 1.7f);
	EXPECT_TRUE(set->splatOnly);
	EXPECT_EQ(set->prefabConstruction.pathId, 16);
	EXPECT_FLOAT_EQ(set->heightAdjust, -0.45f);
	EXPECT_TRUE(set->onlyWholeSections);
	EXPECT_EQ(set->createSurfaceMaterial.pathId, 1140);
	EXPECT_TRUE(set->IsWater());
	EXPECT_TRUE(set->isRavine);
	EXPECT_FLOAT_EQ(set->terrainAdjust, 0.25f);
	EXPECT_FLOAT_EQ(set->heightWidthInner, 1.0f);
	EXPECT_FLOAT_EQ(set->heightWidthOuter, 4.0f);
	EXPECT_TRUE(set->isPavement);
	EXPECT_TRUE(set->blocksNavigation);
	EXPECT_FALSE(set->isConveyor);
	EXPECT_FLOAT_EQ(set->pathWidth, 3.5f);
	EXPECT_FLOAT_EQ(set->extrudeInset, 0.2f);
	EXPECT_FLOAT_EQ(set->handleRaise, 4.0f);
	EXPECT_EQ(set->priority, 7);
	EXPECT_FLOAT_EQ(set->stepSize, 8.0f);
}

TEST(RoadSet, AShortObjectIsAnError)
{
	auto bytes = MakeRoadSet();
	bytes.resize(bytes.size() / 2);
	EXPECT_FALSE(unitymesh::ReadRoadSet(bytes));
	// An array count that does not fit the data is an error, not a large allocation.
	std::vector<std::byte> bad(40, std::byte {0});
	bad[24] = std::byte {0xff};
	bad[25] = std::byte {0xff};
	bad[26] = std::byte {0xff};
	bad[27] = std::byte {0x7f};
	EXPECT_FALSE(unitymesh::ReadRoadSet(bad));
}
