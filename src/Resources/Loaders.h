/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

// The loaders of the resource caches. Each loader is a functor with `result_type = std::shared_ptr<T>`. A loader
// that fails writes the reason to the log and returns an empty pointer. It never throws.
//
// To add a cache for a new asset class (for example Mesh, Texture2D or Material):
// 1. Add a loader here. Read the bytes with `ReadNamedObject` (the game data, the file, the class, the name), then
//    convert the bytes with the reader of the class.
// 2. Add the cache type and a getter to `ResourcesInterface`, and the cache to `Resources`.
// 3. Load through `LoadResource`, with an `entt::hashed_string` id of the asset name.

#include <cstddef>

#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include <entt/core/hashed_string.hpp>
#include <entt/resource/cache.hpp>
#include <entt/resource/resource.hpp>
#include <moa/gamestate/DecorationInfo.h>
#include <moa/gamestate/GameState.h>
#include <moa/gamestate/HandPowers.h>
#include <moa/gamestate/KnackTable.h>
#include <moa/gamestate/ObjectCatalogue.h>
#include <moa/gamestate/QuestSave.h>
#include <moa/gamestate/RegionTable.h>
#include <moa/unityfs/ByteSource.h>
#include <moa/unityfs/Objects.h>
#include <spdlog/spdlog.h>

#include "ResourceTypes.h"

namespace moa::resources
{

#if defined(__EMSCRIPTEN__)
/// Ask the game data loader for the file that the user picked in the browser.
struct PickedFile
{
};
#endif

/// Open the game data from a file or from a byte source (tests use memory). In the browser, it can also open the file
/// that the user picked.
struct GameDataLoader
{
	using result_type = std::shared_ptr<GameData>;

	result_type operator()(const std::filesystem::path& path) const;
	result_type operator()(std::unique_ptr<unityfs::ByteSource> source, std::filesystem::path name) const;
#if defined(__EMSCRIPTEN__)
	result_type operator()(PickedFile picked) const;
#endif
};

/// Find a TextAsset by its name in one file of the game data, and read its bytes.
struct TextAssetLoader
{
	using result_type = std::shared_ptr<unityfs::TextAsset>;

	result_type operator()(GameData& gameData, std::string_view nodePath, std::string_view name) const;
	/// Keep a TextAsset that is already in memory (tests use this).
	result_type operator()(unityfs::TextAsset text) const { return std::make_shared<unityfs::TextAsset>(std::move(text)); }
};

/// Parse a GameState JSON text, for example the `seedmoa` start map.
struct GameStateLoader
{
	using result_type = std::shared_ptr<gamestate::GameState>;

	result_type operator()(const unityfs::TextAsset& text) const;
};

/// Read the saved quests of a GameState: the `m_questSaveData` text in the form of the game's serializer.
struct QuestSaveLoader
{
	using result_type = std::shared_ptr<gamestate::QuestSave>;

	result_type operator()(const gamestate::GameState& state) const;
};

/// Parse a districts JSON text, for example `MOADistricts`.
struct DistrictsLoader
{
	using result_type = std::shared_ptr<gamestate::DistrictMap>;

	result_type operator()(const unityfs::TextAsset& text) const;
};

/// Parse the hand powers of the game (the spells of the player's hand), the `MAHandPowerInfo` text.
struct HandPowersLoader
{
	using result_type = std::shared_ptr<std::vector<gamestate::HandPower>>;

	result_type operator()(const unityfs::TextAsset& text) const;
};

/// Parse the regions of the game (the names, costs and unlock scripts of the districts), the `ReactDistrictTable`
/// text.
struct RegionTableLoader
{
	using result_type = std::shared_ptr<std::vector<gamestate::Region>>;

	result_type operator()(const unityfs::TextAsset& text) const;
};

/// Parse a table of the game's Knack data base, for example `NGBusinessGift`: the rows and the text of each field.
struct KnackTableLoader
{
	using result_type = std::shared_ptr<std::vector<gamestate::KnackRow>>;

	result_type operator()(const unityfs::TextAsset& text) const;
};

/// Find the flow scripts of the game: the TextAssets that the paths of the `ResourceManager` put in the folders of
/// the flows.
struct FlowScriptIndexLoader
{
	using result_type = std::shared_ptr<FlowScriptIndex>;

	result_type operator()(GameData& gameData) const;
};

/// Read the text of one flow script.
struct FlowScriptLoader
{
	using result_type = std::shared_ptr<FlowScript>;

	result_type operator()(GameData& gameData, const FlowScriptEntry& entry) const;
	/// Keep a script that is already in memory (tests use this).
	result_type operator()(FlowScript script) const { return std::make_shared<FlowScript>(std::move(script)); }
};

/// Read the table of the functions that a flow script can call. The editor has the table in its program.
struct ScriptFunctionsLoader
{
	using result_type = std::shared_ptr<maparser::FunctionTable>;

	result_type operator()(std::string_view json) const;
};

/// Parse the list of decorations that the game can place, the `MADecorationInfo` text.
struct DecorationInfoLoader
{
	using result_type = std::shared_ptr<std::vector<gamestate::DecorationInfo>>;

	result_type operator()(const unityfs::TextAsset& text) const;
};

/// Parse the table of the blocks that the game can build, the `NGBlockInfo` text.
struct BlockInfoLoader
{
	using result_type = std::shared_ptr<std::vector<gamestate::BlockInfo>>;

	result_type operator()(const unityfs::TextAsset& text) const;
};

/// Make the catalogue of the objects that the editor can place, from the start map and the tables of the game. A
/// table that did not load gives no objects of its kind.
struct ObjectCatalogueLoader
{
	using result_type = std::shared_ptr<gamestate::ObjectCatalogue>;

	result_type operator()(const gamestate::GameState& start, const std::vector<gamestate::DecorationInfo>* decorations,
	                       const std::vector<gamestate::BlockInfo>* blocks) const;
};

/// Find the land of a scene: the Terrain component on the GameObject with this name, and its TerrainData. Put the
/// heights at the world position of the GameObject.
struct TerrainLoader
{
	using result_type = std::shared_ptr<Terrain>;

	result_type operator()(GameData& gameData, std::string_view sceneNode, std::string_view gameObjectName) const;
};

/// Find the Transform of a GameObject and return its world position. Follow the parents up to the root.
[[nodiscard]] std::optional<glm::vec3> WorldPosition(unityfs::AssetSet& assets, std::string_view node,
                                                     const unityfs::GameObject& gameObject);

/// Read the land material (MicroSplat) of a land: its layer textures, its splat maps and the settings of its layers,
/// and put them on the GPU.
struct LandMaterialLoader
{
	using result_type = std::shared_ptr<graphics::LandMaterial>;

	result_type operator()(GameData& gameData, const Terrain& land) const;
};

/// Find the road sets of a scene: the RoadSet components in the hierarchy of the GameObject with this name, which must
/// have the RoadManager component.
struct RoadSetsLoader
{
	using result_type = std::shared_ptr<RoadSets>;

	result_type operator()(GameData& gameData, std::string_view sceneNode, std::string_view gameObjectName) const;
};

/// Find the scenery of a scene: each mesh renderer that the world of the scene shows, with its world transform and
/// level of detail.
struct SceneryLoader
{
	using result_type = std::shared_ptr<Scenery>;
	result_type operator()(GameData& gameData, std::string_view sceneNode) const;
};

/// Read the light of a scene: its RenderSettings, the procedural sky and its lights, the post-processing volumes and
/// the cubemaps of the sky. Return a result also when some parts do not read; the notes of the result tell which.
struct GameLightingLoader
{
	using result_type = std::shared_ptr<GameLighting>;
	result_type operator()(GameData& gameData, std::string_view sceneNode) const;
};

/// Take a prefab model that the model thread read. The thread does the slow reads; the cache keeps the result.
struct PrefabModelLoader
{
	using result_type = std::shared_ptr<PrefabModel>;
	result_type operator()(std::shared_ptr<PrefabModel> model) const { return model; }
};

/// Put an image on the GPU, with its mip levels.
struct TextureLoader
{
	using result_type = std::shared_ptr<graphics::GpuTexture>;
	result_type operator()(const graphics::MipImage& image) const;
};

/// Put a mesh on the GPU.
struct MeshLoader
{
	using result_type = std::shared_ptr<graphics::GpuMesh>;
	result_type operator()(const mesh::Mesh& source) const;
};

/// Make the GPU values of a material. Its images load through the texture cache, so that a texture that many
/// prefabs use goes to the GPU one time.
struct MaterialLoader
{
	using result_type = std::shared_ptr<graphics::GpuMaterial>;
	result_type operator()(const mesh::Material& material, std::span<const graphics::MipImage> images,
	                       entt::resource_cache<graphics::GpuTexture, TextureLoader>& textures) const;
};

/// The caches that a render model loads its parts through.
struct RenderCaches
{
	entt::resource_cache<graphics::GpuMesh, MeshLoader>& meshes;
	entt::resource_cache<graphics::GpuMaterial, MaterialLoader>& materials;
	entt::resource_cache<graphics::GpuTexture, TextureLoader>& textures;
};

/// Make the parts of a prefab model that the renderer draws: the merged mesh of the prefab, with one part for each
/// material.
struct RenderModelLoader
{
	using result_type = std::shared_ptr<RenderModel>;
	result_type operator()(const PrefabModel& prefab, RenderCaches caches) const;
};

/// Return the cache id of a text, for the resources that have no fixed id (prefabs, meshes, textures).
[[nodiscard]] entt::id_type IdOf(std::string_view text);

/// Return the id of an image in the texture cache. Prefabs that use the same image share one texture.
[[nodiscard]] entt::id_type TextureId(const graphics::MipImage& image);

/// Find the first object of a class with this name in one file of the game data, and read all its bytes. Each loader
/// of an asset class starts with this step. Return an empty value and write the reason to the log if it fails.
[[nodiscard]] std::optional<std::vector<std::byte>> ReadNamedObject(GameData& gameData, std::string_view nodePath,
                                                                    unityfs::ClassId classId, std::string_view name);

/// Load a resource into a cache with an id that the code makes at run time, and return its handle. If the loader
/// fails, remove the empty entry, and return an empty handle.
template <typename Cache, typename... Args>
auto LoadResourceAt(Cache& cache, entt::id_type id, Args&&... args)
{
	auto [it, loaded] = cache.load(id, std::forward<Args>(args)...);
	if (!it->second)
	{
		cache.erase(id);
		return decltype(cache[id]) {};
	}
	return cache[id];
}

/// Load a resource into a cache, and return its handle. If the loader fails, remove the empty entry from the cache,
/// so that a later call can try again, and return an empty handle.
template <typename Cache, typename... Args>
auto LoadResource(Cache& cache, entt::hashed_string id, Args&&... args)
{
	auto [it, loaded] = cache.load(id.value(), std::forward<Args>(args)...);
	if (!it->second)
	{
		cache.erase(id.value());
		return decltype(cache[id.value()]) {};
	}
	return cache[id.value()];
}

} // namespace moa::resources
