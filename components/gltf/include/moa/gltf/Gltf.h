/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>

#include <filesystem>
#include <map>
#include <span>
#include <string>
#include <vector>

#include <moa/common/Result.h>
#include <moa/mesh/Mesh.h>
#include <moa/mesh/Model.h>

namespace moa::gltf
{

// The game uses a left-handed space and glTF a right-handed space, both with Y up. The writer and the reader change
// the space at the border, so that a mesh that goes out and comes back is the same:
// - Negate the X of positions, normals and tangents (a mirror on the YZ plane).
// - Negate the w of tangents, because a mirror changes the sign of the cross product.
// - Change the order of each triangle (a, b, c) to (a, c, b), because a mirror changes the winding.
// - Change each texture coordinate v to 1 - v, because the origin of glTF is at the top left.

// Node transforms change in the same way: negate the X of a translation, and the Y and Z of a rotation quaternion.
//
// Materials use the metallic-roughness model of glTF. A texture with a scale or an offset uses the extension
// KHR_texture_transform. Images are PNG files: inside the GLB file, or next to a ".gltf" file.

/// Make a glTF asset from a model (meshes, materials, images and a node tree), and write it as GLB bytes.
[[nodiscard]] Result<std::vector<std::byte>> WriteModelGlb(const mesh::Model& model);

/// Write a model to a ".glb" file, or to a ".gltf" file with a ".bin" file and one PNG file for each image next to it.
[[nodiscard]] Result<void> WriteModelFile(const mesh::Model& model, const std::filesystem::path& path);

/// Read all the meshes, materials, images and nodes of GLB bytes. The images are decoded to RGBA8.
[[nodiscard]] Result<mesh::Model> ReadModelGlb(std::span<const std::byte> data);

/// Read all the meshes, materials, images and nodes of a ".glb" or ".gltf" file.
[[nodiscard]] Result<mesh::Model> ReadModelFile(const std::filesystem::path& path);

/// Read the text values of the "asset" object of GLB bytes: "copyright", "generator", "version", and each text value
/// in "asset.extras" as "extras.<key>" (Sketchfab writes the author, the licence, the source and the title there).
/// Return an error if the bytes are not a GLB file with a JSON chunk.
[[nodiscard]] Result<std::map<std::string, std::string>> ReadGlbAssetInfo(std::span<const std::byte> data);

/// Encode an image as PNG bytes.
[[nodiscard]] Result<std::vector<std::byte>> EncodePng(const mesh::Image& image);

/// Make a glTF asset from the mesh, and write it as GLB bytes.
[[nodiscard]] Result<std::vector<std::byte>> WriteGlb(const mesh::Mesh& mesh);

/// Write the mesh to a file. A ".glb" path gives one binary file; a ".gltf" path gives the JSON file and a ".bin"
/// file next to it.
[[nodiscard]] Result<void> WriteFile(const mesh::Mesh& mesh, const std::filesystem::path& path);

/// Read the first mesh of GLB bytes.
[[nodiscard]] Result<mesh::Mesh> ReadGlb(std::span<const std::byte> data);

/// Read the first mesh of a ".glb" or ".gltf" file.
[[nodiscard]] Result<mesh::Mesh> ReadFile(const std::filesystem::path& path);

} // namespace moa::gltf
