/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "ObjectModelRules.h"

#include <algorithm>
#include <limits>

#include <glm/common.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <moa/unitymesh/BuildingDesign.h>

namespace moa::ecs::systems
{

std::vector<std::string> RequiredPrefabs(const components::Appearance& appearance)
{
	if (!appearance.prefab.empty())
	{
		return {appearance.prefab};
	}
	if (appearance.design.empty())
	{
		return {};
	}
	auto design = unitymesh::ParseDesign(appearance.design);
	if (!design)
	{
		return {};
	}
	return std::move(design->blocks);
}

components::ObjectModel ComposeObjectModel(const components::Appearance& appearance, const ModelLookup& lookup)
{
	components::ObjectModel result;
	if (!appearance.prefab.empty())
	{
		if (auto model = lookup(appearance.prefab); model)
		{
			result.parts.push_back({.model = model, .local = glm::mat4(1.0f)});
		}
	}
	else if (auto design = unitymesh::ParseDesign(appearance.design); design)
	{
		std::vector<entt::resource<resources::RenderModel>> models;
		std::vector<std::vector<unitymesh::Hinge>> hinges;
		for (const auto& block : design->blocks)
		{
			auto model = lookup(block);
			hinges.push_back(model ? model->hinges : std::vector<unitymesh::Hinge> {});
			models.push_back(std::move(model));
		}
		std::vector<size_t> unplaced;
		const auto placements = unitymesh::PlaceBlocks(*design, hinges, &unplaced);
		for (size_t i = 0; i < models.size(); ++i)
		{
			if (!models[i] || std::ranges::find(unplaced, i) != unplaced.end())
			{
				continue;
			}
			const auto local = glm::translate(glm::mat4(1.0f), placements[i].position) * glm::mat4_cast(placements[i].rotation);
			result.parts.push_back({.model = models[i], .local = local});
		}
	}

	glm::vec3 low(std::numeric_limits<float>::max());
	glm::vec3 high(std::numeric_limits<float>::lowest());
	for (const auto& part : result.parts)
	{
		const auto modelLow = part.model->boundsMin;
		const auto modelHigh = part.model->boundsMax;
		for (int corner = 0; corner < 8; ++corner)
		{
			const glm::vec3 point((corner & 1) != 0 ? modelHigh.x : modelLow.x, (corner & 2) != 0 ? modelHigh.y : modelLow.y,
			                      (corner & 4) != 0 ? modelHigh.z : modelLow.z);
			const auto inObject = glm::vec3(part.local * glm::vec4(point, 1.0f));
			low = glm::min(low, inObject);
			high = glm::max(high, inObject);
		}
	}
	if (!result.parts.empty())
	{
		result.boundsMin = low;
		result.boundsMax = high;
	}
	return result;
}

glm::mat4 ObjectMatrix(glm::vec3 ground, glm::vec3 eulerDegrees, glm::vec3 scale)
{
	const auto radians = glm::radians(eulerDegrees);
	const auto rotation = glm::angleAxis(radians.y, glm::vec3(0.0f, 1.0f, 0.0f)) *
	                      glm::angleAxis(radians.x, glm::vec3(1.0f, 0.0f, 0.0f)) *
	                      glm::angleAxis(radians.z, glm::vec3(0.0f, 0.0f, 1.0f));
	return glm::translate(glm::mat4(1.0f), ground) * glm::mat4_cast(rotation) * glm::scale(glm::mat4(1.0f), scale);
}

} // namespace moa::ecs::systems
