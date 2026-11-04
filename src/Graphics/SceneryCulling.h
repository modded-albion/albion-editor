/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <functional>
#include <vector>

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>
#include <moa/unitymesh/SceneScan.h>

#include "Resources/ResourceTypes.h"

namespace moa::graphics
{

/// The camera values that the culling of the scenery needs.
struct SceneryCamera
{
	glm::mat4 viewProjection {1.0f};
	glm::vec3 eye {0.0f};
	/// The value [1][1] of the projection matrix: 1 / tan(vertical field of view / 2).
	float projectionScale = 1.0f;
	bool homogeneousDepth = false;
	/// Multiplies the screen height of each object before the choice of its level of detail, as the LOD bias of Unity.
	float lodBias = 1.0f;
	/// An instance whose bounds fill less than this part of the screen height is not drawn.
	float minimumScreenHeight = 0.0f;
};

/// Return the level of detail of a LOD group for a camera. Unlike the game, a group that is too small for its last
/// level keeps the last level, so that the map does not become empty when the camera is high.
[[nodiscard]] size_t ChooseSceneryLevel(const unitymesh::SceneLodGroup& group, glm::vec3 eye, float projectionScale,
                                        float lodBias);

/// Find the instances of the scenery that a camera sees: in the view volume, and at the level of detail that their
/// LOD group shows. It keeps the world bounds of each instance after its model is ready, because the scenery does not
/// move.
class SceneryCuller
{
public:
	using ModelLookup = std::function<const resources::RenderModel*(uint32_t model)>;

	/// Put the indices of the instances to draw in `visible`. Instances whose model is not ready are left out.
	void Collect(const resources::Scenery& scenery, const ModelLookup& models, const SceneryCamera& camera,
	             std::vector<uint32_t>& visible);

	/// The instances of the last `Collect` that were outside the view, that their LOD group did not show, and that
	/// were too small on the screen.
	[[nodiscard]] size_t OutsideView() const { return _outsideView; }
	[[nodiscard]] size_t OtherLevel() const { return _otherLevel; }
	[[nodiscard]] size_t TooSmall() const { return _tooSmall; }

private:
	struct Bounds
	{
		glm::vec3 low {0.0f};
		glm::vec3 high {0.0f};
		bool known = false;
	};

	const resources::Scenery* _scenery = nullptr;
	std::vector<Bounds> _bounds;
	std::vector<uint8_t> _levels; ///< The chosen level of each LOD group in this frame.
	size_t _outsideView = 0;
	size_t _otherLevel = 0;
	size_t _tooSmall = 0;
};

} // namespace moa::graphics
