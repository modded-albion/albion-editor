/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <memory>
#include <optional>
#include <span>
#include <vector>

#include <glm/vec4.hpp>
#include <moa/terrain/SplatMaterial.h>
#include <moa/unitymesh/UnityTexture.h>

#include "ModelGpu.h"

namespace moa::graphics
{

/// The most layers that the land shader blends: four splat maps of four weights.
constexpr size_t k_MaxLandLayers = 16;
/// The vectors of settings that the land shader gets for each layer (see `PackLayerValues`).
constexpr size_t k_LandLayerValues = 3;

/// The data of the land material on the CPU, as the game keeps it.
struct LandMaterialSource
{
	unitymesh::TextureMips colours; ///< A slice for each layer: the colour in RGB and the height in A.
	unitymesh::TextureMips normals; ///< A slice for each layer: smoothness in R, normal Y in G, occlusion in B, X in A.
	std::vector<unitymesh::TextureMips> splatMaps; ///< The weights of four layers in each, in RGBA.
	std::vector<terrain::SplatLayer> layers;
	float blendContrast = 0.4f; ///< The part of the highest point in which layers blend by height.
};

/// The land material on the GPU: the layer textures, the splat maps and the settings of each layer.
struct LandMaterial
{
	std::shared_ptr<const GpuTexture> colours;
	std::shared_ptr<const GpuTexture> normals;
	std::vector<std::shared_ptr<const GpuTexture>> splatMaps;
	std::vector<glm::vec4> layerValues; ///< `k_LandLayerValues` vectors for each of `k_MaxLandLayers` layers.
	float blendContrast = 0.4f;
	size_t gpuBytes = 0;           ///< The GPU memory of the textures.
	std::optional<float> seaLevel; ///< The height of the sea around the land, when the scene has one.
};

/// Put the settings of the layers in the vectors of the land shader, for each layer:
/// - the UV scale in xy and the UV offset in zw;
/// - the tint in xyz and the brightness in w;
/// - the normal strength, the smoothness, the occlusion strength and the contrast.
/// Layers after the last get neutral values.
[[nodiscard]] std::vector<glm::vec4> PackLayerValues(std::span<const terrain::SplatLayer> layers);

/// Put a texture or a texture array, with its mip levels, on the GPU. A compressed format that the GPU cannot sample
/// is decoded to RGBA8. Return null when the GPU cannot hold it. `gpuBytes` gets the GPU memory of the texture.
[[nodiscard]] std::shared_ptr<GpuTexture> MakeGpuTexture(const unitymesh::TextureMips& mips, size_t* gpuBytes = nullptr);

/// Put the land material on the GPU. Return an empty value when the GPU cannot hold a part of it.
[[nodiscard]] std::optional<LandMaterial> MakeLandMaterial(const LandMaterialSource& source);

} // namespace moa::graphics
