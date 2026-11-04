/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "DistrictGeometry.h"

#include <cmath>

#include <algorithm>

#include <glm/geometric.hpp>

namespace moa::editor::geometry
{

namespace
{
[[nodiscard]] float Cross(glm::vec2 a, glm::vec2 b)
{
	return a.x * b.y - a.y * b.x;
}

[[nodiscard]] bool Same(glm::vec2 a, glm::vec2 b)
{
	return a.x == b.x && a.y == b.y;
}

/// Return true if `point` is on the segment from `a` to `b`, when the three points are on one line.
[[nodiscard]] bool OnSegment(glm::vec2 a, glm::vec2 b, glm::vec2 point)
{
	return std::min(a.x, b.x) <= point.x && point.x <= std::max(a.x, b.x) && std::min(a.y, b.y) <= point.y &&
	       point.y <= std::max(a.y, b.y);
}
} // namespace

glm::vec2 EdgeNormal(glm::vec2 a, glm::vec2 b, int8_t side)
{
	const auto direction = b - a;
	const auto length = glm::length(direction);
	if (length == 0.0f)
	{
		return {0.0f, 0.0f};
	}
	const glm::vec2 left {-direction.y / length, direction.x / length};
	return side >= 0 ? left : -left;
}

int8_t NormalSide(glm::vec2 a, glm::vec2 b, glm::vec2 normal)
{
	const auto direction = b - a;
	const glm::vec2 left {-direction.y, direction.x};
	return glm::dot(left, normal) >= 0.0f ? 1 : -1;
}

bool SegmentsCross(glm::vec2 a1, glm::vec2 a2, glm::vec2 b1, glm::vec2 b2)
{
	// Segments that share an end meet there by design.
	const bool shared = Same(a1, b1) || Same(a1, b2) || Same(a2, b1) || Same(a2, b2);
	const auto d1 = Cross(a2 - a1, b1 - a1);
	const auto d2 = Cross(a2 - a1, b2 - a1);
	const auto d3 = Cross(b2 - b1, a1 - b1);
	const auto d4 = Cross(b2 - b1, a2 - b1);
	if (((d1 > 0.0f && d2 < 0.0f) || (d1 < 0.0f && d2 > 0.0f)) && ((d3 > 0.0f && d4 < 0.0f) || (d3 < 0.0f && d4 > 0.0f)))
	{
		return true;
	}
	if (shared)
	{
		// Two segments on one line from a shared end can lie on top of each other.
		if (d1 == 0.0f && d2 == 0.0f)
		{
			const auto other = Same(a1, b1) || Same(a2, b1) ? b2 : b1;
			const auto end = Same(a1, b1) || Same(a1, b2) ? a1 : a2;
			const auto far = Same(end, a1) ? a2 : a1;
			return glm::dot(far - end, other - end) > 0.0f;
		}
		return false;
	}
	return (d1 == 0.0f && OnSegment(a1, a2, b1)) || (d2 == 0.0f && OnSegment(a1, a2, b2)) ||
	       (d3 == 0.0f && OnSegment(b1, b2, a1)) || (d4 == 0.0f && OnSegment(b1, b2, a2));
}

glm::vec2 NearestPointOnSegment(glm::vec2 a, glm::vec2 b, glm::vec2 point, float& distance)
{
	const auto direction = b - a;
	const auto lengthSquared = glm::dot(direction, direction);
	const auto t = lengthSquared > 0.0f ? std::clamp(glm::dot(point - a, direction) / lengthSquared, 0.0f, 1.0f) : 0.0f;
	const auto nearest = a + direction * t;
	distance = glm::length(point - nearest);
	return nearest;
}

bool PointInside(std::span<const Segment> border, glm::vec2 point)
{
	bool inside = false;
	for (const auto& segment : border)
	{
		const auto& a = segment.a;
		const auto& b = segment.b;
		if ((a.y > point.y) != (b.y > point.y))
		{
			const auto x = a.x + (point.y - a.y) * (b.x - a.x) / (b.y - a.y);
			if (point.x < x)
			{
				inside = !inside;
			}
		}
	}
	return inside;
}

} // namespace moa::editor::geometry
