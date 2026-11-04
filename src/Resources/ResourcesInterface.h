/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <string_view>

#include <entt/core/hashed_string.hpp>
#include <entt/resource/cache.hpp>

#include "CustomPack.h"
#include "Loaders.h"
#include "ModelQueue.h"

namespace moa::resources
{

using namespace entt::literals;

/// The identifiers of the resources that the editor loads.
namespace ids
{
constexpr auto k_GameData = "game_data"_hs;
constexpr auto k_StartMap = "seedmoa"_hs;
constexpr auto k_Districts = "MOADistricts"_hs;
/// The saved quests of the start map.
constexpr auto k_StartMapQuests = "seedmoa.m_questSaveData"_hs;
/// The list of decorations of the decoration strip of the game (a part of the decoration table).
constexpr auto k_DecorationInfo = "MADecorationInfo"_hs;
/// The decoration table: the game makes a decoration of a start map only if its name is in this table.
constexpr auto k_DecorationTable = "NGDecorationInfo"_hs;
/// The table of the blocks of buildings and wild blocks.
constexpr auto k_BlockTable = "NGBlockInfo"_hs;
/// The objects that the editor can place in the start map.
constexpr auto k_ObjectCatalogue = "seedmoa.catalogue"_hs;
/// The hand powers of the game: the spells of the player's hand, for all maps.
constexpr auto k_HandPowers = "MAHandPowerInfo"_hs;
/// The regions of the game: the names, costs and unlock scripts of the districts, for all maps.
constexpr auto k_RegionTable = "ReactDistrictTable"_hs;
/// The Knack tables whose statements can name a district: the gifts and the decisions of the businesses.
constexpr auto k_BusinessGifts = "NGBusinessGift"_hs;
constexpr auto k_BusinessDecisions = "NGBusinessDecision"_hs;
/// The flow script that gives the rewards of a region unlock.
constexpr auto k_RegionUnlockScript = "flows/regionunlocks/regionunlockscripts";
constexpr auto k_Terrain = "MoATerrain"_hs;
/// The list of the flow scripts of the game.
constexpr auto k_FlowScripts = "flow_scripts"_hs;
/// The table of the functions that the flow scripts can call.
constexpr auto k_ScriptFunctions = "maparser_functions"_hs;
/// The GameObject of the scene that has the road manager.
constexpr auto k_RoadSets = "Managers"_hs;
constexpr auto k_Scenery = "level1_scenery"_hs;
/// The light of the main scene.
constexpr auto k_Lighting = "level1_lighting"_hs;
/// The table of the creatures, whose names the tournament waves use.
constexpr auto k_CreatureTable = "MACreatureInfo"_hs;
/// The id of a Knack table in the TextAsset cache and in the table cache: a hash of the name of its TextAsset.
[[nodiscard]] inline entt::id_type KnackTableId(std::string_view name)
{
	return entt::hashed_string::value(name.data(), name.size());
}
/// The id of the text of one flow script in its cache: a hash of its path.
[[nodiscard]] inline entt::id_type FlowScriptId(std::string_view path)
{
	return entt::hashed_string::value(path.data(), path.size());
}
} // namespace ids

using GameDataCache = entt::resource_cache<GameData, GameDataLoader>;
using TextAssetCache = entt::resource_cache<unityfs::TextAsset, TextAssetLoader>;
using GameStateCache = entt::resource_cache<gamestate::GameState, GameStateLoader>;
using QuestSaveCache = entt::resource_cache<gamestate::QuestSave, QuestSaveLoader>;
using DistrictsCache = entt::resource_cache<gamestate::DistrictMap, DistrictsLoader>;
using HandPowersCache = entt::resource_cache<std::vector<gamestate::HandPower>, HandPowersLoader>;
using RegionTableCache = entt::resource_cache<std::vector<gamestate::Region>, RegionTableLoader>;
using KnackTableCache = entt::resource_cache<std::vector<gamestate::KnackRow>, KnackTableLoader>;
using FlowScriptIndexCache = entt::resource_cache<FlowScriptIndex, FlowScriptIndexLoader>;
using FlowScriptCache = entt::resource_cache<FlowScript, FlowScriptLoader>;
using ScriptFunctionsCache = entt::resource_cache<maparser::FunctionTable, ScriptFunctionsLoader>;
using DecorationInfoCache = entt::resource_cache<std::vector<gamestate::DecorationInfo>, DecorationInfoLoader>;
using BlockInfoCache = entt::resource_cache<std::vector<gamestate::BlockInfo>, BlockInfoLoader>;
using ObjectCatalogueCache = entt::resource_cache<gamestate::ObjectCatalogue, ObjectCatalogueLoader>;
using TerrainCache = entt::resource_cache<Terrain, TerrainLoader>;
using LandMaterialCache = entt::resource_cache<graphics::LandMaterial, LandMaterialLoader>;
using RoadSetsCache = entt::resource_cache<RoadSets, RoadSetsLoader>;
using SceneryCache = entt::resource_cache<Scenery, SceneryLoader>;
using LightingCache = entt::resource_cache<GameLighting, GameLightingLoader>;
using PrefabCache = entt::resource_cache<PrefabModel, PrefabModelLoader>;
using TextureCache = entt::resource_cache<graphics::GpuTexture, TextureLoader>;
using MeshCache = entt::resource_cache<graphics::GpuMesh, MeshLoader>;
using MaterialCache = entt::resource_cache<graphics::GpuMaterial, MaterialLoader>;
using ModelCache = entt::resource_cache<RenderModel, RenderModelLoader>;
#if defined(MOA_CUSTOM_CONTENT)
using CustomModelCache = entt::resource_cache<CustomModel, CustomModelLoader>;
using CustomPackCache = entt::resource_cache<CustomPackFolder, CustomPackLoader>;
#endif

/// The resource caches. Each asset loads one time, through its cache, and code finds it by its id.
class ResourcesInterface
{
public:
	virtual ~ResourcesInterface() = default;

	[[nodiscard]] virtual GameDataCache& GetGameData() = 0;
	[[nodiscard]] virtual TextAssetCache& GetTextAssets() = 0;
	[[nodiscard]] virtual GameStateCache& GetGameStates() = 0;
	[[nodiscard]] virtual QuestSaveCache& GetQuestSaves() = 0;
	[[nodiscard]] virtual DistrictsCache& GetDistricts() = 0;
	[[nodiscard]] virtual DecorationInfoCache& GetDecorationInfo() = 0;
	/// The block tables of the game, by the id of their text asset.
	[[nodiscard]] virtual BlockInfoCache& GetBlockInfo() = 0;
	/// The objects that the editor can place, by the id of the start map that they are for.
	[[nodiscard]] virtual ObjectCatalogueCache& GetObjectCatalogues() = 0;
	[[nodiscard]] virtual HandPowersCache& GetHandPowers() = 0;
	[[nodiscard]] virtual RegionTableCache& GetRegionTable() = 0;
	/// The tables of the Knack data base whose fields hold statements, by `ids::KnackTableId` of their name.
	[[nodiscard]] virtual KnackTableCache& GetKnackTables() = 0;
	[[nodiscard]] virtual FlowScriptIndexCache& GetFlowScriptIndex() = 0;
	/// The original texts of the flow scripts, by the id of their path (`ids::FlowScriptId`).
	[[nodiscard]] virtual FlowScriptCache& GetFlowScripts() = 0;
	[[nodiscard]] virtual ScriptFunctionsCache& GetScriptFunctions() = 0;
	[[nodiscard]] virtual TerrainCache& GetTerrains() = 0;
	/// The land materials on the GPU, by the id of their land.
	[[nodiscard]] virtual LandMaterialCache& GetLandMaterials() = 0;
	[[nodiscard]] virtual RoadSetsCache& GetRoadSets() = 0;
	[[nodiscard]] virtual SceneryCache& GetScenery() = 0;
	/// The light of the scenes, by the id of their scene.
	[[nodiscard]] virtual LightingCache& GetLighting() = 0;
	/// The prefab models on the CPU, by the id of their key (`IdOf`).
	[[nodiscard]] virtual PrefabCache& GetPrefabs() = 0;
	[[nodiscard]] virtual TextureCache& GetTextures() = 0;
	[[nodiscard]] virtual MeshCache& GetMeshes() = 0;
	[[nodiscard]] virtual MaterialCache& GetMaterials() = 0;
	/// The prefab models on the GPU, by the id of their key (`IdOf`).
	[[nodiscard]] virtual ModelCache& GetModels() = 0;
	/// The thread that reads prefab models from the game data.
	[[nodiscard]] virtual ModelQueue& GetModelQueue() = 0;
#if defined(MOA_CUSTOM_CONTENT)
	/// The models of the custom items (GLB files), by `IdOf` of their path.
	[[nodiscard]] virtual CustomModelCache& GetCustomModels() = 0;
	/// The packs that the editor opened, by `IdOf` of their folder.
	[[nodiscard]] virtual CustomPackCache& GetCustomPacks() = 0;
#endif
};

} // namespace moa::resources
