/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <glm/geometric.hpp>
#include <glm/mat4x4.hpp>
#include <gtest/gtest.h>

#include "Editor/Gizmo.h"

using namespace moa::editor;

TEST(Gizmo, ARayMeetsTheGroundPlane)
{
	const Ray down {.origin = {1.0f, 10.0f, 2.0f}, .direction = glm::normalize(glm::vec3(1.0f, -1.0f, 0.0f))};
	const auto hit = RayPlaneY(down, 4.0f);
	ASSERT_TRUE(hit);
	EXPECT_NEAR(hit->x, 7.0f, 1e-4f);
	EXPECT_NEAR(hit->y, 4.0f, 1e-4f);
	EXPECT_NEAR(hit->z, 2.0f, 1e-4f);
	// A ray that goes up does not meet a plane under it, and a flat ray meets no plane.
	EXPECT_FALSE(RayPlaneY({.origin = {0.0f, 10.0f, 0.0f}, .direction = {0.0f, 1.0f, 0.0f}}, 4.0f));
	EXPECT_FALSE(RayPlaneY({.origin = {0.0f, 10.0f, 0.0f}, .direction = {1.0f, 0.0f, 0.0f}}, 4.0f));
}

TEST(Gizmo, AVerticalLineGivesTheHeightNearestToTheRay)
{
	const Ray ray {.origin = {0.0f, 0.0f, -10.0f}, .direction = glm::normalize(glm::vec3(0.0f, 1.0f, 1.0f))};
	const auto height = RayVerticalLineHeight(ray, {0.0f, 0.0f, 0.0f});
	ASSERT_TRUE(height);
	EXPECT_NEAR(*height, 10.0f, 1e-4f);
	EXPECT_FALSE(RayVerticalLineHeight({.origin = {}, .direction = {0.0f, -1.0f, 0.0f}}, {}));
}

TEST(Gizmo, ARayFindsTheLand)
{
	// A slope: the land goes up 1 m for each metre along x.
	const HeightAt slope = [](float x, float) -> std::optional<float> { return x; };
	const Ray ray {.origin = {0.0f, 20.0f, 0.0f}, .direction = {1.0f, 0.0f, 0.0f}};
	const auto hit = RayLand(ray, slope, 100.0f);
	ASSERT_TRUE(hit);
	EXPECT_NEAR(hit->x, 20.0f, 0.01f);
	EXPECT_NEAR(hit->y, hit->x, 1e-4f);
	EXPECT_FALSE(RayLand(ray, slope, 10.0f));
}

TEST(Gizmo, SnapsToTheGridAndTheSteps)
{
	EXPECT_FLOAT_EQ(Snap(1.26f, k_SnapMetres), 1.5f);
	EXPECT_FLOAT_EQ(Snap(1.24f, k_SnapMetres), 1.0f);
	EXPECT_FLOAT_EQ(Snap(-0.8f, k_SnapMetres), -1.0f);
	EXPECT_FLOAT_EQ(Snap(52.0f, k_SnapDegrees), 45.0f);
	EXPECT_FLOAT_EQ(Snap(53.0f, k_SnapDegrees), 60.0f);
	EXPECT_FLOAT_EQ(Snap(1.234f, 0.0f), 1.234f);
}

TEST(Gizmo, WrapsAngles)
{
	EXPECT_FLOAT_EQ(WrapDegrees(370.0f), 10.0f);
	EXPECT_FLOAT_EQ(WrapDegrees(-90.0f), 270.0f);
	EXPECT_FLOAT_EQ(WrapSignedDegrees(350.0f), -10.0f);
	EXPECT_FLOAT_EQ(WrapSignedDegrees(-190.0f), 170.0f);
}

TEST(Gizmo, TurnsAsAUnityYaw)
{
	const glm::vec3 centre(1.0f, 5.0f, 1.0f);
	// A yaw of 90 degrees turns +z to +x, and +x to -z.
	const auto forward = RotateAboutY(centre + glm::vec3(0.0f, 0.0f, 1.0f), centre, 90.0f);
	EXPECT_NEAR(forward.x, 2.0f, 1e-5f);
	EXPECT_NEAR(forward.z, 1.0f, 1e-5f);
	EXPECT_FLOAT_EQ(forward.y, 5.0f);
	const auto right = RotateAboutY(centre + glm::vec3(1.0f, 0.0f, 0.0f), centre, 90.0f);
	EXPECT_NEAR(right.x, 1.0f, 1e-5f);
	EXPECT_NEAR(right.z, 0.0f, 1e-5f);
	EXPECT_NEAR(AngleAroundY(centre + glm::vec3(0.0f, 0.0f, 1.0f), centre), 0.0f, 1e-4f);
	EXPECT_NEAR(AngleAroundY(centre + glm::vec3(1.0f, 0.0f, 0.0f), centre), 90.0f, 1e-4f);
	// A turn adds its angle to the angle of the point about the centre.
	const glm::vec3 point(4.0f, 0.0f, -2.0f);
	EXPECT_NEAR(WrapSignedDegrees(AngleAroundY(RotateAboutY(point, centre, 30.0f), centre) - AngleAroundY(point, centre)),
	            30.0f, 1e-3f);
}

TEST(Gizmo, MeasuresTheDistanceToASegment)
{
	EXPECT_FLOAT_EQ(DistanceToSegment({5.0f, 3.0f}, {0.0f, 0.0f}, {10.0f, 0.0f}), 3.0f);
	EXPECT_FLOAT_EQ(DistanceToSegment({-4.0f, 3.0f}, {0.0f, 0.0f}, {10.0f, 0.0f}), 5.0f);
	EXPECT_FLOAT_EQ(DistanceToSegment({1.0f, 1.0f}, {0.0f, 0.0f}, {0.0f, 0.0f}), std::sqrt(2.0f));
}

TEST(Gizmo, ProjectsToTheView)
{
	const glm::mat4 identity(1.0f);
	const auto middle = ProjectToView(identity, {0.0f, 0.0f, 0.5f}, {200.0f, 100.0f});
	ASSERT_TRUE(middle);
	EXPECT_FLOAT_EQ(middle->x, 100.0f);
	EXPECT_FLOAT_EQ(middle->y, 50.0f);
	const auto corner = ProjectToView(identity, {-1.0f, 1.0f, 0.5f}, {200.0f, 100.0f});
	ASSERT_TRUE(corner);
	EXPECT_FLOAT_EQ(corner->x, 0.0f);
	EXPECT_FLOAT_EQ(corner->y, 0.0f);
}

TEST(Gizmo, ProjectsABoxToARectangle)
{
	const glm::mat4 identity(1.0f);
	const auto rect = moa::editor::ProjectBoxToView(identity, {-0.5f, -1.0f, 0.2f}, {0.5f, 0.0f, 0.8f}, {200.0f, 100.0f});
	ASSERT_TRUE(rect);
	EXPECT_FLOAT_EQ(rect->low.x, 50.0f);
	EXPECT_FLOAT_EQ(rect->high.x, 150.0f);
	EXPECT_FLOAT_EQ(rect->low.y, 50.0f);
	EXPECT_FLOAT_EQ(rect->high.y, 100.0f);
}

TEST(Gizmo, GivesNoRectangleForABoxBehindTheEye)
{
	// A perspective matrix puts the depth into w; a corner with w below zero is behind the eye.
	glm::mat4 perspective(1.0f);
	perspective[2][3] = 1.0f;
	perspective[3][3] = 0.0f;
	EXPECT_FALSE(moa::editor::ProjectBoxToView(perspective, {-1.0f, -1.0f, -2.0f}, {1.0f, 1.0f, 2.0f}, {200.0f, 100.0f}));
	EXPECT_TRUE(moa::editor::ProjectBoxToView(perspective, {-1.0f, -1.0f, 1.0f}, {1.0f, 1.0f, 2.0f}, {200.0f, 100.0f}));
}
