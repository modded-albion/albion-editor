/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "SceneryCulling.h"

#include <algorithm>

#include <glm/geometric.hpp>

#include "Frustum.h"

namespace moa::graphics
{

size_t ChooseSceneryLevel(const unitymesh::SceneLodGroup& group, glm::vec3 eye, float projectionScale, float lodBias)
{
	if (group.levelHeights.empty())
	{
		return 0;
	}
	const glm::vec3 point(group.worldReferencePoint[0], group.worldReferencePoint[1], group.worldReferencePoint[2]);
	// The relative height is size / (2 * distance * tan(fov / 2)), and projectionScale is 1 / tan(fov / 2).
	const float distance = glm::length(point - eye);
	const float relativeHeight = group.worldSize * projectionScale * lodBias / (2.0f * std::max(distance, 1e-4f));
	const auto level = unitymesh::ChooseLod(group.levelHeights, relativeHeight);
	return level.value_or(group.levelHeights.size() - 1);
}

void SceneryCuller::Collect(const resources::Scenery& scenery, const ModelLookup& models, const SceneryCamera& camera,
                            std::vector<uint32_t>& visible)
{
	visible.clear();
	_outsideView = 0;
	_otherLevel = 0;
	_tooSmall = 0;
	if (_scenery != &scenery)
	{
		_scenery = &scenery;
		_bounds.assign(scenery.instances.size(), Bounds {});
	}
	_levels.resize(scenery.lodGroups.size());
	for (size_t i = 0; i < scenery.lodGroups.size(); ++i)
	{
		_levels[i] =
		    static_cast<uint8_t>(ChooseSceneryLevel(scenery.lodGroups[i], camera.eye, camera.projectionScale, camera.lodBias));
	}

	const auto frustum = Frustum::FromMatrix(camera.viewProjection, camera.homogeneousDepth);
	for (size_t i = 0; i < scenery.instances.size(); ++i)
	{
		const auto& instance = scenery.instances[i];
		if (instance.lodGroup && *instance.lodGroup < _levels.size() && _levels[*instance.lodGroup] != instance.lodLevel)
		{
			++_otherLevel;
			continue;
		}
		auto& bounds = _bounds[i];
		if (!bounds.known)
		{
			const auto* model = models(instance.model);
			if (model == nullptr || model->parts.empty())
			{
				continue;
			}
			TransformBounds(instance.world, model->boundsMin, model->boundsMax, bounds.low, bounds.high);
			bounds.known = true;
		}
		if (!frustum.Intersects(bounds.low, bounds.high))
		{
			++_outsideView;
			continue;
		}
		if (camera.minimumScreenHeight > 0.0f)
		{
			// The size of the bounds on the screen, as the relative height of a LOD group.
			const glm::vec3 centre = (bounds.low + bounds.high) * 0.5f;
			const float size = glm::length(bounds.high - bounds.low);
			const float distance = std::max(glm::length(centre - camera.eye), 1e-4f);
			if (size * camera.projectionScale / (2.0f * distance) < camera.minimumScreenHeight)
			{
				++_tooSmall;
				continue;
			}
		}
		visible.push_back(static_cast<uint32_t>(i));
	}
}

} // namespace moa::graphics
