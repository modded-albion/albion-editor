/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <condition_variable>

#include <atomic>
#include <chrono>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include <moa/common/Result.h>

#include "ResourceTypes.h"

namespace moa::resources
{

/// A request for a prefab model: a prefab name in the resources file, or an object reference.
struct ModelRequest
{
	std::string key;
	/// The name of a prefab, or empty. The queue looks for a root GameObject of the resources file with the name, then
	/// for a path that the game loads by name (`Resources.Load`), then for any GameObject of the resources file.
	std::string name;
	ObjectRef reference;      ///< Used when the name is empty.
	bool withChildren = true; ///< False for one GameObject alone, for example a mesh of the scenery.
};

/// The ways to find a prefab by its name in the game data.
struct PrefabIndex
{
	std::unordered_map<std::string, int64_t> roots; ///< The root GameObjects of the resources file.
	/// The paths that the game loads by name, in lower case, and their objects (PPtrs from the global managers file).
	std::unordered_map<std::string, unityfs::PPtr> container;
	/// All GameObjects of the resources file. The queue makes this index only when a name is not in the others.
	std::optional<std::unordered_map<std::string, int64_t>> all;
	bool allFailed = false;
};

/// Make the index of the root GameObjects and of the paths that the game loads by name.
[[nodiscard]] Result<PrefabIndex> IndexPrefabs(GameData& gameData);

/// Find a prefab by its name: a root GameObject, a path that the game loads by name (in any case), or any GameObject.
[[nodiscard]] Result<ObjectRef> FindPrefab(GameData& gameData, PrefabIndex& index, const std::string& name);

/// The answer to a request. `model` is null if the prefab does not load; `error` then gives the reason.
struct ModelResult
{
	std::string key;
	std::shared_ptr<PrefabModel> model;
	std::string error;
};

/// Read prefab models on a thread of their own, so that a frame of the editor never waits for the game data. The
/// thread opens its own view of the game data file, because the asset readers are not safe on two threads at the
/// same time. Before the first model, it finds the root GameObjects of the resources file by name.
///
/// A build without threads (the browser) reads the models on the main thread instead: `Pump` reads one model or
/// more in each frame, in a time limit, with the game data that the editor has open. The interface is the same.
class ModelQueue
{
public:
	ModelQueue() = default;
	ModelQueue(const ModelQueue&) = delete;
	ModelQueue& operator=(const ModelQueue&) = delete;
	~ModelQueue();

	/// True when this build reads the models on a thread of their own.
	static constexpr bool k_HasThread =
#if defined(__EMSCRIPTEN__) && !defined(__EMSCRIPTEN_PTHREADS__)
	    false;
#else
	    true;
#endif

	/// Start the queue on a game data file. A second call with another file stops the first start. A build without
	/// threads uses `openData`, the game data that the editor has open, because the browser cannot open the file
	/// again by its name.
	void Start(const std::filesystem::path& gameData, std::shared_ptr<GameData> openData = nullptr);

	/// In a build without threads, read models until the time limit ends (at least one model). Elsewhere it does
	/// nothing, because the thread reads them.
	void Pump(std::chrono::milliseconds budget);

	/// Stop the thread and forget the requests and the answers.
	void Stop();

	[[nodiscard]] bool Running() const { return _thread.joinable() || _openData != nullptr; }
	[[nodiscard]] const std::filesystem::path& GameDataPath() const { return _path; }

	/// Ask for a model. With `first`, the request goes before the requests that wait, for example a model that a panel
	/// shows now.
	void Request(ModelRequest request, bool first = false);

	/// Take the answers that are ready.
	[[nodiscard]] std::vector<ModelResult> TakeResults();

	/// The number of requests that wait, and the number of models that the thread has read.
	[[nodiscard]] size_t Waiting() const;
	[[nodiscard]] size_t Done() const { return _done.load(); }

private:
	void Run();
	void ReadOnMainThread(std::chrono::milliseconds budget);

	/// Read the model of one request with the given game data and index of prefabs.
	[[nodiscard]] static ModelResult Process(GameData& gameData, PrefabIndex& index, const ModelRequest& request);

	std::filesystem::path _path;
	std::thread _thread;
	mutable std::mutex _mutex;
	std::condition_variable _wake;
	std::deque<ModelRequest> _requests;
	std::vector<ModelResult> _results;
	std::atomic<bool> _stop {false};
	std::atomic<size_t> _done {0};

	// Only for a build without threads.
	std::shared_ptr<GameData> _openData;
	std::optional<PrefabIndex> _index;
	bool _indexFailed = false;
};

/// Read one prefab model with the readers of the game data. The editor thread and the tests use this directly; the
/// queue thread uses it with its own game data. `maxTextureSize` limits the images (the largest side).
/// `withChildren` false reads the GameObject alone.
[[nodiscard]] std::shared_ptr<PrefabModel> ReadPrefabModel(GameData& gameData, const ObjectRef& prefab, std::string key,
                                                           uint32_t maxTextureSize, std::string* error,
                                                           bool withChildren = true);

} // namespace moa::resources
