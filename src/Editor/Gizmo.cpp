/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "Gizmo.h"

#include <cmath>

#include <algorithm>
#include <limits>

#include <glm/geometric.hpp>
#include <glm/trigonometric.hpp>
#include <glm/vec4.hpp>

namespace moa::editor
{

namespace
{
constexpr float k_Small = 1.0e-6f;
/// The step of the march along a ray to find the land, in metres.
constexpr float k_LandStep = 2.0f;
constexpr int k_LandRefinements = 16;
} // namespace

std::optional<glm::vec3> RayPlaneY(const Ray& ray, float height)
{
	if (std::abs(ray.direction.y) < k_Small)
	{
		return std::nullopt;
	}
	const float distance = (height - ray.origin.y) / ray.direction.y;
	if (distance < 0.0f)
	{
		return std::nullopt;
	}
	return ray.origin + ray.direction * distance;
}

std::optional<float> RayVerticalLineHeight(const Ray& ray, glm::vec3 linePoint)
{
	// The nearest points of two lines: the ray, and the vertical line. Only the ground part of the ray sets where
	// the ray passes the line.
	const glm::vec2 across(ray.direction.x, ray.direction.z);
	const float acrossLength = glm::dot(across, across);
	if (acrossLength < k_Small)
	{
		return std::nullopt;
	}
	const glm::vec2 toLine(linePoint.x - ray.origin.x, linePoint.z - ray.origin.z);
	const float distance = glm::dot(toLine, across) / acrossLength;
	return ray.origin.y + ray.direction.y * distance;
}

std::optional<glm::vec3> RayLand(const Ray& ray, const HeightAt& height, float maxDistance)
{
	const auto above = [&](float distance) -> std::optional<bool> {
		const auto point = ray.origin + ray.direction * distance;
		const auto land = height(point.x, point.z);
		if (!land)
		{
			return std::nullopt;
		}
		return point.y >= *land;
	};
	float previous = 0.0f;
	bool wasAbove = above(0.0f).value_or(true);
	for (float distance = k_LandStep; distance <= maxDistance; distance += k_LandStep)
	{
		const auto now = above(distance);
		if (!now)
		{
			previous = distance;
			wasAbove = true;
			continue;
		}
		if (wasAbove && !*now)
		{
			// The land is between the two samples: halve the interval to find it.
			float low = previous;
			float high = distance;
			for (int i = 0; i < k_LandRefinements; ++i)
			{
				const float middle = (low + high) * 0.5f;
				(above(middle).value_or(true) ? low : high) = middle;
			}
			auto point = ray.origin + ray.direction * high;
			point.y = height(point.x, point.z).value_or(point.y);
			return point;
		}
		previous = distance;
		wasAbove = *now;
	}
	return std::nullopt;
}

float Snap(float value, float step)
{
	if (step <= 0.0f)
	{
		return value;
	}
	return std::round(value / step) * step;
}

float WrapDegrees(float degrees)
{
	const float wrapped = std::fmod(degrees, 360.0f);
	return wrapped < 0.0f ? wrapped + 360.0f : wrapped;
}

float WrapSignedDegrees(float degrees)
{
	return WrapDegrees(degrees + 180.0f) - 180.0f;
}

float AngleAroundY(glm::vec3 point, glm::vec3 centre)
{
	return WrapDegrees(glm::degrees(std::atan2(point.x - centre.x, point.z - centre.z)));
}

glm::vec3 RotateAboutY(glm::vec3 point, glm::vec3 centre, float degrees)
{
	const float radians = glm::radians(degrees);
	const float c = std::cos(radians);
	const float s = std::sin(radians);
	const float x = point.x - centre.x;
	const float z = point.z - centre.z;
	return {centre.x + x * c + z * s, point.y, centre.z - x * s + z * c};
}

float DistanceToSegment(glm::vec2 point, glm::vec2 a, glm::vec2 b)
{
	const glm::vec2 along = b - a;
	const float length = glm::dot(along, along);
	const float t = length < k_Small ? 0.0f : std::clamp(glm::dot(point - a, along) / length, 0.0f, 1.0f);
	return glm::length(point - (a + along * t));
}

std::optional<glm::vec2> ProjectToView(const glm::mat4& viewProjection, glm::vec3 world, glm::vec2 size)
{
	const glm::vec4 clip = viewProjection * glm::vec4(world, 1.0f);
	if (clip.w <= k_Small)
	{
		return std::nullopt;
	}
	const glm::vec2 ndc(clip.x / clip.w, clip.y / clip.w);
	return glm::vec2((ndc.x + 1.0f) * 0.5f * size.x, (1.0f - ndc.y) * 0.5f * size.y);
}

std::optional<ScreenRect> ProjectBoxToView(const glm::mat4& viewProjection, glm::vec3 low, glm::vec3 high, glm::vec2 size)
{
	ScreenRect rect {.low = glm::vec2(std::numeric_limits<float>::max()),
	                 .high = glm::vec2(std::numeric_limits<float>::lowest())};
	for (int corner = 0; corner < 8; ++corner)
	{
		const glm::vec3 point((corner & 1) != 0 ? high.x : low.x, (corner & 2) != 0 ? high.y : low.y,
		                      (corner & 4) != 0 ? high.z : low.z);
		const auto screen = ProjectToView(viewProjection, point, size);
		if (!screen)
		{
			return std::nullopt;
		}
		rect.low = glm::min(rect.low, *screen);
		rect.high = glm::max(rect.high, *screen);
	}
	return rect;
}

} // namespace moa::editor
