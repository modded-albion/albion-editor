/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <string>
#include <vector>

#include <entt/resource/resource.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

#include "Resources/ResourceTypes.h"

namespace moa::ecs::components
{

/// What a map object looks like in the game: a prefab name, or the design text of a building or a wild block. An
/// object with neither shows as a box.
struct Appearance
{
	std::string prefab;
	std::string design;
	/// Show the plants that grow over the model (ivy). The game grows them by the plant level of a building.
	bool showPlants = true;
};

/// One prefab model of an object, with its place in the space of the object.
struct ModelPart
{
	entt::resource<resources::RenderModel> model;
	glm::mat4 local {1.0f};
};

/// The models that draw an object, and their bounds in the space of the object. The object model system adds this
/// component when the models are ready. An object with no parts shows as a box.
struct ObjectModel
{
	std::vector<ModelPart> parts;
	glm::vec3 boundsMin {0.0f};
	glm::vec3 boundsMax {0.0f};
};

} // namespace moa::ecs::components
