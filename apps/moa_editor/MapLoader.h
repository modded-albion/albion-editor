/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>

#include <filesystem>
#include <memory>
#include <string>

#include <moa/common/Result.h>
#include <moa/unityfs/ByteSource.h>

namespace moa::resources
{
class ResourcesInterface;
} // namespace moa::resources

namespace moa::ecs
{
class Registry;
} // namespace moa::ecs

namespace moa::editor
{

struct LoadedMap
{
	size_t objects = 0;
	size_t districts = 0;
	size_t paths = 0;
	size_t quests = 0;
	size_t handPowers = 0;
	size_t regions = 0;         ///< The rows of the region table.
	size_t scripts = 0;         ///< The flow scripts of the game.
	size_t tableStatements = 0; ///< The fields of the game tables that hold statements.
	bool land = false;          ///< The land loaded. The map can load without it.
};

/// Load the start map of a new game through the resource caches: the game data, the `seedmoa` GameState, the
/// `MOADistricts` districts, the saved quests, the hand powers, the flow scripts, the road sets and the land (the
/// Terrain `MoATerrain` of the scene). Put one entity for each map object, path, quest, hand power and flow script in
/// the registry. Put handles to the districts and the saved quests, the mana of the hand, the table of the script
/// functions and the names of the road sets in its context.
[[nodiscard]] Result<LoadedMap> LoadStartMap(resources::ResourcesInterface& resources, const std::filesystem::path& dataFile,
                                             ecs::Registry& registry);

#if defined(__EMSCRIPTEN__)
/// Load the start map from the file that the user picked in the browser. Forget the game data and the start map that
/// the caches hold, so that the new data replaces them.
[[nodiscard]] Result<LoadedMap> LoadPickedStartMap(resources::ResourcesInterface& resources, ecs::Registry& registry);
#endif

} // namespace moa::editor
