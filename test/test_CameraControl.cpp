/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <cmath>

#include <glm/geometric.hpp>
#include <glm/trigonometric.hpp>
#include <glm/vec4.hpp>
#include <gtest/gtest.h>

#include "ECS/Components/Camera.h"
#include "Editor/CameraControl.h"

using moa::ecs::components::Camera;
using namespace moa::editor;

TEST(CameraControl, PutsTheEyeBehindAndAboveTheFocus)
{
	Camera camera {.focus = {10.0f, 0.0f, 20.0f}, .yaw = 0.0f, .pitch = 90.0f - 1e-3f, .distance = 100.0f};
	const auto eye = EyePosition(camera);
	EXPECT_NEAR(glm::length(eye - camera.focus), 100.0f, 1e-3f);
	EXPECT_NEAR(eye.y, 100.0f, 1e-2f); // Nearly straight down
	camera.pitch = 0.0f;
	const auto level = EyePosition(camera);
	EXPECT_NEAR(level.y, 0.0f, 1e-4f);
	EXPECT_NEAR(level.z, -80.0f, 1e-3f); // Yaw 0 looks along +z, so the eye is at -z of the focus
}

TEST(CameraControl, LimitsThePitchAndTheDistance)
{
	Camera camera;
	Orbit(camera, 30.0f, 500.0f);
	EXPECT_FLOAT_EQ(camera.pitch, 89.0f);
	EXPECT_FLOAT_EQ(camera.yaw, 30.0f);
	Zoom(camera, 1000.0f);
	EXPECT_FLOAT_EQ(camera.distance, 2.0f);
	Zoom(camera, -1000.0f);
	EXPECT_FLOAT_EQ(camera.distance, 5000.0f);
}

TEST(CameraControl, FliesAlongTheGround)
{
	Camera camera {.focus = {0.0f, 50.0f, 0.0f}, .yaw = 90.0f, .pitch = 60.0f};
	Fly(camera, {10.0f, 0.0f, 0.0f});
	// Yaw 90 looks along +x; forward stays on the ground.
	EXPECT_NEAR(camera.focus.x, 10.0f, 1e-4f);
	EXPECT_NEAR(camera.focus.y, 50.0f, 1e-4f);
	Fly(camera, {0.0f, 0.0f, 5.0f});
	EXPECT_NEAR(camera.focus.y, 55.0f, 1e-4f);
}

TEST(CameraControl, FramesABox)
{
	Camera camera;
	Frame(camera, {-695.0f, 50.0f, -285.0f}, {329.0f, 180.0f, 739.0f});
	EXPECT_NEAR(camera.focus.x, -183.0f, 1e-3f);
	EXPECT_NEAR(camera.focus.z, 227.0f, 1e-3f);
	// The box fits in the view: its radius over the distance is the sine of half the field of view.
	const float radius = glm::length(glm::vec3(1024.0f, 130.0f, 1024.0f)) * 0.5f;
	EXPECT_NEAR(radius / camera.distance, std::sin(glm::radians(camera.fieldOfView * 0.5f)), 1e-4f);
	EXPECT_GT(camera.farPlane, camera.distance + radius);
}

TEST(CameraControl, MakesARayThroughTheMiddleOfTheView)
{
	Camera camera {.focus = {5.0f, 0.0f, 5.0f}, .yaw = 45.0f, .pitch = 30.0f, .distance = 50.0f};
	const auto ray = ViewRay(camera, {0.0f, 0.0f}, 1.5f);
	const auto toFocus = glm::normalize(camera.focus - ray.origin);
	EXPECT_NEAR(glm::dot(ray.direction, toFocus), 1.0f, 1e-5f);
	// A point to the right of the middle gives a ray to the right of the focus, and the projection agrees.
	const auto right = ViewRay(camera, {0.5f, 0.0f}, 1.5f);
	const auto projection = ProjectionMatrix(camera, 1.5f, false) * ViewMatrix(camera);
	const auto clip = projection * glm::vec4(right.origin + right.direction * 40.0f, 1.0f);
	EXPECT_NEAR(clip.x / clip.w, 0.5f, 1e-4f);
	EXPECT_NEAR(clip.y / clip.w, 0.0f, 1e-4f);
}

TEST(CameraControl, FindsTheDistanceToABox)
{
	const Ray ray {.origin = {0.0f, 0.0f, -10.0f}, .direction = {0.0f, 0.0f, 1.0f}};
	EXPECT_NEAR(RayBoxDistance(ray, {-1.0f, -1.0f, -1.0f}, {1.0f, 1.0f, 1.0f}), 9.0f, 1e-5f);
	EXPECT_LT(RayBoxDistance(ray, {2.0f, -1.0f, -1.0f}, {3.0f, 1.0f, 1.0f}), 0.0f);
	EXPECT_LT(RayBoxDistance(ray, {-1.0f, -1.0f, -20.0f}, {1.0f, 1.0f, -15.0f}), 0.0f);        // Behind the origin
	EXPECT_NEAR(RayBoxDistance(ray, {-1.0f, -1.0f, -11.0f}, {1.0f, 1.0f, 1.0f}), 0.0f, 1e-5f); // From inside
}
