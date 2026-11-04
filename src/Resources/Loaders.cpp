/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "Loaders.h"

#include <cmath>

#include <algorithm>
#include <format>
#include <limits>
#include <string>
#include <utility>

#include <glm/common.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/mat4x4.hpp>
#include <moa/terrain/TerrainData.h>

#if defined(__EMSCRIPTEN__)
#include <moa/unityfs/WebFileSource.h>
#endif

namespace moa::resources
{

namespace
{
[[nodiscard]] std::string_view AsText(const unityfs::TextAsset& text)
{
	return {reinterpret_cast<const char*>(text.bytes.data()), text.bytes.size()};
}
/// Return the matrix that moves a point from the space of a Transform to its parent's space.
[[nodiscard]] glm::mat4 LocalMatrix(const unityfs::Transform& transform)
{
	const glm::quat rotation(transform.rotation[3], transform.rotation[0], transform.rotation[1], transform.rotation[2]);
	const glm::vec3 position(transform.position[0], transform.position[1], transform.position[2]);
	const glm::vec3 scale(transform.scale[0], transform.scale[1], transform.scale[2]);
	glm::mat4 matrix = glm::mat4_cast(rotation);
	matrix[0] *= scale.x;
	matrix[1] *= scale.y;
	matrix[2] *= scale.z;
	matrix[3] = glm::vec4(position, 1.0f);
	return matrix;
}

} // namespace

std::optional<glm::vec3> WorldPosition(unityfs::AssetSet& assets, std::string_view node, const unityfs::GameObject& gameObject)
{
	constexpr int k_MaxDepth = 64;
	for (const auto& component : gameObject.components)
	{
		auto location = assets.Resolve(node, component);
		if (!location || location->object->classId != static_cast<int32_t>(unityfs::ClassId::Transform))
		{
			continue;
		}
		glm::mat4 world(1.0f);
		auto current = location;
		for (int depth = 0; depth < k_MaxDepth; ++depth)
		{
			auto data = assets.Read(*current);
			auto transform = data ? unityfs::ReadTransform(*data) : Result<unityfs::Transform>(data.GetError());
			if (!transform)
			{
				spdlog::error("a Transform of '{}' does not read: {}", gameObject.name, transform.GetError().message);
				return std::nullopt;
			}
			world = LocalMatrix(*transform) * world;
			if (transform->parent.IsNull())
			{
				return glm::vec3(world[3]);
			}
			current = assets.Resolve(current->node->path, transform->parent);
			if (!current)
			{
				spdlog::error("a parent of '{}' is not found: {}", gameObject.name, current.GetError().message);
				return std::nullopt;
			}
		}
		spdlog::error("the parents of '{}' go deeper than {} levels", gameObject.name, k_MaxDepth);
		return std::nullopt;
	}
	spdlog::error("the GameObject '{}' has no Transform", gameObject.name);
	return std::nullopt;
}

GameDataLoader::result_type GameDataLoader::operator()(const std::filesystem::path& path) const
{
	// A memory map where the platform has one, otherwise reads through a stream.
	auto source = unityfs::OpenFileSource(path);
	if (!source)
	{
		spdlog::error("the game data does not open: {}", source.GetError().message);
		return nullptr;
	}
	return (*this)(std::move(*source), path);
}

GameDataLoader::result_type GameDataLoader::operator()(std::unique_ptr<unityfs::ByteSource> source,
                                                       std::filesystem::path name) const
{
	auto bundle = unityfs::Bundle::Open(std::move(source));
	if (!bundle)
	{
		spdlog::error("the game data {} is not a bundle that the tools can read: {}", name.string(), bundle.GetError().message);
		return nullptr;
	}
	auto gameData = std::make_shared<GameData>();
	gameData->path = std::move(name);
	gameData->bundle = std::make_unique<unityfs::Bundle>(std::move(*bundle));
	gameData->assets = std::make_unique<unityfs::AssetSet>(*gameData->bundle);
	return gameData;
}

#if defined(__EMSCRIPTEN__)
GameDataLoader::result_type GameDataLoader::operator()(PickedFile /*picked*/) const
{
	// The source reads only the parts of the picked file that a reader asks for. The file never comes into memory.
	auto source = unityfs::WebFileSource::OpenPicked();
	if (!source)
	{
		spdlog::error("the picked file does not open: {}", source.GetError().message);
		return nullptr;
	}
	return (*this)(std::move(*source), std::filesystem::path(unityfs::WebFileSource::PickedName()));
}
#endif

std::optional<std::vector<std::byte>> ReadNamedObject(GameData& gameData, std::string_view nodePath, unityfs::ClassId classId,
                                                      std::string_view name)
{
	auto location = gameData.assets->FindNamed(nodePath, classId, name);
	if (!location)
	{
		spdlog::error("{}", location.GetError().message);
		return std::nullopt;
	}
	auto data = gameData.assets->Read(*location);
	if (!data)
	{
		spdlog::error("'{}' does not read: {}", name, data.GetError().message);
		return std::nullopt;
	}
	return std::move(*data);
}

TextAssetLoader::result_type TextAssetLoader::operator()(GameData& gameData, std::string_view nodePath,
                                                         std::string_view name) const
{
	auto data = ReadNamedObject(gameData, nodePath, unityfs::ClassId::TextAsset, name);
	if (!data)
	{
		return nullptr;
	}
	auto text = unityfs::ReadTextAsset(*data);
	if (!text)
	{
		spdlog::error("the TextAsset '{}' does not read: {}", name, text.GetError().message);
		return nullptr;
	}
	return std::make_shared<unityfs::TextAsset>(std::move(*text));
}

GameStateLoader::result_type GameStateLoader::operator()(const unityfs::TextAsset& text) const
{
	auto state = gamestate::ParseGameState(AsText(text));
	if (!state)
	{
		spdlog::error("the GameState '{}' does not parse: {}", text.name, state.GetError().message);
		return nullptr;
	}
	return std::make_shared<gamestate::GameState>(std::move(*state));
}

QuestSaveLoader::result_type QuestSaveLoader::operator()(const gamestate::GameState& state) const
{
	auto save = gamestate::ParseQuestSave(state.questSaveData);
	if (!save)
	{
		spdlog::error("the saved quests do not parse: {}", save.GetError().message);
		return nullptr;
	}
	return std::make_shared<gamestate::QuestSave>(std::move(*save));
}

DistrictsLoader::result_type DistrictsLoader::operator()(const unityfs::TextAsset& text) const
{
	auto districts = gamestate::ParseDistricts(AsText(text));
	if (!districts)
	{
		spdlog::error("the districts '{}' do not parse: {}", text.name, districts.GetError().message);
		return nullptr;
	}
	return std::make_shared<gamestate::DistrictMap>(std::move(*districts));
}

HandPowersLoader::result_type HandPowersLoader::operator()(const unityfs::TextAsset& text) const
{
	auto powers = gamestate::ParseHandPowers(AsText(text));
	if (!powers)
	{
		spdlog::error("the hand powers '{}' do not parse: {}", text.name, powers.GetError().message);
		return nullptr;
	}
	return std::make_shared<std::vector<gamestate::HandPower>>(std::move(*powers));
}

RegionTableLoader::result_type RegionTableLoader::operator()(const unityfs::TextAsset& text) const
{
	auto regions = gamestate::ParseRegionTable(AsText(text));
	if (!regions)
	{
		spdlog::error("the region table '{}' does not parse: {}", text.name, regions.GetError().message);
		return nullptr;
	}
	return std::make_shared<std::vector<gamestate::Region>>(std::move(*regions));
}

KnackTableLoader::result_type KnackTableLoader::operator()(const unityfs::TextAsset& text) const
{
	auto rows = gamestate::ParseKnackTable(AsText(text));
	if (!rows)
	{
		spdlog::error("the table '{}' does not parse: {}", text.name, rows.GetError().message);
		return nullptr;
	}
	return std::make_shared<std::vector<gamestate::KnackRow>>(std::move(*rows));
}

DecorationInfoLoader::result_type DecorationInfoLoader::operator()(const unityfs::TextAsset& text) const
{
	auto decorations = gamestate::ParseDecorationInfo(AsText(text));
	if (!decorations)
	{
		spdlog::error("the decoration list '{}' does not parse: {}", text.name, decorations.GetError().message);
		return nullptr;
	}
	return std::make_shared<std::vector<gamestate::DecorationInfo>>(std::move(*decorations));
}

BlockInfoLoader::result_type BlockInfoLoader::operator()(const unityfs::TextAsset& text) const
{
	auto blocks = gamestate::ParseBlockInfo(AsText(text));
	if (!blocks)
	{
		spdlog::error("the block list '{}' does not parse: {}", text.name, blocks.GetError().message);
		return nullptr;
	}
	return std::make_shared<std::vector<gamestate::BlockInfo>>(std::move(*blocks));
}

ObjectCatalogueLoader::result_type ObjectCatalogueLoader::operator()(const gamestate::GameState& start,
                                                                     const std::vector<gamestate::DecorationInfo>* decorations,
                                                                     const std::vector<gamestate::BlockInfo>* blocks) const
{
	const std::span<const gamestate::DecorationInfo> decorationRows =
	    decorations != nullptr ? std::span(*decorations) : std::span<const gamestate::DecorationInfo> {};
	const std::span<const gamestate::BlockInfo> blockRows =
	    blocks != nullptr ? std::span(*blocks) : std::span<const gamestate::BlockInfo> {};
	return std::make_shared<gamestate::ObjectCatalogue>(gamestate::MakeObjectCatalogue(start, decorationRows, blockRows));
}

TerrainLoader::result_type TerrainLoader::operator()(GameData& gameData, std::string_view sceneNode,
                                                     std::string_view gameObjectName) const
{
	auto& assets = *gameData.assets;
	auto scene = assets.File(sceneNode);
	if (!scene)
	{
		spdlog::error("the scene '{}' does not open: {}", sceneNode, scene.GetError().message);
		return nullptr;
	}
	// Look at each Terrain component of the scene, and keep the one on the GameObject with the name.
	for (const auto& object : (*scene)->GetObjects())
	{
		if (object.classId != static_cast<int32_t>(unityfs::ClassId::Terrain))
		{
			continue;
		}
		auto location = assets.Resolve(sceneNode, unityfs::PPtr {.fileId = 0, .pathId = object.pathId});
		auto data = location ? assets.Read(*location) : Result<std::vector<std::byte>>(location.GetError());
		auto component = data ? terrain::ReadTerrainComponent(*data) : Result<terrain::TerrainComponent>(data.GetError());
		if (!component)
		{
			spdlog::warn("a Terrain of '{}' does not read: {}", sceneNode, component.GetError().message);
			continue;
		}
		auto ownerLocation = assets.Resolve(sceneNode, component->gameObject);
		auto ownerData = ownerLocation ? assets.Read(*ownerLocation) : Result<std::vector<std::byte>>(ownerLocation.GetError());
		auto owner = ownerData ? unityfs::ReadGameObject(*ownerData) : Result<unityfs::GameObject>(ownerData.GetError());
		if (!owner || owner->name != gameObjectName)
		{
			continue;
		}

		const auto position = WorldPosition(assets, sceneNode, *owner);
		auto dataLocation = assets.Resolve(sceneNode, component->terrainData);
		auto terrainBytes = dataLocation ? assets.Read(*dataLocation) : Result<std::vector<std::byte>>(dataLocation.GetError());
		auto terrainData =
		    terrainBytes ? terrain::ReadTerrainData(*terrainBytes) : Result<terrain::TerrainData>(terrainBytes.GetError());
		if (!position || !terrainData)
		{
			spdlog::error("the land '{}' does not read: {}", gameObjectName,
			              terrainData ? "no world position" : terrainData.GetError().message);
			return nullptr;
		}
		auto land = std::make_shared<Terrain>();
		land->name = terrainData->name;
		land->heights = terrain::Heightfield::FromTerrainData(*terrainData, {position->x, position->z}, position->y);
		land->trees = std::move(terrainData->trees);
		land->terrainDataNode = dataLocation->node->path;
		land->terrainDataPathId = dataLocation->object->pathId;
		land->heightScale = terrainData->scale[1];
		land->baseHeight = position->y;
		land->splatMaps = terrainData->alphaTextures;
		// The prefab of each tree prototype is a reference from the file of the TerrainData.
		for (const auto& prototype : terrainData->treePrototypes)
		{
			ObjectRef prefab;
			if (auto found = assets.Resolve(dataLocation->node->path, prototype.prefab); found)
			{
				prefab = {.node = found->node->path, .pathId = found->object->pathId};
			}
			land->treePrefabs.push_back(std::move(prefab));
		}
		spdlog::info("the land '{}' is {} x {} samples at ({}, {}, {}), heights {:.1f} m to {:.1f} m", land->name,
		             land->heights.Resolution(), land->heights.Resolution(), position->x, position->y, position->z,
		             land->heights.MinHeight(), land->heights.MaxHeight());
		return land;
	}
	spdlog::error("the scene '{}' has no Terrain on a GameObject '{}'", sceneNode, gameObjectName);
	return nullptr;
}

entt::id_type IdOf(std::string_view text)
{
	return entt::hashed_string::value(text.data(), text.size());
}

TextureLoader::result_type TextureLoader::operator()(const graphics::MipImage& image) const
{
	// The scene shader lights in linear colour, so the GPU changes colour images from sRGB when it samples them.
	return graphics::MakeGpuTexture(image, image.srgb);
}

entt::id_type TextureId(const graphics::MipImage& image)
{
	return IdOf(std::format("{}#{}x{}{}", image.name, image.width, image.height, image.srgb ? "#srgb" : ""));
}

MeshLoader::result_type MeshLoader::operator()(const mesh::Mesh& source) const
{
	return graphics::MakeGpuMesh(source);
}

MaterialLoader::result_type
MaterialLoader::operator()(const mesh::Material& material, std::span<const graphics::MipImage> images,
                           entt::resource_cache<graphics::GpuTexture, TextureLoader>& textures) const
{
	auto result = std::make_shared<graphics::GpuMaterial>();
	// The material keeps linear colours, as glTF and the scene shader do.
	result->baseColour = {material.baseColour[0], material.baseColour[1], material.baseColour[2], material.baseColour[3]};
	const auto loadImage =
	    [&](const std::optional<mesh::TextureRef>& reference) -> std::shared_ptr<const graphics::GpuTexture> {
		if (!reference || reference->image >= images.size())
		{
			return nullptr;
		}
		const auto& image = images[reference->image];
		const auto id = TextureId(image);
		auto handle = LoadResourceAt(textures, id, image);
		return handle ? handle.handle() : nullptr;
	};
	result->baseTexture = loadImage(material.baseColourTexture);
	result->normalTexture = loadImage(material.normalTexture);
	result->occlusionRoughnessMetallicTexture = loadImage(material.occlusionRoughnessMetallicTexture);
	result->emissiveTexture = loadImage(material.emissiveTexture);
	result->emissive = {material.emissive[0], material.emissive[1], material.emissive[2]};
	result->metallic = material.metallic;
	result->roughness = material.roughness;
	result->blend = material.alphaMode == mesh::AlphaMode::Blend;
	result->plant = material.plant;
	result->water = material.water;
	result->colourAdjust = {material.colourAdjust[0], material.colourAdjust[1], material.colourAdjust[2]};
	result->hidden = material.hidden;
	if (material.baseColourTexture)
	{
		const auto& transform = material.baseColourTexture->transform;
		result->textureTransform = {transform.scale[0], transform.scale[1], transform.offset[0], transform.offset[1]};
	}
	result->alphaCutoff = material.alphaMode == mesh::AlphaMode::Mask ? material.alphaCutoff : 0.0f;
	result->doubleSided = material.doubleSided;
	return result;
}

RenderModelLoader::result_type RenderModelLoader::operator()(const PrefabModel& prefab, RenderCaches caches) const
{
	auto result = std::make_shared<RenderModel>();
	result->hinges = prefab.hinges;
	const auto& model = prefab.model;
	glm::vec3 low(std::numeric_limits<float>::max());
	glm::vec3 high(std::numeric_limits<float>::lowest());

	std::vector<std::shared_ptr<const graphics::GpuMaterial>> materials(model.materials.size());
	const auto materialAt = [&](std::optional<size_t> index) -> std::shared_ptr<const graphics::GpuMaterial> {
		if (!index || *index >= materials.size())
		{
			return nullptr;
		}
		if (!materials[*index])
		{
			auto handle = LoadResourceAt(caches.materials, IdOf(std::format("{}#material{}", prefab.key, *index)),
			                             model.materials[*index], prefab.images, caches.textures);
			materials[*index] = handle ? handle.handle() : nullptr;
		}
		return materials[*index];
	};

	// The model thread put all the meshes of the prefab in one mesh: one buffer, and one draw for each material.
	auto handle = LoadResourceAt(caches.meshes, IdOf(std::format("{}#mesh", prefab.key)), prefab.merged.mesh);
	if (handle)
	{
		const std::shared_ptr<const graphics::GpuMesh> gpuMesh = handle.handle();
		for (uint32_t subMesh = 0; subMesh < gpuMesh->SubMeshes().size(); ++subMesh)
		{
			const auto material = subMesh < prefab.merged.materials.size() ? prefab.merged.materials[subMesh] : std::nullopt;
			result->parts.push_back(
			    {.mesh = gpuMesh, .subMesh = subMesh, .material = materialAt(material), .local = glm::mat4(1.0f)});
		}
		low = gpuMesh->BoundsMin();
		high = gpuMesh->BoundsMax();
	}
	if (result->parts.empty())
	{
		low = high = glm::vec3(0.0f);
	}
	result->boundsMin = low;
	result->boundsMax = high;
	return result;
}

} // namespace moa::resources
