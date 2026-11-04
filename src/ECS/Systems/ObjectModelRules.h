/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

#include "ECS/Components/ObjectModel.h"

namespace moa::ecs::systems
{

/// Return the names of the prefabs that an appearance needs: the prefab, or each block of the design. A design
/// that does not parse gives no names.
[[nodiscard]] std::vector<std::string> RequiredPrefabs(const components::Appearance& appearance);

/// Find the model of a prefab by its name. An empty handle means that the model did not load.
using ModelLookup = std::function<entt::resource<resources::RenderModel>(std::string_view name)>;

/// Make the parts of an object from the models of its prefabs. A design puts each block at its hinges; a block whose
/// model did not load, or that has no valid link, is left out.
[[nodiscard]] components::ObjectModel ComposeObjectModel(const components::Appearance& appearance, const ModelLookup& lookup);

/// Return the matrix of an object: its ground point, its rotation (Unity Euler angles in degrees, which turn about
/// z, then x, then y) and its scale.
[[nodiscard]] glm::mat4 ObjectMatrix(glm::vec3 ground, glm::vec3 eulerDegrees, glm::vec3 scale);

} // namespace moa::ecs::systems
