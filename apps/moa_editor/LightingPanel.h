/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

namespace moa::ecs
{
class Registry;
} // namespace moa::ecs

namespace moa::editor
{

/// The Lighting panel: the light of the game that the 3D view uses (read only), and the settings of the editor for it.
/// The settings are the time of day, an override of the sun direction, and switches for the sky, the fog and the
/// post-processing. The editor does not write these settings to the game.
void DrawLightingPanel(ecs::Registry& registry, bool& open);

} // namespace moa::editor
