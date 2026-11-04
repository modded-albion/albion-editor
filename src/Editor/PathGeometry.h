/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>

#include <optional>
#include <span>

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

namespace moa::editor::paths
{

/// The point of a path that is nearest to a ground position, and its distance on the ground.
struct NearestPoint
{
	size_t index = 0;
	float distance = 0.0f;
};

/// The segment of a path (from point `index` to point `index + 1`) that is nearest to a ground position.
struct NearestSegment
{
	size_t index = 0;
	float distance = 0.0f;
	float along = 0.0f;        ///< 0 at the start of the segment, 1 at the end.
	glm::vec3 position {0.0f}; ///< The point on the segment, with a height between the heights of its ends.
};

/// Return the point nearest to the ground position (x, z), or no value for a path with no points.
[[nodiscard]] std::optional<NearestPoint> FindNearestPoint(std::span<const glm::vec3> points, glm::vec2 ground);

/// Return the segment nearest to the ground position (x, z), or no value for a path with fewer than 2 points.
[[nodiscard]] std::optional<NearestSegment> FindNearestSegment(std::span<const glm::vec3> points, glm::vec2 ground);

/// The length of the straight lines through the points, in 3D. The smooth curve of the game is a little shorter.
[[nodiscard]] float PolylineLength(std::span<const glm::vec3> points);

} // namespace moa::editor::paths
