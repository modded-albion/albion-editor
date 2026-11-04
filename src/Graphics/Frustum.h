/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <array>
#include <limits>

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

namespace moa::graphics
{

/// The six planes of a view volume. A point is inside when it is on the positive side of each plane.
class Frustum
{
public:
	/// Make the planes of a view-projection matrix. `homogeneousDepth` is true when the depth of the clip space goes
	/// from -1 to 1 (OpenGL), false when it goes from 0 to 1.
	[[nodiscard]] static Frustum FromMatrix(const glm::mat4& viewProjection, bool homogeneousDepth)
	{
		const auto row = [&viewProjection](int index) {
			return glm::vec4(viewProjection[0][index], viewProjection[1][index], viewProjection[2][index],
			                 viewProjection[3][index]);
		};
		Frustum result;
		result._planes = {
		    row(3) + row(0), row(3) - row(0), row(3) + row(1), row(3) - row(1), homogeneousDepth ? row(3) + row(2) : row(2),
		    row(3) - row(2)};
		for (auto& plane : result._planes)
		{
			plane /= glm::length(glm::vec3(plane));
		}
		return result;
	}

	/// Return false only when the box is fully outside one plane.
	[[nodiscard]] bool Intersects(glm::vec3 low, glm::vec3 high) const
	{
		for (const auto& plane : _planes)
		{
			// The corner that is farthest along the normal of the plane.
			const glm::vec3 far(plane.x >= 0.0f ? high.x : low.x, plane.y >= 0.0f ? high.y : low.y,
			                    plane.z >= 0.0f ? high.z : low.z);
			if (glm::dot(glm::vec3(plane), far) + plane.w < 0.0f)
			{
				return false;
			}
		}
		return true;
	}

private:
	std::array<glm::vec4, 6> _planes {};
};

/// Return the box in world space that holds a box after a matrix.
inline void TransformBounds(const glm::mat4& matrix, glm::vec3 low, glm::vec3 high, glm::vec3& outLow, glm::vec3& outHigh)
{
	outLow = glm::vec3(std::numeric_limits<float>::max());
	outHigh = glm::vec3(std::numeric_limits<float>::lowest());
	for (int corner = 0; corner < 8; ++corner)
	{
		const glm::vec3 point((corner & 1) != 0 ? high.x : low.x, (corner & 2) != 0 ? high.y : low.y,
		                      (corner & 4) != 0 ? high.z : low.z);
		const auto world = glm::vec3(matrix * glm::vec4(point, 1.0f));
		outLow = glm::min(outLow, world);
		outHigh = glm::max(outHigh, world);
	}
}

} // namespace moa::graphics
