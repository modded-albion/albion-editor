/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <imgui.h>

#include "PathLayer.h"

namespace moa::ecs
{
class Registry;
} // namespace moa::ecs

namespace moa::editor
{

/// Draw the trees of the land on the Map panel: a dark green point for each tree, and a red cross for each tree that
/// the start map removed. Points outside the canvas are not drawn. The layer only shows the population.
void DrawPopulation(ImDrawList& drawList, const ecs::Registry& registry, const MapView& view, ImVec2 low, ImVec2 high);

/// Write a line about the population and the roads of the start map, for a tooltip.
void DrawPopulationSummary(const ecs::Registry& registry);

} // namespace moa::editor
