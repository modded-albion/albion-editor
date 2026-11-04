/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <cstring>

#include <chrono>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <moa/terrain/SplatMaterial.h>
#include <moa/unitymesh/UnityMaterial.h>
#include <moa/unitymesh/UnityTexture.h>

#include "Loaders.h"

namespace moa::resources
{

namespace
{
/// The material of the land, in the file of the TerrainData. The land shader of the game makes the land from it.
constexpr std::string_view k_LandMaterialName = "MicroSplat";
/// The largest side of the layer textures on the GPU. The game keeps them at 2048; 1024 keeps a quarter of the memory.
constexpr uint32_t k_LayerTextureSize = 1024;
/// The largest side of the splat maps on the GPU. The game keeps them at 4096 (a texel each 0.25 m).
constexpr uint32_t k_SplatMapSize = 2048;
/// The GameObject of the scene that holds the sea (the ocean renderer of Crest).
constexpr std::string_view k_OceanName = "Ocean";

/// Read the material of the land.
[[nodiscard]] Result<std::pair<std::string, unitymesh::MaterialAsset>> ReadLandMaterial(unityfs::AssetSet& assets,
                                                                                        std::string_view node)
{
	auto location = assets.FindNamed(node, unityfs::ClassId::Material, k_LandMaterialName);
	if (!location)
	{
		return location.GetError();
	}
	auto data = assets.Read(*location);
	if (!data)
	{
		return data.GetError();
	}
	auto material = unitymesh::ReadMaterialAsset(*data);
	if (!material)
	{
		return material.GetError();
	}
	return std::pair {location->node->path, std::move(*material)};
}

/// Read the settings of the layers from the property texture (RGBA floats) of the land material.
[[nodiscard]] Result<std::vector<terrain::SplatLayer>> ReadLayers(unityfs::AssetSet& assets, std::string_view node,
                                                                  const unitymesh::MaterialAsset& material, size_t count)
{
	const auto* property = material.Texture("_PerTexProps");
	if (property == nullptr)
	{
		return MakeError("the land material has no layer properties");
	}
	auto texture = unitymesh::LoadTextureMips(assets, node, property->texture, 0);
	if (!texture)
	{
		return texture.GetError();
	}
	if (texture->format != static_cast<int32_t>(unitymesh::TextureFormat::RGBAFloat))
	{
		return MakeError("the layer properties have the format {}, not RGBA floats", texture->format);
	}
	std::vector<float> pixels(static_cast<size_t>(texture->width) * texture->height * 4);
	if (texture->bytes.size() < pixels.size() * sizeof(float))
	{
		return MakeError("the layer properties have {} bytes, which is too few", texture->bytes.size());
	}
	std::memcpy(pixels.data(), texture->bytes.data(), pixels.size() * sizeof(float));
	auto layers = terrain::ReadSplatLayers(pixels, texture->width, texture->height, count);
	if (!layers)
	{
		return layers.GetError();
	}
	// The material can scale the texture coordinates of all the layers.
	const auto scale = material.Colour("_UVScale").value_or(std::array {1.0f, 1.0f, 0.0f, 0.0f});
	for (auto& layer : *layers)
	{
		layer.uvScale = {layer.uvScale[0] * scale[0], layer.uvScale[1] * scale[1]};
	}
	return layers;
}
/// Return the height of the sea: the GameObject of the ocean of the scene (the sea of Crest is at its height).
[[nodiscard]] std::optional<float> FindSeaLevel(unityfs::AssetSet& assets, std::string_view sceneNode)
{
	auto scene = assets.File(sceneNode);
	if (!scene)
	{
		return std::nullopt;
	}
	for (const auto& object : (*scene)->GetObjects())
	{
		if (object.classId != static_cast<int32_t>(unityfs::ClassId::GameObject))
		{
			continue;
		}
		auto location = assets.Resolve(sceneNode, unityfs::PPtr {.fileId = 0, .pathId = object.pathId});
		auto data = location ? assets.Read(*location) : Result<std::vector<std::byte>>(location.GetError());
		auto gameObject = data ? unityfs::ReadGameObject(*data) : Result<unityfs::GameObject>(data.GetError());
		if (gameObject && gameObject->name == k_OceanName)
		{
			if (const auto position = WorldPosition(assets, sceneNode, *gameObject); position)
			{
				return position->y;
			}
		}
	}
	return std::nullopt;
}
} // namespace

LandMaterialLoader::result_type LandMaterialLoader::operator()(GameData& gameData, const Terrain& land) const
{
	const auto start = std::chrono::steady_clock::now();
	auto& assets = *gameData.assets;
	auto material = ReadLandMaterial(assets, land.terrainDataNode);
	if (!material)
	{
		spdlog::error("the land material '{}' does not read: {}", k_LandMaterialName, material.GetError().message);
		return nullptr;
	}
	const auto& [node, asset] = *material;
	const auto* colours = asset.Texture("_Diffuse");
	const auto* normals = asset.Texture("_NormalSAO");
	if (colours == nullptr || normals == nullptr)
	{
		spdlog::error("the land material has no layer textures");
		return nullptr;
	}

	graphics::LandMaterialSource source;
	auto colourMips = unitymesh::LoadTextureArrayMips(assets, node, colours->texture, k_LayerTextureSize);
	auto normalMips = unitymesh::LoadTextureArrayMips(assets, node, normals->texture, k_LayerTextureSize);
	if (!colourMips || !normalMips)
	{
		spdlog::error("the layer textures of the land do not read: {}",
		              (colourMips ? normalMips.GetError() : colourMips.GetError()).message);
		return nullptr;
	}
	source.colours = std::move(*colourMips);
	source.normals = std::move(*normalMips);
	const auto layerCount = std::min<size_t>(source.colours.layers, graphics::k_MaxLandLayers);
	auto layers = ReadLayers(assets, node, asset, layerCount);
	if (!layers)
	{
		spdlog::warn("the layer settings of the land do not read ({}); the layers use neutral settings",
		             layers.GetError().message);
		layers = std::vector<terrain::SplatLayer>(layerCount);
	}
	source.layers = std::move(*layers);
	source.blendContrast = asset.Float("_Contrast").value_or(source.blendContrast);

	for (const auto& splatMap : land.splatMaps)
	{
		auto mips = unitymesh::LoadTextureMips(assets, land.terrainDataNode, splatMap, k_SplatMapSize);
		if (!mips)
		{
			spdlog::error("a splat map of the land does not read: {}", mips.GetError().message);
			return nullptr;
		}
		mips->srgb = false; // The channels are weights, not colours.
		source.splatMaps.push_back(std::move(*mips));
	}

	auto gpu = graphics::MakeLandMaterial(source);
	if (!gpu)
	{
		spdlog::error("the GPU cannot hold the land material");
		return nullptr;
	}
	gpu->seaLevel = FindSeaLevel(assets, k_SceneFile);
	const auto time = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
	spdlog::info(
	    "the land material: {} layers of {}x{}, {} splat maps of {}x{}, {:.1f} MB on the GPU, sea {}, read in {:.2f} s",
	    layerCount, source.colours.width, source.colours.height, source.splatMaps.size(),
	    source.splatMaps.empty() ? 0 : source.splatMaps[0].width, source.splatMaps.empty() ? 0 : source.splatMaps[0].height,
	    static_cast<double>(gpu->gpuBytes) / 1.0e6,
	    gpu->seaLevel ? std::format("{:.1f} m", *gpu->seaLevel) : std::string("none"), time);
	return std::make_shared<graphics::LandMaterial>(std::move(*gpu));
}

} // namespace moa::resources
