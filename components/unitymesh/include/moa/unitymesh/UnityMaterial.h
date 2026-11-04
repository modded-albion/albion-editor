/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <array>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <moa/common/Result.h>
#include <moa/unityfs/SerializedFile.h>

namespace moa::unitymesh
{

/// A texture property of a material: the texture and the scale and offset of the texture coordinates.
struct TextureProperty
{
	std::string name;
	unityfs::PPtr texture;
	std::array<float, 2> scale {1.0f, 1.0f};
	std::array<float, 2> offset {0.0f, 0.0f};
};

/// A Unity 6000.5 Material object, as the game stores it.
struct MaterialAsset
{
	std::string name;
	unityfs::PPtr shader;
	std::vector<std::string> keywords;
	int32_t renderQueue = -1;
	std::vector<std::pair<std::string, std::string>> tags;
	std::vector<TextureProperty> textures;
	std::vector<std::pair<std::string, int32_t>> ints;
	std::vector<std::pair<std::string, float>> floats;
	std::vector<std::pair<std::string, std::array<float, 4>>> colours;

	/// Return the texture property with this name that points to a texture, or null.
	[[nodiscard]] const TextureProperty* Texture(std::string_view property) const;
	[[nodiscard]] std::optional<float> Float(std::string_view property) const;
	[[nodiscard]] std::optional<std::array<float, 4>> Colour(std::string_view property) const;
	[[nodiscard]] bool HasKeyword(std::string_view keyword) const;
};

/// Read a Material object. The layout must use all the bytes of the object.
[[nodiscard]] Result<MaterialAsset> ReadMaterialAsset(std::span<const std::byte> data);

/// A MeshFilter: the link from a GameObject to its mesh.
struct MeshFilterAsset
{
	unityfs::PPtr gameObject;
	unityfs::PPtr mesh;
};

[[nodiscard]] Result<MeshFilterAsset> ReadMeshFilter(std::span<const std::byte> data);

/// A MeshRenderer or a SkinnedMeshRenderer. Material i draws sub-mesh i of the mesh. With static batching, the mesh is a
/// combined mesh of the scene, and the renderer draws `staticBatchCount` sub-meshes from `staticBatchFirst`.
struct RendererAsset
{
	unityfs::PPtr gameObject;
	bool enabled = true;
	std::vector<unityfs::PPtr> materials;
	uint16_t staticBatchFirst = 0;
	uint16_t staticBatchCount = 0;
	bool skinned = false;
	unityfs::PPtr skinnedMesh; ///< Only for a SkinnedMeshRenderer, which holds its mesh.
	size_t boneCount = 0;
};

/// Read a renderer of class 23 (MeshRenderer) or 137 (SkinnedMeshRenderer).
[[nodiscard]] Result<RendererAsset> ReadRenderer(int32_t classId, std::span<const std::byte> data);

} // namespace moa::unitymesh
