/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <array>
#include <optional>
#include <string>
#include <vector>

#include "Mesh.h"

namespace moa::mesh
{

/// An image with 8-bit RGBA pixels. The first row is the top row of the image.
struct Image
{
	std::string name;
	uint32_t width = 0;
	uint32_t height = 0;
	std::vector<uint8_t> pixels; ///< width * height * 4 bytes.
};

/// The scale and the offset of texture coordinates, as Unity keeps them for each texture of a material.
struct TextureTransform
{
	std::array<float, 2> scale {1.0f, 1.0f};
	std::array<float, 2> offset {0.0f, 0.0f};

	[[nodiscard]] bool IsIdentity() const { return scale == std::array {1.0f, 1.0f} && offset == std::array {0.0f, 0.0f}; }
};

/// A reference from a material to an image of the model.
struct TextureRef
{
	size_t image = 0;
	TextureTransform transform;
};

enum class AlphaMode : uint8_t
{
	Opaque,
	Mask,
	Blend,
};

/// A material in the metallic-roughness model of glTF. The Unity reader maps the shader properties of the game to it.
struct Material
{
	std::string name;
	std::array<float, 4> baseColour {1.0f, 1.0f, 1.0f, 1.0f};
	std::optional<TextureRef> baseColourTexture;
	float metallic = 0.0f;
	float roughness = 1.0f;
	/// Occlusion in R, roughness in G and metallic in B, as glTF reads them.
	std::optional<TextureRef> occlusionRoughnessMetallicTexture;
	std::optional<TextureRef> normalTexture;
	std::array<float, 3> emissive {0.0f, 0.0f, 0.0f};
	std::optional<TextureRef> emissiveTexture;
	AlphaMode alphaMode = AlphaMode::Opaque;
	float alphaCutoff = 0.5f;
	bool doubleSided = false;
	/// The changes of the base colour that the common shader of the game makes: brightness (a factor), contrast
	/// and saturation (1 changes nothing).
	std::array<float, 3> colourAdjust {1.0f, 1.0f, 1.0f};
	/// A water surface: it moves with the time.
	bool water = false;
	/// Plants that grow over a model (ivy). The game shows them by the state of the object.
	bool plant = false;
	/// Helper geometry that the game does not show (for example the blockers of building places).
	bool hidden = false;
};

/// A mesh on a node, with the material of each sub-mesh. A missing material index gives the default material.
struct MeshInstance
{
	size_t mesh = 0;
	std::vector<std::optional<size_t>> materials;
};

/// A node of the model in the space of the game (left-handed, Y up).
struct Node
{
	std::string name;
	std::array<float, 3> translation {0.0f, 0.0f, 0.0f};
	std::array<float, 4> rotation {0.0f, 0.0f, 0.0f, 1.0f}; ///< x, y, z, w
	std::array<float, 3> scale {1.0f, 1.0f, 1.0f};
	std::optional<MeshInstance> mesh;
	std::vector<size_t> children;
};

/// Meshes, materials and images in a node tree. The nodes in `roots` have no parent.
struct Model
{
	std::vector<Mesh> meshes;
	std::vector<Material> materials;
	std::vector<Image> images;
	std::vector<Node> nodes;
	std::vector<size_t> roots;
};

} // namespace moa::mesh
