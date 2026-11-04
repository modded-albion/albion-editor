/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "ModelQueue.h"

#include <cctype>

#include <algorithm>
#include <chrono>
#include <unordered_map>

#include <moa/unityfs/Objects.h>
#include <moa/unitymesh/UnityModel.h>
#include <spdlog/spdlog.h>

#include "Loaders.h"

namespace moa::resources
{

namespace
{
/// The editor shows many models at once. Small images keep the memory low and the loads fast.
constexpr uint32_t k_EditorTextureSize = 512;
} // namespace

Result<PrefabIndex> IndexPrefabs(GameData& gameData)
{
	auto& assets = *gameData.assets;
	auto roots = unitymesh::IndexRootGameObjects(assets, k_ResourcesFile);
	if (!roots)
	{
		return roots.GetError();
	}
	PrefabIndex index {.roots = std::move(*roots), .container = {}, .all = std::nullopt, .allFailed = false};
	// The paths that the game loads by name. Without them, the roots and the full index still find most prefabs.
	auto managers = assets.File(k_GlobalManagersFile);
	const auto* node = assets.GetBundle().FindNode(k_GlobalManagersFile);
	if (!managers || node == nullptr)
	{
		spdlog::warn("the game data has no '{}'; prefabs load only by the names of their GameObjects", k_GlobalManagersFile);
		return index;
	}
	for (const auto& object : (*managers)->GetObjects())
	{
		if (object.classId != static_cast<int32_t>(unityfs::ClassId::ResourceManager))
		{
			continue;
		}
		auto data = (*managers)->ReadObject(assets.GetBundle(), *node, object);
		auto entries =
		    data ? unityfs::ReadResourceContainer(*data) : Result<std::vector<unityfs::ResourceEntry>>(data.GetError());
		if (!entries)
		{
			spdlog::warn("the ResourceManager does not read: {}", entries.GetError().message);
			break;
		}
		for (auto& entry : *entries)
		{
			index.container.try_emplace(std::move(entry.path), entry.object);
		}
	}
	return index;
}

Result<ObjectRef> FindPrefab(GameData& gameData, PrefabIndex& index, const std::string& name)
{
	if (const auto root = index.roots.find(name); root != index.roots.end())
	{
		return ObjectRef {.node = std::string(k_ResourcesFile), .pathId = root->second};
	}
	auto& assets = *gameData.assets;
	std::string path = name;
	std::ranges::transform(path, path.begin(),
	                       [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
	if (const auto entry = index.container.find(path); entry != index.container.end())
	{
		auto location = assets.Resolve(k_GlobalManagersFile, entry->second);
		if (location && location->object->classId == static_cast<int32_t>(unityfs::ClassId::GameObject))
		{
			return ObjectRef {.node = location->node->path, .pathId = location->object->pathId};
		}
	}
	if (!index.all && !index.allFailed)
	{
		// One pass over all GameObjects of the resources file. Only names that are not prefabs need it.
		auto all = unitymesh::IndexAllGameObjects(assets, k_ResourcesFile);
		if (all)
		{
			spdlog::info("the model thread found {} GameObject names in {}", all->size(), k_ResourcesFile);
			index.all = std::move(*all);
		}
		else
		{
			spdlog::warn("the model thread cannot list all GameObjects: {}", all.GetError().message);
			index.allFailed = true;
		}
	}
	if (index.all)
	{
		if (const auto found = index.all->find(name); found != index.all->end())
		{
			return ObjectRef {.node = std::string(k_ResourcesFile), .pathId = found->second};
		}
	}
	return MakeError("no GameObject and no resource path has the name '{}'", name);
}

std::shared_ptr<PrefabModel> ReadPrefabModel(GameData& gameData, const ObjectRef& prefab, std::string key,
                                             uint32_t maxTextureSize, std::string* error, bool withChildren)
{
	auto& assets = *gameData.assets;
	const unitymesh::ModelOptions options {
	    .maxTextureSize = maxTextureSize, .withChildren = withChildren, .shownPartsOnly = true};
	auto model = unitymesh::BuildModel(assets, prefab.node, prefab.pathId, options);
	if (!model)
	{
		if (error != nullptr)
		{
			*error = model.GetError().message;
		}
		return nullptr;
	}
	auto result = std::make_shared<PrefabModel>();
	result->key = std::move(key);
	// The work that needs no GPU happens here, so that the frames only copy the data to the GPU.
	result->merged = MergeModelMeshes(*model);
	model->meshes.clear();
	model->nodes.clear();
	model->roots.clear();
	for (const auto& image : model->images)
	{
		result->images.push_back(graphics::MakeMipImage(image));
	}
	// The base and emission images hold colours; the GPU reads them as sRGB.
	for (const auto& material : model->materials)
	{
		for (const auto& reference : {material.baseColourTexture, material.emissiveTexture})
		{
			if (reference && reference->image < result->images.size())
			{
				result->images[reference->image].srgb = true;
			}
		}
	}
	model->images.clear();
	result->model = std::move(*model);
	if (auto hinges = unitymesh::ReadHinges(assets, prefab.node, prefab.pathId); hinges)
	{
		result->hinges = std::move(*hinges);
	}
	return result;
}

ModelQueue::~ModelQueue()
{
	Stop();
}

void ModelQueue::Start(const std::filesystem::path& gameData, std::shared_ptr<GameData> openData)
{
	Stop();
	_path = gameData;
	_stop = false;
	if constexpr (k_HasThread)
	{
		_thread = std::thread([this] { Run(); });
	}
	else
	{
		if (!openData)
		{
			spdlog::error("the model queue has no game data that is open; the 3D view shows boxes");
			return;
		}
		_openData = std::move(openData);
	}
}

void ModelQueue::Pump(std::chrono::milliseconds budget)
{
	if constexpr (!k_HasThread)
	{
		ReadOnMainThread(budget);
	}
	else
	{
		static_cast<void>(budget);
	}
}

void ModelQueue::ReadOnMainThread(std::chrono::milliseconds budget)
{
	if (!_openData || _indexFailed)
	{
		return;
	}
	const auto start = std::chrono::steady_clock::now();
	if (!_index)
	{
		{
			const std::scoped_lock lock(_mutex);
			if (_requests.empty())
			{
				return;
			}
		}
		// The index of the prefabs needs one pass over the root GameObjects. It takes one frame, before the first model.
		auto index = IndexPrefabs(*_openData);
		if (!index)
		{
			spdlog::error("the model queue cannot list the prefabs: {}", index.GetError().message);
			_indexFailed = true;
			return;
		}
		spdlog::info("the model queue found {} prefabs and {} resource paths", index->roots.size(), index->container.size());
		_index = std::move(*index);
	}
	// Read at least one model, then more while time is left.
	do
	{
		ModelRequest request;
		{
			const std::scoped_lock lock(_mutex);
			if (_requests.empty())
			{
				return;
			}
			request = std::move(_requests.front());
			_requests.pop_front();
		}
		auto result = Process(*_openData, *_index, request);
		++_done;
		const std::scoped_lock lock(_mutex);
		_results.push_back(std::move(result));
	} while (std::chrono::steady_clock::now() - start < budget);
}

void ModelQueue::Stop()
{
	_stop = true;
	_wake.notify_all();
	if (_thread.joinable())
	{
		_thread.join();
	}
	_openData = nullptr;
	_index.reset();
	_indexFailed = false;
	const std::scoped_lock lock(_mutex);
	_requests.clear();
	_results.clear();
}

void ModelQueue::Request(ModelRequest request, bool first)
{
	{
		const std::scoped_lock lock(_mutex);
		if (first)
		{
			_requests.push_front(std::move(request));
		}
		else
		{
			_requests.push_back(std::move(request));
		}
	}
	_wake.notify_one();
}

std::vector<ModelResult> ModelQueue::TakeResults()
{
	const std::scoped_lock lock(_mutex);
	return std::exchange(_results, {});
}

size_t ModelQueue::Waiting() const
{
	const std::scoped_lock lock(_mutex);
	return _requests.size();
}

void ModelQueue::Run()
{
	auto gameData = GameDataLoader {}(_path);
	if (!gameData)
	{
		spdlog::error("the model thread cannot open {}; the 3D view shows boxes", _path.string());
		return;
	}
	auto index = IndexPrefabs(*gameData);
	if (!index)
	{
		spdlog::error("the model thread cannot list the prefabs: {}", index.GetError().message);
		return;
	}
	spdlog::info("the model thread found {} prefabs and {} resource paths", index->roots.size(), index->container.size());

	while (!_stop)
	{
		ModelRequest request;
		{
			std::unique_lock lock(_mutex);
			_wake.wait(lock, [this] { return _stop || !_requests.empty(); });
			if (_stop)
			{
				return;
			}
			request = std::move(_requests.front());
			_requests.pop_front();
		}

		auto result = Process(*gameData, *index, request);
		++_done;
		const std::scoped_lock lock(_mutex);
		_results.push_back(std::move(result));
	}
}

ModelResult ModelQueue::Process(GameData& gameData, PrefabIndex& index, const ModelRequest& request)
{
	ModelResult result {.key = request.key, .model = nullptr, .error = {}};
	ObjectRef prefab = request.reference;
	if (!request.name.empty())
	{
		auto found = FindPrefab(gameData, index, request.name);
		if (!found)
		{
			result.error = found.GetError().message;
			return result;
		}
		prefab = std::move(*found);
	}
	const auto start = std::chrono::steady_clock::now();
	result.model = ReadPrefabModel(gameData, prefab, request.key, k_EditorTextureSize, &result.error, request.withChildren);
	const std::chrono::duration<double> time = std::chrono::steady_clock::now() - start;
	if (time.count() > 1.0)
	{
		spdlog::info("the model thread read '{}' in {:.1f} s", request.key, time.count());
	}
	return result;
}

} // namespace moa::resources
