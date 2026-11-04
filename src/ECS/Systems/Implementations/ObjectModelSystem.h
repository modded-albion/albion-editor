/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#if !defined(LOCATOR_IMPLEMENTATIONS)
#error "Include this file only in Locator.cpp and in tests that make their own systems"
#endif

#include <chrono>
#include <deque>
#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <entt/resource/resource.hpp>

#include "ECS/Systems/ObjectModelSystemInterface.h"
#include "Resources/ResourceTypes.h"

namespace moa::ecs::systems
{

class ObjectModelSystem final: public ObjectModelSystemInterface
{
public:
	void Update(Registry& registry, resources::ResourcesInterface& resources) override;
	[[nodiscard]] const resources::RenderModel* TreeModel(int32_t prototype) const override;
	[[nodiscard]] const resources::RenderModel* PrefabModel(resources::ResourcesInterface& resources,
	                                                        const std::string& name) override;
	[[nodiscard]] const resources::RenderModel* SceneryModel(uint32_t model) const override;
	[[nodiscard]] const resources::RenderModel* RoadPieceModel(int32_t roadType, RoadPiece piece,
	                                                           size_t variant) const override;
	[[nodiscard]] size_t RoadStraightCount(int32_t roadType) const override;
	[[nodiscard]] Stats GetStats() const override { return _stats; }
	[[nodiscard]] bool Idle() const override;

private:
	void Restart(resources::ResourcesInterface& resources, const std::filesystem::path& gameData,
	             std::shared_ptr<resources::GameData> openData);
	void Request(resources::ResourcesInterface& resources, const std::string& key, const std::string& name,
	             const resources::ObjectRef& reference, bool withChildren = true, bool first = false);
	void Upload(resources::ResourcesInterface& resources);
	void AssignModels(Registry& registry, resources::ResourcesInterface& resources);
	void FindTrees(resources::ResourcesInterface& resources);
	void FindScenery(resources::ResourcesInterface& resources);
	void AssignScenery(resources::ResourcesInterface& resources);
	void FindRoadPieces(resources::ResourcesInterface& resources);
	void AssignRoadPieces(resources::ResourcesInterface& resources);

	std::filesystem::path _gameData;
	std::unordered_set<std::string> _requested;
	std::unordered_set<std::string> _failed;
	std::unordered_set<std::string> _ready;
	std::unordered_set<std::string> _emptyLogged; ///< The appearances with no model parts that the log names.
	std::deque<std::shared_ptr<resources::PrefabModel>> _toUpload;
	size_t _nextImage = 0;          ///< The next drawn image of the first prefab to upload.
	const void* _terrain = nullptr; ///< The land whose trees the system asked for.
	std::vector<std::string> _treeKeys;
	std::vector<entt::resource<resources::RenderModel>> _trees;
	const resources::Scenery* _scenery = nullptr; ///< The scenery whose models the system asked for.
	std::vector<entt::resource<resources::RenderModel>> _sceneryModels;
	size_t _sceneryWaiting = 0;                     ///< The models of the scenery that are not ready and did not fail.
	const resources::RoadSets* _roadSets = nullptr; ///< The road sets whose pieces the system asked for.
	/// The pieces of each road set: its straight pieces, then its cap and its end cap. A missing piece has an empty key.
	struct RoadPieces
	{
		std::vector<std::string> keys;
		std::vector<entt::resource<resources::RenderModel>> models;
		size_t straights = 0;
	};
	std::vector<RoadPieces> _roadPieces;
	Stats _stats;
	std::chrono::steady_clock::time_point _start;
	std::chrono::steady_clock::time_point _lastProgress;
	bool _logged = false; ///< The log has the time of the last full load.
};

} // namespace moa::ecs::systems
