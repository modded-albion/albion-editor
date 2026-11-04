/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "ExportCheck.h"

#include <set>
#include <string_view>
#include <tuple>

#include "MapSaver.h"
#include "Resources/ResourcesInterface.h"

namespace moa::editor
{

size_t RemoveOriginalIssues(std::vector<gamestate::CheckIssue>& issues, const std::vector<gamestate::CheckIssue>& original)
{
	using Key = std::tuple<gamestate::ObjectKind, std::string_view, std::string_view>;
	std::multiset<Key> known;
	for (const auto& issue : original)
	{
		known.insert({issue.kind, issue.name, issue.message});
	}
	const auto before = issues.size();
	std::erase_if(issues, [&known](const gamestate::CheckIssue& issue) {
		const auto it = known.find(Key {issue.kind, issue.name, issue.message});
		if (it == known.end())
		{
			return false;
		}
		known.erase(it);
		return true;
	});
	return before - issues.size();
}

Result<StartMapCheck> CheckStartMap(resources::ResourcesInterface& resources, const ecs::Registry& registry)
{
	namespace ids = resources::ids;
	auto& states = resources.GetGameStates();
	if (!states.contains(ids::k_StartMap.value()) || !states[ids::k_StartMap.value()])
	{
		return MakeError("no start map is loaded");
	}
	const auto& original = *states[ids::k_StartMap.value()];
	const auto edits = CollectEdits(registry, original);

	// With no tables, the check finds only the problems that need no table.
	gamestate::ObjectCatalogue empty;
	auto& catalogues = resources.GetObjectCatalogues();
	const auto* catalogue = catalogues.contains(ids::k_ObjectCatalogue.value()) && catalogues[ids::k_ObjectCatalogue.value()]
	                            ? catalogues[ids::k_ObjectCatalogue.value()].handle().get()
	                            : &empty;

	std::optional<gamestate::MapArea> area;
	auto& terrains = resources.GetTerrains();
	if (terrains.contains(ids::k_Terrain.value()) && terrains[ids::k_Terrain.value()])
	{
		const auto& heights = terrains[ids::k_Terrain.value()]->heights;
		const auto origin = heights.Origin();
		const auto size = heights.Size();
		area =
		    gamestate::MapArea {.minX = origin[0], .minZ = origin[1], .maxX = origin[0] + size[0], .maxZ = origin[1] + size[1]};
	}
	StartMapCheck check {.issues = gamestate::CheckMap(edits, *catalogue, area), .inOriginal = 0};
	const auto originalIssues = gamestate::CheckMap(gamestate::Unchanged(original), *catalogue, area);
	check.inOriginal = RemoveOriginalIssues(check.issues, originalIssues);
	return check;
}

} // namespace moa::editor
