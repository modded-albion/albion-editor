/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

// This test makes its own path shape system, so it can include the implementation.
#define LOCATOR_IMPLEMENTATIONS

#include <cstddef>
#include <cstdint>

#include <optional>
#include <span>
#include <vector>

#include <glm/geometric.hpp>
#include <glm/matrix.hpp>
#include <gtest/gtest.h>

#include "ECS/Components/Land.h"
#include "ECS/Components/MapPaths.h"
#include "ECS/Registry.h"
#include "ECS/Systems/Implementations/PathShapeSystem.h"
#include "ECS/Systems/ObjectModelSystemInterface.h"
#include "Editor/PathSpline.h"
#include "Resources/ResourceTypes.h"

using namespace moa;
using namespace moa::editor::paths;

namespace
{
void ExpectNear(glm::vec3 a, glm::vec3 b, float tolerance = 1.0e-4f)
{
	EXPECT_NEAR(a.x, b.x, tolerance);
	EXPECT_NEAR(a.y, b.y, tolerance);
	EXPECT_NEAR(a.z, b.z, tolerance);
}

/// A model system with one straight piece, 4 m long on x, for the road type 1.
class FakeModels final: public ecs::systems::ObjectModelSystemInterface
{
public:
	FakeModels()
	{
		piece.parts.resize(1);
		piece.boundsMin = {0.0f, 0.0f, -1.0f};
		piece.boundsMax = {4.0f, 1.5f, 1.0f};
	}
	void Update(ecs::Registry&, resources::ResourcesInterface&) override {}
	[[nodiscard]] const resources::RenderModel* TreeModel(int32_t) const override { return nullptr; }
	[[nodiscard]] const resources::RenderModel* SceneryModel(uint32_t) const override { return nullptr; }
	[[nodiscard]] const resources::RenderModel* PrefabModel(resources::ResourcesInterface&, const std::string&) override
	{
		return nullptr;
	}
	[[nodiscard]] const resources::RenderModel* RoadPieceModel(int32_t roadType, ecs::systems::RoadPiece kind,
	                                                           size_t variant) const override
	{
		return roadType == 1 && kind == ecs::systems::RoadPiece::Straight && variant == 0 ? &piece : nullptr;
	}
	[[nodiscard]] size_t RoadStraightCount(int32_t roadType) const override { return roadType == 1 ? 1 : 0; }
	[[nodiscard]] Stats GetStats() const override { return {}; }
	[[nodiscard]] bool Idle() const override { return true; }

	resources::RenderModel piece;
};
} // namespace

TEST(PathSpline, TheCatmullRomCurveGoesThroughEachPoint)
{
	const std::vector<glm::vec3> list {{0.0f, 0.0f, 0.0f}, {10.0f, 1.0f, 0.0f}, {10.0f, 2.0f, 10.0f}, {0.0f, 3.0f, 12.0f}};
	for (int i = 0; i < 4; ++i)
	{
		ExpectNear(CatmullRom(list, i, 0.0f), list[static_cast<size_t>(i)]);
	}
	ExpectNear(CatmullRom(list, 1, 1.0f), list[2]);
	// On a straight line with equal steps, a middle segment has an even speed.
	const std::vector<glm::vec3> line {{0.0f, 0.0f, 0.0f}, {4.0f, 0.0f, 0.0f}, {8.0f, 0.0f, 0.0f}, {12.0f, 0.0f, 0.0f}};
	ExpectNear(CatmullRom(line, 1, 0.5f), {6.0f, 0.0f, 0.0f});
	ExpectNear(CatmullRom(line, 1, 0.25f), {5.0f, 0.0f, 0.0f});
	// The padded form: t 0 gives the second point and t 1 the third point from the end.
	const std::vector<glm::vec3> padded {{-4.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f},  {4.0f, 0.0f, 0.0f},
	                                     {8.0f, 0.0f, 0.0f},  {12.0f, 0.0f, 0.0f}, {16.0f, 0.0f, 0.0f}};
	ExpectNear(CatmullRomAt(padded, 0.0f), padded[1]);
	ExpectNear(CatmullRomAt(padded, 1.0f), padded[3]);
	ExpectNear(CatmullRomAt(padded, 0.25f), {2.0f, 0.0f, 0.0f});
	// The game leaves the last small step out of the length.
	EXPECT_NEAR(CatmullRomLength(padded), 8.0f - 8.0f * 0.0625f / 8.0f, 1.0e-3f);
}

TEST(PathSpline, AClosedPathIsALoop)
{
	std::vector<glm::vec3> loop {
	    {0.0f, 0.0f, 0.0f}, {20.0f, 0.0f, 0.0f}, {20.0f, 0.0f, 20.0f}, {0.0f, 0.0f, 20.0f}, {1.0f, 5.0f, 1.0f}};
	EXPECT_TRUE(IsCycle(loop));
	loop.back() = {3.0f, 0.0f, 0.0f};
	EXPECT_FALSE(IsCycle(loop));
	EXPECT_FALSE(IsCycle(std::span(loop).first(4)));
}

TEST(PathSpline, TheSmoothPathHasPointsAboutOneStepApart)
{
	const std::vector<glm::vec3> path {{0.0f, 0.0f, 0.0f}, {20.0f, 0.0f, 0.0f}, {40.0f, 0.0f, 10.0f}, {60.0f, 0.0f, 10.0f}};
	const auto smooth = SmoothPath(path, 8.0f);
	ASSERT_GE(smooth.size(), 8u);
	// The curve starts at the first point and ends at the last point.
	ExpectNear(CatmullRomAt(smooth, 0.0f), path.front(), 1.0e-3f);
	ExpectNear(CatmullRomAt(smooth, 1.0f), path.back(), 1.0e-3f);
	for (size_t i = 2; i + 3 < smooth.size(); ++i)
	{
		const float step = glm::length(glm::vec2(smooth[i].x - smooth[i - 1].x, smooth[i].z - smooth[i - 1].z));
		EXPECT_NEAR(step, 8.0f, 1.5f) << i;
	}
	// The game makes no curve for fewer than 2 points or 2 points that are nearly the same.
	EXPECT_TRUE(SmoothPath(std::span(path).first(1), 8.0f).empty());
	EXPECT_TRUE(SmoothPath(std::vector<glm::vec3> {{0.0f, 0.0f, 0.0f}, {0.05f, 0.0f, 0.0f}}, 8.0f).empty());
	// A path of 2 points that is shorter than 3 m becomes 3 m long.
	const auto twoPoints = SmoothPath(std::vector<glm::vec3> {{0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}}, 8.0f);
	ASSERT_EQ(twoPoints.size(), 5u);
	ExpectNear(CatmullRomAt(twoPoints, 1.0f), {3.0f, 0.0f, 0.0f});
}

TEST(PathSpline, SamplesFollowTheCurve)
{
	const std::vector<glm::vec3> line {{0.0f, 0.0f, 0.0f}, {10.0f, 0.0f, 0.0f}, {20.0f, 0.0f, 0.0f}};
	const auto curve = SampleCurve(line, 8.0f, 2.0f);
	ASSERT_GE(curve.size(), 8u);
	ExpectNear(curve.front().position, line.front(), 1.0e-3f);
	ExpectNear(curve.back().position, line.back(), 1.0e-3f);
	EXPECT_NEAR(CurveLength(curve), 20.0f, 0.05f);
	for (size_t i = 1; i < curve.size(); ++i)
	{
		EXPECT_GT(curve[i].distance, curve[i - 1].distance);
		EXPECT_NEAR(curve[i].position.z, 0.0f, 1.0e-4f);
	}
	ExpectNear(PointAtDistance(curve, 5.0f), {5.0f, 0.0f, 0.0f}, 0.05f);
	// Before the start and after the end, the point goes on along the line of the end.
	ExpectNear(PointAtDistance(curve, -2.0f), {-2.0f, 0.0f, 0.0f}, 0.05f);
	ExpectNear(PointAtDistance(curve, 22.0f), {22.0f, 0.0f, 0.0f}, 0.05f);
}

TEST(PathSpline, DropOnLandUsesTheLandWhereItIs)
{
	auto curve = SampleCurve(std::vector<glm::vec3> {{0.0f, 5.0f, 0.0f}, {4.0f, 5.0f, 0.0f}}, 1.0f, 1.0f);
	ASSERT_GE(curve.size(), 4u);
	DropOnLand(curve, [](glm::vec2 ground) { return ground.x < 2.5f ? std::optional<float>(ground.x) : std::nullopt; }, 0.5f);
	EXPECT_FLOAT_EQ(curve[1].position.y, curve[1].position.x + 0.5f);
	EXPECT_FLOAT_EQ(curve.back().position.y, 5.5f);
}

TEST(PathSpline, TheSectionPickerIsTheGeneratorOfTheGame)
{
	// The state starts at the position of the path plus 12345678, and each pick shifts it left 13, right 17 and left 5.
	SectionPicker picker(0);
	uint32_t state = 12345678u;
	for (int i = 0; i < 5; ++i)
	{
		state ^= state << 13;
		state ^= state >> 17;
		state ^= state << 5;
		EXPECT_EQ(picker.Next(3), (state & 0x7fffffffu) % 3);
	}
}

TEST(PathSpline, OneSectionRepeatsAndTheLastIsCut)
{
	const auto curve = SampleCurve(std::vector<glm::vec3> {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 10.0f}}, 8.0f, 0.5f);
	SectionSet sections {.straights = {{.start = 0.0f, .length = 4.0f}}};
	auto places = PlacePieces(curve, sections, 0, false);
	ASSERT_EQ(places.size(), 3u); // 0-4, 4-8 and 8-10
	ExpectNear(places[0].from, {0.0f, 0.0f, 0.0f}, 0.02f);
	ExpectNear(places[1].from, {0.0f, 0.0f, 4.0f}, 0.02f);
	ExpectNear(places[2].to, {0.0f, 0.0f, 10.0f}, 0.02f);

	// With the inset, the sections overlap.
	sections.inset = 1.0f;
	places = PlacePieces(curve, sections, 0, false);
	ASSERT_EQ(places.size(), 4u); // starts at 0, 3, 6 and 9
	ExpectNear(places[1].from, {0.0f, 0.0f, 3.0f}, 0.02f);

	// Only whole sections: 10 / 4 rounds to 2 sections of 4 m, because the game rounds a half to the even number.
	sections.inset = 0.0f;
	sections.onlyWholeSections = true;
	places = PlacePieces(curve, sections, 0, false);
	ASSERT_EQ(places.size(), 2u);
	ExpectNear(places[1].to, {0.0f, 0.0f, 8.0f}, 0.02f);
}

TEST(PathSpline, CapsTurnBackFromTheEnds)
{
	const auto curve = SampleCurve(std::vector<glm::vec3> {{0.0f, 0.0f, 0.0f}, {10.0f, 0.0f, 0.0f}}, 8.0f, 0.5f);
	const SectionSet sections {.straights = {{.start = 0.0f, .length = 5.0f}},
	                           .cap = PieceFrame {.start = 0.0f, .length = 1.0f},
	                           .capEnd = PieceFrame {.start = 0.0f, .length = 1.5f}};
	const auto places = PlacePieces(curve, sections, 0, false);
	ASSERT_EQ(places.size(), 4u);
	EXPECT_EQ(places[2].kind, PieceKind::Cap);
	ExpectNear(places[2].from, {0.0f, 0.0f, 0.0f}, 0.02f);
	ExpectNear(places[2].to, {-1.0f, 0.0f, 0.0f}, 0.02f);
	EXPECT_EQ(places[3].kind, PieceKind::CapEnd);
	ExpectNear(places[3].from, {10.0f, 0.0f, 0.0f}, 0.02f);
	ExpectNear(places[3].to, {8.5f, 0.0f, 0.0f}, 0.02f);
	// A loop has no caps.
	EXPECT_EQ(PlacePieces(curve, sections, 0, true).size(), 2u);
}

TEST(PathSpline, ManySectionsArePickedForEachPath)
{
	const auto curve = SampleCurve(std::vector<glm::vec3> {{0.0f, 0.0f, 0.0f}, {40.0f, 0.0f, 0.0f}}, 8.0f, 0.5f);
	const SectionSet sections {.straights = {{.start = 0.0f, .length = 4.0f}, {.start = 0.0f, .length = 2.0f}}};
	const auto places = PlacePieces(curve, sections, 7, false);
	ASSERT_EQ(places.size(), 10u); // each section starts 4 m after the last one, the longest section
	SectionPicker picker(7);
	for (const auto& place : places)
	{
		EXPECT_EQ(place.variant, picker.Next(2));
	}
}

TEST(PathSpline, ThePieceMatrixPutsTheXOfThePieceOnThePlace)
{
	const PiecePlace place {.from = {10.0f, 2.0f, 5.0f}, .to = {13.0f, 2.0f, 9.0f}}; // 5 m long
	const PieceFrame frame {.start = -1.0f, .length = 4.0f};
	const auto world = PieceMatrix(place, frame);
	ExpectNear(glm::vec3(world * glm::vec4(-1.0f, 0.0f, 0.0f, 1.0f)), place.from);
	ExpectNear(glm::vec3(world * glm::vec4(3.0f, 0.0f, 0.0f, 1.0f)), place.to);
	// The side and the up axes keep their length; only the axis along the path stretches.
	EXPECT_NEAR(glm::length(glm::vec3(world[1])), 1.0f, 1.0e-5f);
	EXPECT_NEAR(glm::length(glm::vec3(world[2])), 1.0f, 1.0e-5f);
	EXPECT_GT(glm::determinant(world), 0.0f);
	// The z of the piece goes to the right of the path, as in the game: (-forward z, 0, forward x).
	ExpectNear(glm::vec3(world[2]), {-0.8f, 0.0f, 0.6f});
	ExpectNear(glm::vec3(world[1]), {0.0f, 1.0f, 0.0f});
}

TEST(PathShapeSystem, MakesAShapeOnlyWhenItsSourceChanges)
{
	ecs::Registry registry;
	registry.Context().emplace<ecs::components::RoadTypes>(ecs::components::RoadTypes {
	    .names = {"Fence", "DryStoneWall"},
	    .shapes = {{}, {.width = 3.0f, .heightAdjust = -0.5f, .onlyWholeSections = false, .stepSize = 4.0f}}});
	const auto entity = registry.Create();
	registry.Assign<ecs::components::MapPath>(
	    entity,
	    ecs::components::MapPath {
	        .sourceIndex = 0, .roadType = 1, .points = {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 12.0f}}, .finishedDistance = 12.0f});
	FakeModels models;
	ecs::systems::PathShapeSystem system;
	system.Update(registry, models);
	ASSERT_TRUE(registry.Has<ecs::components::PathShape>(entity));
	const auto& shape = registry.Get<ecs::components::PathShape>(entity);
	EXPECT_EQ(shape.pieces.size(), 3u);
	EXPECT_EQ(shape.curve.size(), shape.sides.size());
	// With no land, the pieces keep the height of the path, with the height adjustment of the road set and 0.3 m.
	EXPECT_NEAR(shape.pieces[0].world[3].y, -0.2f, 1.0e-4f);
	EXPECT_EQ(system.ShapesMade(), 1u);

	system.Update(registry, models);
	EXPECT_EQ(system.ShapesMade(), 1u);

	// A moved point makes the shape again.
	registry.Get<ecs::components::MapPath>(entity).points[1].x = 3.0f;
	system.Update(registry, models);
	EXPECT_EQ(system.ShapesMade(), 2u);

	// The land gives the heights of the curve; a change of the land makes the shape again.
	auto& land = registry.Context().emplace<ecs::components::LandHeights>(ecs::components::LandHeights {
	    .heights = terrain::Heightfield(3, {-20.0f, -20.0f}, {20.0f, 20.0f}, std::vector<float>(9, 7.0f))});
	system.Update(registry, models);
	EXPECT_EQ(system.ShapesMade(), 3u);
	EXPECT_NEAR(registry.Get<ecs::components::PathShape>(entity).curve[1].y, 7.0f, 1.0e-4f);
	EXPECT_NEAR(registry.Get<ecs::components::PathShape>(entity).pieces[0].world[3].y, 6.8f, 1.0e-4f);
	land.MarkChanged({});
	system.Update(registry, models);
	EXPECT_EQ(system.ShapesMade(), 4u);

	// A road set with no piece gives no pieces.
	registry.Get<ecs::components::MapPath>(entity).roadType = 0;
	system.Update(registry, models);
	EXPECT_EQ(system.ShapesMade(), 5u);
	EXPECT_TRUE(registry.Get<ecs::components::PathShape>(entity).pieces.empty());
}
