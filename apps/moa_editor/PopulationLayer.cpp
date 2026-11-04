/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "PopulationLayer.h"

#include <algorithm>

#include "ECS/Components/Population.h"
#include "ECS/Registry.h"

namespace moa::editor
{

namespace
{
constexpr ImU32 k_TreeColour = IM_COL32(60, 130, 60, 200);
constexpr ImU32 k_RemovedColour = IM_COL32(230, 70, 60, 255);
/// Below this zoom, a tree is one pixel.
constexpr float k_SmallTreePixelsPerMetre = 0.8f;
} // namespace

void DrawPopulation(ImDrawList& drawList, const ecs::Registry& registry, const MapView& view, ImVec2 low, ImVec2 high)
{
	const auto* population = registry.Context().find<ecs::components::Population>();
	if (population == nullptr)
	{
		return;
	}
	const float half = view.pixelsPerMetre < k_SmallTreePixelsPerMetre ? 0.5f : std::min(2.0f, view.pixelsPerMetre * 0.6f);
	for (size_t i = 0; i < population->trees.size(); ++i)
	{
		const auto point = view.ToScreen(population->trees[i].x, population->trees[i].y);
		if (point.x < low.x || point.y < low.y || point.x > high.x || point.y > high.y)
		{
			continue;
		}
		if (i < population->removed.size() && population->removed[i])
		{
			constexpr float k_Cross = 4.0f;
			drawList.AddLine({point.x - k_Cross, point.y - k_Cross}, {point.x + k_Cross, point.y + k_Cross}, k_RemovedColour);
			drawList.AddLine({point.x - k_Cross, point.y + k_Cross}, {point.x + k_Cross, point.y - k_Cross}, k_RemovedColour);
			continue;
		}
		drawList.AddRectFilled({point.x - half, point.y - half}, {point.x + half, point.y + half}, k_TreeColour);
	}
}

void DrawPopulationSummary(const ecs::Registry& registry)
{
	const auto* population = registry.Context().find<ecs::components::Population>();
	if (population == nullptr)
	{
		ImGui::TextUnformatted("No population: the land did not load.");
		return;
	}
	const auto removed = std::ranges::count(population->removed, true);
	ImGui::Text("%zu trees of the land, %zu removed by the start map.", population->trees.size(), static_cast<size_t>(removed));
	if (population->unmatchedDeletes > 0)
	{
		ImGui::Text("%zu removed trees match no tree of the land.", population->unmatchedDeletes);
	}
	ImGui::Text("Roads: %zu road pieces with no data. The roads of the game are the paths.", population->roadPieces);
	ImGui::TextDisabled("The editor shows the population and the roads. It does not change them.");
}

} // namespace moa::editor
