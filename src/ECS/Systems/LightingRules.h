/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include "ECS/Components/Lighting.h"

namespace moa::resources
{
struct GameLighting;
} // namespace moa::resources

namespace moa::ecs::systems
{

/// Calculate the light of a frame from the light data of the game, the settings of the editor and the height of the
/// camera (the fog of the game gets thinner with the height). Without game data (`game` is null), or for a part
/// that did not read, use the values that the editor had before it read the light of the game.
[[nodiscard]] components::SceneLighting EvaluateSceneLighting(const resources::GameLighting* game,
                                                              const components::LightingSettings& settings, float cameraHeight);

} // namespace moa::ecs::systems
