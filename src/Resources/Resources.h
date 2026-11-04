/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#if !defined(LOCATOR_IMPLEMENTATIONS)
#error "Include this file only in Locator.cpp and in tests that make their own resources"
#endif

#include "ResourcesInterface.h"

namespace moa::resources
{

class Resources final: public ResourcesInterface
{
public:
	[[nodiscard]] GameDataCache& GetGameData() override { return _gameData; }
	[[nodiscard]] TextAssetCache& GetTextAssets() override { return _textAssets; }
	[[nodiscard]] GameStateCache& GetGameStates() override { return _gameStates; }
	[[nodiscard]] QuestSaveCache& GetQuestSaves() override { return _questSaves; }
	[[nodiscard]] DistrictsCache& GetDistricts() override { return _districts; }
	[[nodiscard]] DecorationInfoCache& GetDecorationInfo() override { return _decorationInfo; }
	[[nodiscard]] BlockInfoCache& GetBlockInfo() override { return _blockInfo; }
	[[nodiscard]] ObjectCatalogueCache& GetObjectCatalogues() override { return _objectCatalogues; }
	[[nodiscard]] HandPowersCache& GetHandPowers() override { return _handPowers; }
	[[nodiscard]] RegionTableCache& GetRegionTable() override { return _regionTable; }
	[[nodiscard]] KnackTableCache& GetKnackTables() override { return _knackTables; }
	[[nodiscard]] FlowScriptIndexCache& GetFlowScriptIndex() override { return _flowScriptIndex; }
	[[nodiscard]] FlowScriptCache& GetFlowScripts() override { return _flowScripts; }
	[[nodiscard]] ScriptFunctionsCache& GetScriptFunctions() override { return _scriptFunctions; }
	[[nodiscard]] TerrainCache& GetTerrains() override { return _terrains; }
	[[nodiscard]] LandMaterialCache& GetLandMaterials() override { return _landMaterials; }
	[[nodiscard]] RoadSetsCache& GetRoadSets() override { return _roadSets; }
	[[nodiscard]] SceneryCache& GetScenery() override { return _scenery; }
	[[nodiscard]] LightingCache& GetLighting() override { return _lighting; }
	[[nodiscard]] PrefabCache& GetPrefabs() override { return _prefabs; }
	[[nodiscard]] TextureCache& GetTextures() override { return _textures; }
	[[nodiscard]] MeshCache& GetMeshes() override { return _meshes; }
	[[nodiscard]] MaterialCache& GetMaterials() override { return _materials; }
	[[nodiscard]] ModelCache& GetModels() override { return _models; }
	[[nodiscard]] ModelQueue& GetModelQueue() override { return _modelQueue; }
#if defined(MOA_CUSTOM_CONTENT)
	[[nodiscard]] CustomModelCache& GetCustomModels() override { return _customModels; }
	[[nodiscard]] CustomPackCache& GetCustomPacks() override { return _customPacks; }
#endif

private:
	// The model thread uses only its own view of the game data. The parts of a model keep shared pointers to their
	// meshes, materials and textures. So the order of these members does not change what is destroyed first.
	ModelQueue _modelQueue;
#if defined(MOA_CUSTOM_CONTENT)
	CustomModelCache _customModels;
	CustomPackCache _customPacks;
#endif
	ModelCache _models;
	MaterialCache _materials;
	MeshCache _meshes;
	TextureCache _textures;
	PrefabCache _prefabs;
	// The parsed resources go before the data that they come from, so that they are destroyed first.
	ObjectCatalogueCache _objectCatalogues;
	QuestSaveCache _questSaves;
	GameStateCache _gameStates;
	DecorationInfoCache _decorationInfo;
	BlockInfoCache _blockInfo;
	HandPowersCache _handPowers;
	RegionTableCache _regionTable;
	KnackTableCache _knackTables;
	FlowScriptIndexCache _flowScriptIndex;
	FlowScriptCache _flowScripts;
	ScriptFunctionsCache _scriptFunctions;
	TerrainCache _terrains;
	LandMaterialCache _landMaterials;
	RoadSetsCache _roadSets;
	SceneryCache _scenery;
	LightingCache _lighting;
	DistrictsCache _districts;
	TextAssetCache _textAssets;
	GameDataCache _gameData;
};

} // namespace moa::resources
