/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "PopulationArchetypes.h"

#include <unordered_map>
#include <utility>

#include "ECS/Registry.h"

namespace moa::ecs::archetypes
{

components::Population MakePopulation(std::span<const terrain::TreeInstance> trees, std::array<float, 2> origin,
                                      std::array<float, 2> size, const gamestate::GameState& state)
{
	components::Population population;
	population.roadPieces = state.roadPieces;
	population.trees.reserve(trees.size());
	population.removed.assign(trees.size(), false);
	std::unordered_map<int32_t, size_t> treeOfKey;
	for (size_t i = 0; i < trees.size(); ++i)
	{
		const glm::vec2 place(origin[0] + trees[i].position[0] * size[0], origin[1] + trees[i].position[2] * size[1]);
		population.trees.push_back(place);
		treeOfKey.emplace(gamestate::PopulationKey(place.x, place.y), i);
	}
	for (const auto key : state.populationDeletes)
	{
		if (const auto it = treeOfKey.find(key); it != treeOfKey.end())
		{
			population.removed[it->second] = true;
		}
		else
		{
			++population.unmatchedDeletes;
		}
	}
	return population;
}

void CreatePopulation(Registry& registry, components::Population population)
{
	registry.Context().insert_or_assign(std::move(population));
}

} // namespace moa::ecs::archetypes
