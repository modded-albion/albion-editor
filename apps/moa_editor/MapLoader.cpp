/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "MapLoader.h"

#include <utility>

#include "ECS/Archetypes/DistrictArchetypes.h"
#include "ECS/Archetypes/HandPowerArchetypes.h"
#include "ECS/Archetypes/MapObjectArchetypes.h"
#include "ECS/Archetypes/PathArchetypes.h"
#include "ECS/Archetypes/PopulationArchetypes.h"
#include "ECS/Archetypes/QuestArchetypes.h"
#include "ECS/Archetypes/RegionArchetypes.h"
#include "ECS/Archetypes/ScriptArchetypes.h"
#include "ECS/Components/Districts.h"
#include "ECS/Components/HandPowers.h"
#include "ECS/Components/Land.h"
#include "ECS/Components/MapPaths.h"
#include "ECS/Components/Quests.h"
#include "ECS/Components/Scripts.h"
#include "ECS/Registry.h"
#include "Editor/TableStatements.h"
#include "Resources/Loaders.h"
#include "Resources/ResourcesInterface.h"

namespace moa::editor
{

namespace
{
/// Load the decoration table and the block table of the game, and make the catalogue of the objects that the editor
/// can place. The map is useful without them.
void LoadObjectCatalogue(resources::ResourcesInterface& resources, resources::GameData& gameData,
                         const gamestate::GameState& state)
{
	namespace ids = resources::ids;
	entt::resource<std::vector<gamestate::DecorationInfo>> decorations;
	if (auto text = resources::LoadResource(resources.GetTextAssets(), ids::k_DecorationTable, gameData,
	                                        resources::k_ResourcesFile, ids::k_DecorationTable.data());
	    text)
	{
		decorations = resources::LoadResource(resources.GetDecorationInfo(), ids::k_DecorationTable, *text);
	}
	entt::resource<std::vector<gamestate::BlockInfo>> blocks;
	if (auto text = resources::LoadResource(resources.GetTextAssets(), ids::k_BlockTable, gameData, resources::k_ResourcesFile,
	                                        ids::k_BlockTable.data());
	    text)
	{
		blocks = resources::LoadResource(resources.GetBlockInfo(), ids::k_BlockTable, *text);
	}
	resources.GetObjectCatalogues().erase(ids::k_ObjectCatalogue.value());
	static_cast<void>(resources::LoadResource(resources.GetObjectCatalogues(), ids::k_ObjectCatalogue, state,
	                                          decorations ? decorations.handle().get() : nullptr,
	                                          blocks ? blocks.handle().get() : nullptr));
}

/// Read the start map from the game data in the cache, and put its objects in the registry.
Result<LoadedMap> LoadFromGameData(resources::ResourcesInterface& resources, resources::GameData& gameData,
                                   ecs::Registry& registry)
{
	namespace ids = resources::ids;

	auto stateText = resources::LoadResource(resources.GetTextAssets(), ids::k_StartMap, gameData, resources::k_ResourcesFile,
	                                         ids::k_StartMap.data());
	auto districtText = resources::LoadResource(resources.GetTextAssets(), ids::k_Districts, gameData,
	                                            resources::k_ResourcesFile, ids::k_Districts.data());
	if (!stateText || !districtText)
	{
		return MakeError("the start map TextAssets are not in the game data (see the log)");
	}
	auto state = resources::LoadResource(resources.GetGameStates(), ids::k_StartMap, *stateText);
	auto districts = resources::LoadResource(resources.GetDistricts(), ids::k_Districts, *districtText);
	if (!state || !districts)
	{
		return MakeError("the start map does not parse (see the log)");
	}

	registry.Clear();
	LoadedMap loaded {.objects = ecs::archetypes::CreateMapObjects(registry, *state), .districts = districts->districts.size()};
	registry.Context().insert_or_assign(ecs::components::Districts {.map = districts});
	ecs::archetypes::CreateDistricts(registry, *districts);
	loaded.paths = ecs::archetypes::CreatePaths(registry, *state);

	// The map is useful without the quests. With no quest entities, a save keeps the original quest text.
	if (auto quests = resources::LoadResource(resources.GetQuestSaves(), ids::k_StartMapQuests, *state); quests)
	{
		registry.Context().insert_or_assign(ecs::components::QuestSaveData {.save = quests});
		loaded.quests = ecs::archetypes::CreateQuests(registry, *quests);
	}
	else
	{
		registry.Context().erase<ecs::components::QuestSaveData>();
	}

	// Without the road sets of the scene, the paths show the numbers of their road types.
	ecs::components::RoadTypes roadTypes;
	if (auto roadSets = resources::LoadResource(resources.GetRoadSets(), ids::k_RoadSets, gameData, resources::k_SceneFile,
	                                            ids::k_RoadSets.data());
	    roadSets)
	{
		roadTypes.names = roadSets->names;
		for (const auto& set : roadSets->sets)
		{
			ecs::components::RoadTypeShape shape;
			if (set.data)
			{
				shape = {.width = set.data->pathWidth,
				         .heightAdjust = set.data->heightAdjust,
				         .water = set.data->IsWater(),
				         .blocksNavigation = set.data->blocksNavigation,
				         .onlyWholeSections = set.data->onlyWholeSections,
				         .splatOnly = set.data->splatOnly,
				         .stepSize = set.data->stepSize,
				         .extrudeInset = set.data->extrudeInset};
			}
			roadTypes.shapes.push_back(shape);
		}
	}
	registry.Context().insert_or_assign(std::move(roadTypes));

	// The hand powers are data of the game for all maps. The mana of the hand is data of the start map.
	registry.Context().insert_or_assign(ecs::components::HandMana {.mana = state->powerMana});
	if (auto powerText = resources::LoadResource(resources.GetTextAssets(), ids::k_HandPowers, gameData,
	                                             resources::k_ResourcesFile, ids::k_HandPowers.data());
	    powerText)
	{
		if (auto powers = resources::LoadResource(resources.GetHandPowers(), ids::k_HandPowers, *powerText); powers)
		{
			loaded.handPowers = ecs::archetypes::CreateHandPowers(registry, *powers);
		}
	}

	// The region table is data of the game for all maps. The districts are useful without it.
	if (auto regionText = resources::LoadResource(resources.GetTextAssets(), ids::k_RegionTable, gameData,
	                                              resources::k_ResourcesFile, ids::k_RegionTable.data());
	    regionText)
	{
		if (auto regions = resources::LoadResource(resources.GetRegionTable(), ids::k_RegionTable, *regionText); regions)
		{
			loaded.regions = ecs::archetypes::CreateRegions(registry, *regions);
		}
	}

	// The flow scripts are data of the game for all maps. The map is useful without them.
	if (auto functions =
	        resources::LoadResource(resources.GetScriptFunctions(), ids::k_ScriptFunctions, maparser::BuiltInFunctionTable());
	    functions)
	{
		registry.Context().insert_or_assign(ecs::components::ScriptFunctions {.table = functions.handle()});
	}
	if (auto scripts = resources::LoadResource(resources.GetFlowScriptIndex(), ids::k_FlowScripts, gameData); scripts)
	{
		loaded.scripts = ecs::archetypes::CreateFlowScripts(registry, *scripts);
	}
	// The statements in the game tables (gifts, decisions, night cards, waves) use the function table and the regions.
	loaded.tableStatements = LoadTableStatements(resources, gameData, registry);

	// The place panel lists these decorations. The map is useful without them.
	if (auto decorationText = resources::LoadResource(resources.GetTextAssets(), ids::k_DecorationInfo, gameData,
	                                                  resources::k_ResourcesFile, ids::k_DecorationInfo.data());
	    decorationText)
	{
		static_cast<void>(resources::LoadResource(resources.GetDecorationInfo(), ids::k_DecorationInfo, *decorationText));
	}
	LoadObjectCatalogue(resources, gameData, *state);

	// The map is useful without the land, so a land that does not load is not an error of the map.
	auto land = resources::LoadResource(resources.GetTerrains(), ids::k_Terrain, gameData, resources::k_SceneFile,
	                                    ids::k_Terrain.data());
	loaded.land = static_cast<bool>(land);
	// The editor changes a copy of the heights in the registry context; the resource keeps the heights of the game data.
	if (land)
	{
		registry.Context().insert_or_assign(ecs::components::LandHeights {.heights = land->heights,
		                                                                  .heightScale = land->heightScale,
		                                                                  .baseHeight = land->baseHeight,
		                                                                  .dirty = {},
		                                                                  .revision = 0});
	}
	else
	{
		registry.Context().erase<ecs::components::LandHeights>();
	}
	// The trees of the land and the trees that the start map removed.
	ecs::archetypes::CreatePopulation(
	    registry, land ? ecs::archetypes::MakePopulation(land->trees, land->heights.Origin(), land->heights.Size(), *state)
	                   : ecs::archetypes::MakePopulation({}, {}, {}, *state));

	// The scenery: the meshes that the scene puts in its world, outside the map objects.
	static_cast<void>(resources::LoadResource(resources.GetScenery(), ids::k_Scenery, gameData, resources::k_SceneFile));

	// The light of the scene: the sky, the sun, the fog and the post-processing of the game.
	static_cast<void>(resources::LoadResource(resources.GetLighting(), ids::k_Lighting, gameData, resources::k_SceneFile));
	return loaded;
}

#if defined(__EMSCRIPTEN__)
/// Remove the game data and everything that the caches read from it.
void ForgetGameData(resources::ResourcesInterface& resources)
{
	namespace ids = resources::ids;
	resources.GetLighting().erase(ids::k_Lighting.value());
	resources.GetScenery().erase(ids::k_Scenery.value());
	resources.GetLandMaterials().erase(ids::k_Terrain.value());
	resources.GetTerrains().erase(ids::k_Terrain.value());
	resources.GetRoadSets().erase(ids::k_RoadSets.value());
	resources.GetDistricts().erase(ids::k_Districts.value());
	resources.GetDecorationInfo().erase(ids::k_DecorationInfo.value());
	resources.GetObjectCatalogues().erase(ids::k_ObjectCatalogue.value());
	resources.GetDecorationInfo().erase(ids::k_DecorationTable.value());
	resources.GetBlockInfo().erase(ids::k_BlockTable.value());
	resources.GetTextAssets().erase(ids::k_DecorationTable.value());
	resources.GetTextAssets().erase(ids::k_BlockTable.value());
	resources.GetHandPowers().erase(ids::k_HandPowers.value());
	resources.GetRegionTable().erase(ids::k_RegionTable.value());
	resources.GetTextAssets().erase(ids::k_RegionTable.value());
	resources.GetTextAssets().erase(ids::k_BusinessGifts.value());
	resources.GetTextAssets().erase(ids::k_BusinessDecisions.value());
	ForgetTableStatements(resources);
	resources.GetFlowScripts().clear();
	resources.GetFlowScriptIndex().erase(ids::k_FlowScripts.value());
	resources.GetTextAssets().erase(ids::k_HandPowers.value());
	resources.GetTextAssets().erase(ids::k_DecorationInfo.value());
	resources.GetQuestSaves().erase(ids::k_StartMapQuests.value());
	resources.GetGameStates().erase(ids::k_StartMap.value());
	resources.GetTextAssets().erase(ids::k_Districts.value());
	resources.GetTextAssets().erase(ids::k_StartMap.value());
	resources.GetGameData().erase(ids::k_GameData.value());
}
#endif
} // namespace

Result<LoadedMap> LoadStartMap(resources::ResourcesInterface& resources, const std::filesystem::path& dataFile,
                               ecs::Registry& registry)
{
	auto gameData = resources::LoadResource(resources.GetGameData(), resources::ids::k_GameData, dataFile);
	if (!gameData)
	{
		return MakeError("the game data at {} does not open", dataFile.string());
	}
	return LoadFromGameData(resources, *gameData, registry);
}

#if defined(__EMSCRIPTEN__)
Result<LoadedMap> LoadPickedStartMap(resources::ResourcesInterface& resources, ecs::Registry& registry)
{
	ForgetGameData(resources);
	auto gameData = resources::LoadResource(resources.GetGameData(), resources::ids::k_GameData, resources::PickedFile {});
	if (!gameData)
	{
		return MakeError("the picked file does not open as game data");
	}
	return LoadFromGameData(resources, *gameData, registry);
}
#endif

} // namespace moa::editor
