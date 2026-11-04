/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <glm/vec3.hpp>

namespace moa::ecs::components
{

/// The camera of the 3D view. It turns about a focus point. The registry context keeps one camera, so that the
/// camera stays when the map loads again.
struct Camera
{
	glm::vec3 focus {0.0f, 100.0f, 0.0f};
	float yaw = 0.0f;          ///< Degrees about the up axis. 0 looks along +z.
	float pitch = 45.0f;       ///< Degrees below the horizon.
	float distance = 600.0f;   ///< Metres from the eye to the focus.
	float fieldOfView = 50.0f; ///< Degrees, from the bottom to the top of the view.
	float nearPlane = 0.5f;
	float farPlane = 6000.0f;
	bool framed = false; ///< True after the camera framed the land the first time.
};

} // namespace moa::ecs::components
