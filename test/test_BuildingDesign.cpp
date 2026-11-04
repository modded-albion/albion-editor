/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <cmath>

#include <vector>

#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>
#include <gtest/gtest.h>
#include <moa/unitymesh/BuildingDesign.h>
#include <moa/unitymesh/UnityModel.h>

using namespace moa::unitymesh;

namespace
{
constexpr float k_Half = 0.70710678f;

// The hinge rotations that the house blocks of the game use (x, y, z, w as Unity writes them).
const glm::quat k_Up {k_Half, -k_Half, 0.0f, 0.0f};  // (-0.707, 0, 0, 0.707): forward is +y
const glm::quat k_Down {k_Half, k_Half, 0.0f, 0.0f}; // (0.707, 0, 0, 0.707): forward is -y
const glm::quat k_Left {k_Half, 0.0f, -k_Half, 0.0f};
const glm::quat k_Front {0.0f, 0.0f, 1.0f, 0.0f};
const glm::quat k_None {1.0f, 0.0f, 0.0f, 0.0f};

/// The hinges of the base "MABase2x2": Bottom, Top00, Top10, Top01, Top11.
std::vector<Hinge> BaseHinges()
{
	return {{{0.0f, 0.0f, 0.0f}, k_Down},
	        {{0.0f, 0.8f, 0.0f}, k_Up},
	        {{4.0f, 0.8f, 0.0f}, k_Up},
	        {{0.0f, 0.8f, 4.0f}, k_Up},
	        {{4.0f, 0.8f, 4.0f}, k_Up}};
}

/// The hinges of a house wall block: Left0, Right0, Top0, Bottom0, Front0, Back0.
std::vector<Hinge> WallHinges()
{
	return {{{-2.0f, 1.8f, 0.0f}, k_Left},  {{2.0f, 1.8f, 0.0f}, glm::quat {k_Half, 0.0f, k_Half, 0.0f}},
	        {{0.0f, 3.5f, 0.0f}, k_Up},     {{0.0f, 0.0f, 0.0f}, k_Down},
	        {{0.0f, 1.8f, -2.0f}, k_Front}, {{0.0f, 1.8f, 2.0f}, k_None}};
}

void ExpectNear(glm::vec3 actual, glm::vec3 expected)
{
	EXPECT_NEAR(actual.x, expected.x, 1e-4f);
	EXPECT_NEAR(actual.y, expected.y, 1e-4f);
	EXPECT_NEAR(actual.z, expected.z, 1e-4f);
}
} // namespace

TEST(BuildingDesign, ParsesTheBlocksAndTheLinks)
{
	auto design = ParseDesign("3|MABase2x2@|MA_WorkerHouse_Door_A@3^-259^1|MA_WorkerHouse_Roof_B@|2|1.3.0.1.0|2.3.1.2.-90|");
	ASSERT_TRUE(design) << design.GetError().message;
	ASSERT_EQ(design->blocks.size(), 3u);
	EXPECT_EQ(design->blocks[1], "MA_WorkerHouse_Door_A");
	ASSERT_EQ(design->links.size(), 2u);
	EXPECT_EQ(design->links[1].block, 2u);
	EXPECT_EQ(design->links[1].hinge, 3u);
	EXPECT_EQ(design->links[1].otherBlock, 1u);
	EXPECT_EQ(design->links[1].otherHinge, 2u);
	EXPECT_FLOAT_EQ(design->links[1].angle, -90.0f);
}

TEST(BuildingDesign, RefusesBadText)
{
	EXPECT_FALSE(ParseDesign(""));
	EXPECT_FALSE(ParseDesign("x|A@|0|"));
	EXPECT_FALSE(ParseDesign("2|A@|B@|1|1.0.5.0.0|")); // The link names block 5.
	EXPECT_FALSE(ParseDesign("2|A@|B@|1|1.0.0|"));     // The link has three numbers.
	EXPECT_FALSE(ParseDesign("2|A@|B@|3|1.0.0.1.0|")); // More links than the text holds.
}

TEST(BuildingDesign, PutsABlockOnTheTopHingeOfTheBase)
{
	// The first house of the start map: a wall block stands on the hinge Top10 of the base, with angle 0.
	const auto design = ParseDesign("2|MABase2x2@|Wall@|1|1.3.0.2.0|").Value();
	const std::vector<std::vector<Hinge>> hinges {BaseHinges(), WallHinges()};
	std::vector<size_t> unplaced;
	const auto placements = PlaceBlocks(design, hinges, &unplaced);
	EXPECT_TRUE(unplaced.empty());
	ExpectNear(placements[1].position, {4.0f, 0.8f, 0.0f});
	// The bottom hinge of the block is at the top hinge of the base, and looks against it.
	const auto bottomForward = placements[1].rotation * (WallHinges()[3].rotation * glm::vec3(0.0f, 0.0f, 1.0f));
	ExpectNear(bottomForward, {0.0f, -1.0f, 0.0f});
	// The block stands upright.
	ExpectNear(placements[1].rotation * glm::vec3(0.0f, 1.0f, 0.0f), {0.0f, 1.0f, 0.0f});
}

TEST(BuildingDesign, StacksBlocksAndTurnsThemByTheAngle)
{
	// A wall on Top00, a second wall on the first, turned 90 degrees.
	const auto design = ParseDesign("3|MABase2x2@|Wall@|Wall@|2|1.3.0.1.0|2.3.1.2.90|").Value();
	const std::vector<std::vector<Hinge>> hinges {BaseHinges(), WallHinges(), WallHinges()};
	const auto placements = PlaceBlocks(design, hinges);
	ExpectNear(placements[2].position, placements[1].position + glm::vec3(0.0f, 3.5f, 0.0f));
	ExpectNear(placements[2].rotation * glm::vec3(0.0f, 1.0f, 0.0f), {0.0f, 1.0f, 0.0f});
	// The angle turns the upper block about the up axis, by a quarter turn from the lower block.
	const auto lower = placements[1].rotation * glm::vec3(0.0f, 0.0f, 1.0f);
	const auto upper = placements[2].rotation * glm::vec3(0.0f, 0.0f, 1.0f);
	EXPECT_NEAR(std::abs(glm::dot(lower, upper)), 0.0f, 1e-4f);
}

TEST(BuildingDesign, ReportsBlocksThatHaveNoValidLink)
{
	const auto design = ParseDesign("3|MABase2x2@|Wall@|Wall@|1|1.9.0.1.0|").Value(); // Hinge 9 does not exist.
	const std::vector<std::vector<Hinge>> hinges {BaseHinges(), WallHinges(), WallHinges()};
	std::vector<size_t> unplaced;
	static_cast<void>(PlaceBlocks(design, hinges, &unplaced));
	EXPECT_EQ(unplaced, (std::vector<size_t> {1, 2}));
}

TEST(UnityModel, KnowsTheNamesOfLowerLevelsOfDetail)
{
	EXPECT_TRUE(IsLowerDetailName("Oak_LOD1"));
	EXPECT_TRUE(IsLowerDetailName("Foliage_ST_Oak_Medium_LOD12"));
	EXPECT_FALSE(IsLowerDetailName("Oak_LOD0"));
	EXPECT_FALSE(IsLowerDetailName("Oak_LOD"));
	EXPECT_FALSE(IsLowerDetailName("LODGroup"));
	EXPECT_FALSE(IsLowerDetailName("Oak_LOD1_Trunk"));
}
