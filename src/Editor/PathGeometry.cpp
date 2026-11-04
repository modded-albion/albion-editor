/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "PathGeometry.h"

#include <algorithm>

#include <glm/geometric.hpp>

namespace moa::editor::paths
{

std::optional<NearestPoint> FindNearestPoint(std::span<const glm::vec3> points, glm::vec2 ground)
{
	std::optional<NearestPoint> best;
	for (size_t i = 0; i < points.size(); ++i)
	{
		const auto distance = glm::distance(glm::vec2 {points[i].x, points[i].z}, ground);
		if (!best || distance < best->distance)
		{
			best = NearestPoint {.index = i, .distance = distance};
		}
	}
	return best;
}

std::optional<NearestSegment> FindNearestSegment(std::span<const glm::vec3> points, glm::vec2 ground)
{
	std::optional<NearestSegment> best;
	for (size_t i = 0; i + 1 < points.size(); ++i)
	{
		const glm::vec2 start {points[i].x, points[i].z};
		const glm::vec2 end {points[i + 1].x, points[i + 1].z};
		const auto line = end - start;
		const auto lengthSquared = glm::dot(line, line);
		const auto along = lengthSquared > 0.0f ? std::clamp(glm::dot(ground - start, line) / lengthSquared, 0.0f, 1.0f) : 0.0f;
		const auto distance = glm::distance(start + line * along, ground);
		if (!best || distance < best->distance)
		{
			best = NearestSegment {
			    .index = i,
			    .distance = distance,
			    .along = along,
			    .position = points[i] + (points[i + 1] - points[i]) * along,
			};
		}
	}
	return best;
}

float PolylineLength(std::span<const glm::vec3> points)
{
	float length = 0.0f;
	for (size_t i = 0; i + 1 < points.size(); ++i)
	{
		length += glm::distance(points[i], points[i + 1]);
	}
	return length;
}

} // namespace moa::editor::paths
