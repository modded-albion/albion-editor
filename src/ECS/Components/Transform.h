/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <glm/vec3.hpp>

namespace moa::ecs::components
{

/// The place of a map object in the world. The y axis points up.
struct Transform
{
	glm::vec3 position {0.0f};
	glm::vec3 rotation {0.0f}; ///< Euler angles in degrees.
	glm::vec3 scale {1.0f};
};

} // namespace moa::ecs::components
