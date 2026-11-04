/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include "ECS/Components/Camera.h"

namespace moa::editor
{

/// A line from the eye into the world.
struct Ray
{
	glm::vec3 origin {0.0f};
	glm::vec3 direction {0.0f, 0.0f, 1.0f};
};

// The world has Unity's axes: x to the right, y up, z forward (a left-handed space). The view and projection
// matrices are left-handed too, so that the 3D view shows the world as the game does.

/// Return the position of the eye.
[[nodiscard]] glm::vec3 EyePosition(const ecs::components::Camera& camera);

/// Return the direction from the eye to the focus.
[[nodiscard]] glm::vec3 ForwardDirection(const ecs::components::Camera& camera);

[[nodiscard]] glm::mat4 ViewMatrix(const ecs::components::Camera& camera);

/// Return the projection. `homogeneousDepth` is true when the depth of the GPU goes from -1 to 1 (OpenGL), and false
/// when it goes from 0 to 1.
[[nodiscard]] glm::mat4 ProjectionMatrix(const ecs::components::Camera& camera, float aspect, bool homogeneousDepth);

/// Turn the camera about the focus. The deltas are in degrees.
void Orbit(ecs::components::Camera& camera, float yawDelta, float pitchDelta);

/// Move the focus across the view. The deltas are parts of the view height (a drag across the full view height moves
/// the focus by the height of the view at the focus).
void Pan(ecs::components::Camera& camera, glm::vec2 viewDelta);

/// Move the eye nearer to the focus (steps above 0) or farther from it (steps below 0).
void Zoom(ecs::components::Camera& camera, float steps);

/// Move the focus and the eye together. The motion is along the view direction on the ground, to the right, and up,
/// in metres.
void Fly(ecs::components::Camera& camera, glm::vec3 forwardRightUp);

/// Put a box (the lowest and highest world corners) in the view, from the current direction.
void Frame(ecs::components::Camera& camera, glm::vec3 low, glm::vec3 high);

/// Return the line from the eye through a point of the view. The point is in normalised view coordinates: -1 to 1 from
/// left to right and from bottom to top.
[[nodiscard]] Ray ViewRay(const ecs::components::Camera& camera, glm::vec2 viewPoint, float aspect);

/// Return the distance along a ray to an axis-aligned box, or a negative value if the ray does not touch it.
[[nodiscard]] float RayBoxDistance(const Ray& ray, glm::vec3 low, glm::vec3 high);

} // namespace moa::editor
