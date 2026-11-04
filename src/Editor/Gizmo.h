/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <functional>
#include <optional>

#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include "Editor/CameraControl.h"

namespace moa::editor
{

// The pure geometry of the move and turn handles of the 3D view. The world has Unity's axes (y up). An angle about
// the y axis turns +z towards +x, as the yaw of a Unity object does.

/// The steps of the snap: positions on a 0.5 m grid, turns in steps of 15 degrees.
constexpr float k_SnapMetres = 0.5f;
constexpr float k_SnapDegrees = 15.0f;

/// Return the point where a ray meets the horizontal plane at a height, or no value if the ray is parallel to the
/// plane or points away from it.
[[nodiscard]] std::optional<glm::vec3> RayPlaneY(const Ray& ray, float height);

/// Return the height of the point on a vertical line (through `linePoint`) that is nearest to a ray, or no value if
/// the ray is vertical.
[[nodiscard]] std::optional<float> RayVerticalLineHeight(const Ray& ray, glm::vec3 linePoint);

/// The height of the land at a ground position (x, z), or no value outside the land.
using HeightAt = std::function<std::optional<float>(float x, float z)>;

/// Return the first point where a ray meets the land, within a distance, or no value.
[[nodiscard]] std::optional<glm::vec3> RayLand(const Ray& ray, const HeightAt& height, float maxDistance);

/// Return the value on the nearest multiple of `step`. A step of 0 or less gives the value with no change.
[[nodiscard]] float Snap(float value, float step);

/// Return the angle in degrees in the range [0, 360).
[[nodiscard]] float WrapDegrees(float degrees);

/// Return the angle in degrees in the range [-180, 180).
[[nodiscard]] float WrapSignedDegrees(float degrees);

/// Return the angle of a point about a centre, on the ground: 0 for a point on +z of the centre, 90 for +x.
[[nodiscard]] float AngleAroundY(glm::vec3 point, glm::vec3 centre);

/// Turn a point about the vertical line through a centre. The height of the point does not change.
[[nodiscard]] glm::vec3 RotateAboutY(glm::vec3 point, glm::vec3 centre, float degrees);

/// Return the distance from a point to a line segment, in 2D.
[[nodiscard]] float DistanceToSegment(glm::vec2 point, glm::vec2 a, glm::vec2 b);

/// Return the position in pixels of a world point in a view of a size (y down from the top left), or no value if the
/// point is behind the eye.
[[nodiscard]] std::optional<glm::vec2> ProjectToView(const glm::mat4& viewProjection, glm::vec3 world, glm::vec2 size);

/// A rectangle on the screen, in pixels.
struct ScreenRect
{
	glm::vec2 low {0.0f};
	glm::vec2 high {0.0f};
};

/// Return the rectangle in pixels that holds the 8 corners of a box in the world, or no value if a corner is behind the
/// eye.
[[nodiscard]] std::optional<ScreenRect> ProjectBoxToView(const glm::mat4& viewProjection, glm::vec3 low, glm::vec3 high,
                                                         glm::vec2 size);

} // namespace moa::editor
