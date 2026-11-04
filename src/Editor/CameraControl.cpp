/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "CameraControl.h"

#include <cmath>

#include <algorithm>
#include <limits>
#include <utility>

#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/trigonometric.hpp>

namespace moa::editor
{

namespace
{
constexpr float k_MinPitch = -89.0f;
constexpr float k_MaxPitch = 89.0f;
constexpr float k_MinDistance = 2.0f;
constexpr float k_MaxDistance = 5000.0f;
constexpr float k_ZoomStep = 0.85f;
constexpr glm::vec3 k_Up {0.0f, 1.0f, 0.0f};
} // namespace

glm::vec3 ForwardDirection(const ecs::components::Camera& camera)
{
	const float yaw = glm::radians(camera.yaw);
	const float pitch = glm::radians(camera.pitch);
	// Pitch is below the horizon, so the direction goes down for a positive pitch.
	return {std::sin(yaw) * std::cos(pitch), -std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
}

glm::vec3 EyePosition(const ecs::components::Camera& camera)
{
	return camera.focus - ForwardDirection(camera) * camera.distance;
}

glm::mat4 ViewMatrix(const ecs::components::Camera& camera)
{
	return glm::lookAtLH(EyePosition(camera), camera.focus, k_Up);
}

glm::mat4 ProjectionMatrix(const ecs::components::Camera& camera, float aspect, bool homogeneousDepth)
{
	const float fieldOfView = glm::radians(camera.fieldOfView);
	return homogeneousDepth ? glm::perspectiveLH_NO(fieldOfView, aspect, camera.nearPlane, camera.farPlane)
	                        : glm::perspectiveLH_ZO(fieldOfView, aspect, camera.nearPlane, camera.farPlane);
}

void Orbit(ecs::components::Camera& camera, float yawDelta, float pitchDelta)
{
	camera.yaw = std::fmod(camera.yaw + yawDelta, 360.0f);
	camera.pitch = std::clamp(camera.pitch + pitchDelta, k_MinPitch, k_MaxPitch);
}

void Pan(ecs::components::Camera& camera, glm::vec2 viewDelta)
{
	const auto forward = ForwardDirection(camera);
	const auto right = glm::normalize(glm::cross(k_Up, forward));
	const auto up = glm::cross(forward, right);
	// The height of the view at the focus.
	const float viewHeight = 2.0f * camera.distance * std::tan(glm::radians(camera.fieldOfView) * 0.5f);
	camera.focus += (-right * viewDelta.x + up * viewDelta.y) * viewHeight;
}

void Zoom(ecs::components::Camera& camera, float steps)
{
	camera.distance = std::clamp(camera.distance * std::pow(k_ZoomStep, steps), k_MinDistance, k_MaxDistance);
}

void Fly(ecs::components::Camera& camera, glm::vec3 forwardRightUp)
{
	auto ground = ForwardDirection(camera);
	ground.y = 0.0f;
	if (glm::length(ground) < 1e-4f)
	{
		// The camera looks straight down: "forward" is the yaw direction.
		ground = {std::sin(glm::radians(camera.yaw)), 0.0f, std::cos(glm::radians(camera.yaw))};
	}
	ground = glm::normalize(ground);
	const auto right = glm::normalize(glm::cross(k_Up, ground));
	camera.focus += ground * forwardRightUp.x + right * forwardRightUp.y + k_Up * forwardRightUp.z;
}

void Frame(ecs::components::Camera& camera, glm::vec3 low, glm::vec3 high)
{
	camera.focus = (low + high) * 0.5f;
	const float radius = std::max(glm::length(high - low) * 0.5f, 1.0f);
	const float halfAngle = glm::radians(camera.fieldOfView) * 0.5f;
	camera.distance = std::clamp(radius / std::sin(halfAngle), k_MinDistance, k_MaxDistance);
	camera.farPlane = std::max(camera.farPlane, camera.distance + radius * 2.0f);
}

Ray ViewRay(const ecs::components::Camera& camera, glm::vec2 viewPoint, float aspect)
{
	const auto forward = ForwardDirection(camera);
	const auto right = glm::normalize(glm::cross(k_Up, forward));
	const auto up = glm::cross(forward, right);
	const float halfHeight = std::tan(glm::radians(camera.fieldOfView) * 0.5f);
	const auto direction = forward + right * (viewPoint.x * halfHeight * aspect) + up * (viewPoint.y * halfHeight);
	return {.origin = EyePosition(camera), .direction = glm::normalize(direction)};
}

float RayBoxDistance(const Ray& ray, glm::vec3 low, glm::vec3 high)
{
	float nearest = 0.0f;
	float farthest = std::numeric_limits<float>::max();
	for (int axis = 0; axis < 3; ++axis)
	{
		if (std::abs(ray.direction[axis]) < 1e-8f)
		{
			if (ray.origin[axis] < low[axis] || ray.origin[axis] > high[axis])
			{
				return -1.0f;
			}
			continue;
		}
		float t0 = (low[axis] - ray.origin[axis]) / ray.direction[axis];
		float t1 = (high[axis] - ray.origin[axis]) / ray.direction[axis];
		if (t0 > t1)
		{
			std::swap(t0, t1);
		}
		nearest = std::max(nearest, t0);
		farthest = std::min(farthest, t1);
		if (nearest > farthest)
		{
			return -1.0f;
		}
	}
	return nearest;
}

} // namespace moa::editor
