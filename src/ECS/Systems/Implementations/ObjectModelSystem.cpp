/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#define LOCATOR_IMPLEMENTATIONS

#include "ObjectModelSystem.h"

#include <algorithm>
#include <chrono>
#include <format>

#include <spdlog/spdlog.h>

#include "ECS/Components/Editing.h"
#include "ECS/Components/MapObject.h"
#include "ECS/Components/ObjectModel.h"
#include "ECS/Registry.h"
#include "ECS/Systems/ObjectModelRules.h"
#include "Resources/ResourcesInterface.h"

namespace moa::ecs::systems
{

namespace
{
/// In a build without threads, the time of each frame that reads models. One model always loads.
constexpr std::chrono::milliseconds k_MainThreadReadTime {4};
/// The time that one frame can use to put models on the GPU. One model always goes, so that the loads move on.
constexpr auto k_UploadBudget = std::chrono::milliseconds(4);
/// The data that one frame can send to the GPU. bgfx copies it to the GPU when the frame ends, after the time above.
constexpr size_t k_UploadBytes = size_t {8} << 20;

/// Return the bytes of the mesh of a prefab on the GPU.
[[nodiscard]] size_t MeshBytes(const resources::PrefabModel& prefab)
{
	size_t bytes = prefab.merged.mesh.positions.size() * graphics::ModelVertexLayout().getStride();
	for (const auto& subMesh : prefab.merged.mesh.subMeshes)
	{
		bytes += subMesh.indices.size() * sizeof(uint32_t);
	}
	return bytes;
}

/// Return the images that the materials of a prefab draw with.
[[nodiscard]] std::vector<size_t> DrawnImages(const resources::PrefabModel& prefab)
{
	std::vector<size_t> result;
	for (const auto& material : prefab.model.materials)
	{
		for (const auto& reference : {material.baseColourTexture, material.normalTexture,
		                              material.occlusionRoughnessMetallicTexture, material.emissiveTexture})
		{
			if (reference && reference->image < prefab.images.size() &&
			    std::ranges::find(result, reference->image) == result.end())
			{
				result.push_back(reference->image);
			}
		}
	}
	return result;
}

[[nodiscard]] std::string ReferenceKey(const resources::ObjectRef& reference)
{
	return std::format("{}#{}", reference.node, reference.pathId);
}
} // namespace

void ObjectModelSystem::Restart(resources::ResourcesInterface& resources, const std::filesystem::path& gameData,
                                std::shared_ptr<resources::GameData> openData)
{
	_gameData = gameData;
	_requested.clear();
	_failed.clear();
	_emptyLogged.clear();
	_ready.clear();
	_toUpload.clear();
	_nextImage = 0;
	_terrain = nullptr;
	_treeKeys.clear();
	_trees.clear();
	_scenery = nullptr;
	_sceneryModels.clear();
	_sceneryWaiting = 0;
	_roadSets = nullptr;
	_roadPieces.clear();
	resources.GetModels().clear();
	resources.GetPrefabs().clear();
	resources.GetModelQueue().Start(gameData, std::move(openData));
	_start = std::chrono::steady_clock::now();
	_logged = false;
}

void ObjectModelSystem::Request(resources::ResourcesInterface& resources, const std::string& key, const std::string& name,
                                const resources::ObjectRef& reference, bool withChildren, bool first)
{
	if (_requested.insert(key).second)
	{
		resources.GetModelQueue().Request({.key = key, .name = name, .reference = reference, .withChildren = withChildren},
		                                  first);
	}
}

void ObjectModelSystem::Upload(resources::ResourcesInterface& resources)
{
	// A build without threads reads the models here, in a part of each frame. Elsewhere this does nothing.
	resources.GetModelQueue().Pump(k_MainThreadReadTime);
	for (auto& result : resources.GetModelQueue().TakeResults())
	{
		if (!result.model)
		{
			_failed.insert(result.key);
			spdlog::info("the model '{}' does not load; its objects show as boxes: {}", result.key, result.error);
			continue;
		}
		_toUpload.push_back(std::move(result.model));
	}

	// Each frame sends a part of the data, in a time and a size limit. The textures of a prefab go one at a time
	// first, then its mesh. The data of the first item always goes, so that the loads move on.
	const auto start = std::chrono::steady_clock::now();
	size_t bytes = 0;
	const auto full = [&](size_t next) {
		return (bytes > 0 && bytes + next > k_UploadBytes) || std::chrono::steady_clock::now() - start > k_UploadBudget;
	};
	auto& textures = resources.GetTextures();
	while (!_toUpload.empty())
	{
		const auto& front = *_toUpload.front();
		const auto images = DrawnImages(front);
		for (; _nextImage < images.size(); ++_nextImage)
		{
			const auto& image = front.images[images[_nextImage]];
			const auto id = resources::TextureId(image);
			if (textures.contains(id))
			{
				continue;
			}
			if (full(image.pixels.size()))
			{
				return;
			}
			static_cast<void>(resources::LoadResourceAt(textures, id, image));
			bytes += image.pixels.size();
		}
		if (full(MeshBytes(front)))
		{
			return;
		}
		bytes += MeshBytes(front);

		const auto prefab = std::move(_toUpload.front());
		_toUpload.pop_front();
		_nextImage = 0;
		const auto id = resources::IdOf(prefab->key);
		const resources::RenderCaches caches {
		    .meshes = resources.GetMeshes(), .materials = resources.GetMaterials(), .textures = textures};
		// The prefab goes through its cache on the CPU, then the render model through its cache on the GPU. The images
		// on the CPU are not necessary after that, so the prefab leaves its cache.
		auto cpu = resources::LoadResourceAt(resources.GetPrefabs(), id, prefab);
		auto gpu = cpu ? resources::LoadResourceAt(resources.GetModels(), id, *cpu, caches)
		               : entt::resource<resources::RenderModel> {};
		resources.GetPrefabs().erase(id);
		if (gpu)
		{
			_ready.insert(prefab->key);
		}
		else
		{
			_failed.insert(prefab->key);
		}
	}
}

void ObjectModelSystem::FindTrees(resources::ResourcesInterface& resources)
{
	auto& terrains = resources.GetTerrains();
	const auto id = resources::ids::k_Terrain.value();
	const resources::Terrain* land = terrains.contains(id) ? terrains[id].handle().get() : nullptr;
	if (land == _terrain)
	{
		return;
	}
	_terrain = land;
	_treeKeys.clear();
	_trees.clear();
	if (land == nullptr)
	{
		return;
	}
	for (const auto& prefab : land->treePrefabs)
	{
		_treeKeys.push_back(prefab.node.empty() ? std::string() : ReferenceKey(prefab));
		if (!prefab.node.empty())
		{
			Request(resources, _treeKeys.back(), {}, prefab);
		}
	}
	_trees.resize(_treeKeys.size());
}

void ObjectModelSystem::FindScenery(resources::ResourcesInterface& resources)
{
	auto& cache = resources.GetScenery();
	const auto id = resources::ids::k_Scenery.value();
	const resources::Scenery* scenery = cache.contains(id) ? cache[id].handle().get() : nullptr;
	if (scenery == _scenery)
	{
		return;
	}
	_scenery = scenery;
	_sceneryModels.clear();
	_sceneryWaiting = 0;
	if (scenery == nullptr)
	{
		return;
	}
	// Each model of the scenery is one GameObject of the scene alone: its children are other renderers of the scan.
	for (const auto& model : scenery->models)
	{
		Request(resources, model.key, {}, model.gameObject, false);
	}
	_sceneryModels.resize(scenery->models.size());
	_sceneryWaiting = scenery->models.size();
}

void ObjectModelSystem::AssignScenery(resources::ResourcesInterface& resources)
{
	if (_scenery == nullptr || _sceneryWaiting == 0)
	{
		return;
	}
	auto& models = resources.GetModels();
	_sceneryWaiting = 0;
	for (size_t i = 0; i < _sceneryModels.size(); ++i)
	{
		if (_sceneryModels[i])
		{
			continue;
		}
		const auto& key = _scenery->models[i].key;
		if (_ready.contains(key))
		{
			const auto id = resources::IdOf(key);
			if (models.contains(id))
			{
				_sceneryModels[i] = models[id];
				continue;
			}
		}
		if (!_failed.contains(key))
		{
			++_sceneryWaiting;
		}
	}
}

void ObjectModelSystem::FindRoadPieces(resources::ResourcesInterface& resources)
{
	auto& cache = resources.GetRoadSets();
	const auto id = resources::ids::k_RoadSets.value();
	const resources::RoadSets* roadSets = cache.contains(id) ? cache[id].handle().get() : nullptr;
	if (roadSets == _roadSets)
	{
		return;
	}
	_roadSets = roadSets;
	_roadPieces.clear();
	if (roadSets == nullptr)
	{
		return;
	}
	for (const auto& set : roadSets->sets)
	{
		RoadPieces pieces;
		pieces.straights = set.straights.size();
		std::vector<const resources::ObjectRef*> references;
		for (const auto& straight : set.straights)
		{
			references.push_back(&straight);
		}
		references.push_back(&set.cap);
		references.push_back(&set.capEnd);
		for (const auto* reference : references)
		{
			pieces.keys.push_back(reference->node.empty() ? std::string() : ReferenceKey(*reference));
			if (!reference->node.empty())
			{
				Request(resources, pieces.keys.back(), {}, *reference);
			}
		}
		pieces.models.resize(pieces.keys.size());
		_roadPieces.push_back(std::move(pieces));
	}
}

void ObjectModelSystem::AssignRoadPieces(resources::ResourcesInterface& resources)
{
	auto& models = resources.GetModels();
	for (auto& pieces : _roadPieces)
	{
		for (size_t i = 0; i < pieces.keys.size(); ++i)
		{
			const auto& key = pieces.keys[i];
			if (!pieces.models[i] && !key.empty() && _ready.contains(key))
			{
				const auto id = resources::IdOf(key);
				if (models.contains(id))
				{
					pieces.models[i] = models[id];
				}
			}
		}
	}
}

void ObjectModelSystem::AssignModels(Registry& registry, resources::ResourcesInterface& resources)
{
	auto& models = resources.GetModels();
	const ModelLookup lookup = [&models](std::string_view name) -> entt::resource<resources::RenderModel> {
		const auto id = resources::IdOf(name);
		return models.contains(id) ? models[id] : entt::resource<resources::RenderModel> {};
	};
	const auto view = registry.View<const components::Appearance>(entt::exclude<components::ObjectModel>);
	std::vector<std::pair<entt::entity, components::ObjectModel>> done;
	for (const auto entity : view)
	{
		const auto& appearance = view.get<const components::Appearance>(entity);
		bool waiting = false;
		for (const auto& name : RequiredPrefabs(appearance))
		{
			Request(resources, name, name, {});
			waiting = waiting || (!_ready.contains(name) && !_failed.contains(name));
		}
		if (!waiting)
		{
			auto model = ComposeObjectModel(appearance, lookup);
			const auto& name = appearance.prefab.empty() ? appearance.design : appearance.prefab;
			if (model.parts.empty() && _emptyLogged.insert(name).second)
			{
				spdlog::info("the object '{}' has no model parts; it shows as a box", name);
			}
			done.emplace_back(entity, std::move(model));
		}
	}
	for (auto& [entity, model] : done)
	{
		registry.Assign<components::ObjectModel>(entity, std::move(model));
	}

	for (size_t i = 0; i < _treeKeys.size(); ++i)
	{
		if (!_trees[i] && !_treeKeys[i].empty() && _ready.contains(_treeKeys[i]))
		{
			_trees[i] = lookup(_treeKeys[i]);
		}
	}
}

void ObjectModelSystem::Update(Registry& registry, resources::ResourcesInterface& resources)
{
	auto& gameData = resources.GetGameData();
	const auto id = resources::ids::k_GameData.value();
	if (!gameData.contains(id) || !gameData[id])
	{
		return;
	}
	const auto& path = gameData[id]->path;
	if (path != _gameData || !resources.GetModelQueue().Running())
	{
		if (path == _gameData && !_requested.empty())
		{
			// The queue did not start or stopped. The objects stay boxes.
			return;
		}
		Restart(resources, path, gameData[id].handle());
	}
	FindTrees(resources);
	Upload(resources);
	AssignModels(registry, resources);
	// The pieces of the paths and the scenery ask after the map objects, so that the queue reads the models of the
	// objects first.
	FindRoadPieces(resources);
	AssignRoadPieces(resources);
	FindScenery(resources);
	AssignScenery(resources);

	_stats.requested = _requested.size();
	_stats.ready = _ready.size();
	_stats.failed = _failed.size();
	_stats.objects = 0;
	_stats.boxes = 0;
	_stats.sceneryModels = _sceneryModels.size();
	_stats.sceneryInstances = _scenery != nullptr ? _scenery->instances.size() : 0;
	_stats.sceneryReady =
	    static_cast<size_t>(std::ranges::count_if(_sceneryModels, [](const auto& model) { return static_cast<bool>(model); }));
	for (const auto entity : registry.View<const components::ObjectModel>(entt::exclude<components::Removed>))
	{
		const auto& model = registry.Get<components::ObjectModel>(entity);
		++(model.parts.empty() ? _stats.boxes : _stats.objects);
	}
	if (!_logged && std::chrono::steady_clock::now() - _lastProgress > std::chrono::seconds(10))
	{
		_lastProgress = std::chrono::steady_clock::now();
		spdlog::info("the object models: {} of {} prefabs ready, {} failed, {} wait for the model thread", _stats.ready,
		             _stats.requested, _stats.failed, resources.GetModelQueue().Waiting());
	}
	if (!_logged && Idle())
	{
		_logged = true;
		const std::chrono::duration<double> time = std::chrono::steady_clock::now() - _start;
		spdlog::info("the object models are ready in {:.1f} s: {} of {} prefabs loaded, {} objects with a model, {} boxes, "
		             "{} of {} scenery models",
		             time.count(), _stats.ready, _stats.requested, _stats.objects, _stats.boxes, _stats.sceneryReady,
		             _stats.sceneryModels);
	}
}

bool ObjectModelSystem::Idle() const
{
	return _stats.requested > 0 && _stats.ready + _stats.failed >= _stats.requested;
}

const resources::RenderModel* ObjectModelSystem::SceneryModel(uint32_t model) const
{
	if (model >= _sceneryModels.size() || !_sceneryModels[model])
	{
		return nullptr;
	}
	return _sceneryModels[model].handle().get();
}

const resources::RenderModel* ObjectModelSystem::RoadPieceModel(int32_t roadType, RoadPiece piece, size_t variant) const
{
	if (roadType < 0 || static_cast<size_t>(roadType) >= _roadPieces.size())
	{
		return nullptr;
	}
	const auto& pieces = _roadPieces[static_cast<size_t>(roadType)];
	size_t index = 0;
	switch (piece)
	{
	case RoadPiece::Straight:
		if (variant >= pieces.straights)
		{
			return nullptr;
		}
		index = variant;
		break;
	case RoadPiece::Cap:
		index = pieces.straights;
		break;
	case RoadPiece::CapEnd:
		index = pieces.straights + 1;
		break;
	}
	return pieces.models[index] ? pieces.models[index].handle().get() : nullptr;
}

size_t ObjectModelSystem::RoadStraightCount(int32_t roadType) const
{
	if (roadType < 0 || static_cast<size_t>(roadType) >= _roadPieces.size())
	{
		return 0;
	}
	return _roadPieces[static_cast<size_t>(roadType)].straights;
}

const resources::RenderModel* ObjectModelSystem::PrefabModel(resources::ResourcesInterface& resources, const std::string& name)
{
	// The panel shows the model now, so the request goes before the models of the map that wait.
	Request(resources, name, name, {}, true, true);
	if (!_ready.contains(name))
	{
		return nullptr;
	}
	auto& models = resources.GetModels();
	const auto id = resources::IdOf(name);
	return models.contains(id) ? models[id].handle().get() : nullptr;
}

const resources::RenderModel* ObjectModelSystem::TreeModel(int32_t prototype) const
{
	if (prototype < 0 || static_cast<size_t>(prototype) >= _trees.size() || !_trees[prototype])
	{
		return nullptr;
	}
	return _trees[prototype].handle().get();
}

} // namespace moa::ecs::systems
