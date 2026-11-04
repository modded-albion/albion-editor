/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <map>
#include <string>

#include <glm/vec2.hpp>

namespace moa::ecs::components
{

/// The window positions (in pixels) of the parts of the panels that an input script can point at by name, for
/// example the handles of the move tool. The panels write them each frame; the registry context keeps one.
struct ScriptTargets
{
	std::map<std::string, glm::vec2, std::less<>> points;
};

} // namespace moa::ecs::components
