/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstdint>

#include <span>

#include <glm/vec2.hpp>

namespace moa::editor::geometry
{

/// Return the unit normal of the segment from `a` to `b` on one side: 1 turns the direction a quarter turn to the left,
/// -1 to the right. A segment with no length gives (0, 0).
[[nodiscard]] glm::vec2 EdgeNormal(glm::vec2 a, glm::vec2 b, int8_t side);

/// Return 1 if the normal is on the left of the direction from `a` to `b`, else -1.
[[nodiscard]] int8_t NormalSide(glm::vec2 a, glm::vec2 b, glm::vec2 normal);

/// Return true if the two segments cross or touch at a point that is not an end that they share. Segments that share
/// an end touch only at that end, so they do not cross.
[[nodiscard]] bool SegmentsCross(glm::vec2 a1, glm::vec2 a2, glm::vec2 b1, glm::vec2 b2);

/// Return the point on the segment that is nearest to `point`, and the distance to it in `distance`.
[[nodiscard]] glm::vec2 NearestPointOnSegment(glm::vec2 a, glm::vec2 b, glm::vec2 point, float& distance);

/// One border segment of a district.
struct Segment
{
	glm::vec2 a;
	glm::vec2 b;
};

/// Return true if the point is inside the area that the segments make. The segments can be in any order: the test
/// counts the segments that a ray from the point crosses (the even-odd rule).
[[nodiscard]] bool PointInside(std::span<const Segment> border, glm::vec2 point);

} // namespace moa::editor::geometry
