/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <optional>

#include <glm/vec3.hpp>
#include <moa/gamestate/ObjectCatalogue.h>

#include "ECS/Commands/Commands.h"
#include "ECS/Components/MapObject.h"
#include "ECS/Components/Placement.h"

namespace moa::ecs
{
class Registry;
} // namespace moa::ecs

namespace moa::editor
{

/// Return the kind of map object of a kind of the catalogue.
[[nodiscard]] ecs::components::MapObjectKind ToMapObjectKind(gamestate::ObjectKind kind);

/// Return the key of an item of the catalogue in the list: its kind and its name, design or template.
[[nodiscard]] std::string PlacementKey(const gamestate::CatalogueEntry& entry);

/// Pick an item of the catalogue for the next placements. The turn stays as it was.
void Pick(ecs::components::Placement& placement, const gamestate::CatalogueEntry& entry);

/// Make the new object that a click places at a position on the land.
[[nodiscard]] ecs::commands::NewObject MakeNewObject(const ecs::components::Placement& placement, glm::vec3 position);

/// Show the picked object at a position under the pointer, or hide it when the placement is empty or there is no
/// position. The ghost entity keeps its model while the picked object does not change.
void UpdatePlacementGhost(ecs::Registry& registry, const ecs::components::Placement* placement,
                          std::optional<glm::vec3> position);

} // namespace moa::editor
