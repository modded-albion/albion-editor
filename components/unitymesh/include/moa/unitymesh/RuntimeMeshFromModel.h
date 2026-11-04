/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <array>
#include <string>
#include <vector>

#include <moa/common/Result.h>
#include <moa/mesh/Model.h>
#include <moa/unitymesh/RuntimeMesh.h>

namespace moa::unitymesh
{

/// The point of the model that goes to the origin of the runtime mesh.
enum class RuntimePivot : uint8_t
{
	BottomCentre, ///< The centre of the bounds in X and Z, and the lowest Y.
	Centre,       ///< The centre of the bounds.
	Origin,       ///< The origin of the model does not move.
	Explicit,     ///< `RuntimeMeshOptions::pivotPoint`, in the space of the model before the scale.
};

/// The up axis of the source model, in the space of the game after the glTF reader. The game is Y up.
enum class RuntimeUpAxis : uint8_t
{
	Y, ///< No change.
	Z, ///< The function turns the model -90 degrees about X, so that +Z goes to +Y.
};

struct RuntimeMeshOptions
{
	float scale = 1.0f;
	RuntimePivot pivot = RuntimePivot::BottomCentre;
	std::array<float, 3> pivotPoint {0.0f, 0.0f, 0.0f};
	/// Leave out the nodes with a lower level of detail ("_LOD1", "_LOD2" and so on) and their children.
	bool skipLowerDetail = true;
	RuntimeUpAxis up = RuntimeUpAxis::Y;
};

/// Make one runtime mesh from all the mesh instances of a model.
///
/// - The function applies the transform of each node and its parents to the vertices. A node transform with a
///   negative determinant (a mirror) also changes the order of the triangles.
/// - The sub-meshes of the result have one material each. Sub-meshes of the source with the same material become one.
///   The order is the order of the first use of each material.
/// - The function turns a Z-up model to Y up (`RuntimeMeshOptions::up`) before all the other steps.
/// - The function moves the pivot to the origin, then applies the scale: `(vertex - pivot) * scale`.
/// - Vertices without normals get the area-weighted normal of their triangles. Vertices without tangents get
///   tangents from uv0 (the sum of the triangle tangents, made orthogonal to the normal). The w of a tangent is the
///   sign of the bitangent, as Unity keeps it: bitangent = cross(normal, tangent.xyz) * w.
/// - The result has 16-bit indices up to `k_MaxIndex16Vertices` vertices, else 32-bit indices.
///
/// The model must be in the space of the game, as `gltf::ReadModelGlb` gives it.
[[nodiscard]] Result<RuntimeMesh> MakeRuntimeMesh(const mesh::Model& model, const RuntimeMeshOptions& options = {});

/// Return the size of the bounds of a runtime mesh: two times the extents.
[[nodiscard]] std::array<float, 3> BoundsSize(const RuntimeMesh& mesh);

/// The side of the bounds that a size rule measures.
enum class SizeAxis : uint8_t
{
	Longest, ///< The longest side.
	X,
	Y, ///< The height.
	Z,
};

/// Return the scale that makes the side `axis` of a model with the bounds size `size` equal to `metres`. Return an
/// error if the target is not more than 0, or if that side of the model has no length.
[[nodiscard]] Result<float> ScaleForSize(const std::array<float, 3>& size, SizeAxis axis, float metres);

/// The textures and values of one material, for a material that the mod loader makes at run time.
///
/// The images are PNG bytes for `ImageConversion.LoadImage`. An empty array tells that the material has no such
/// texture. The first row of each image is the top row, as in the glTF file.
struct RuntimeMaterial
{
	std::string name;
	/// The base colour factor of glTF: linear RGBA.
	std::array<float, 4> baseColour {1.0f, 1.0f, 1.0f, 1.0f};
	float metallic = 0.0f;
	float smoothness = 0.0f; ///< 1 - the roughness of glTF.
	std::array<float, 3> emissive {0.0f, 0.0f, 0.0f};
	mesh::AlphaMode alphaMode = mesh::AlphaMode::Opaque;
	float alphaCutoff = 0.5f;
	bool doubleSided = false;
	std::vector<std::byte> baseColourPng; ///< sRGB.
	mesh::TextureTransform baseColourTransform;
	std::vector<std::byte> normalPng; ///< Linear. A tangent-space normal map with Y up, A = 255.
	/// Linear. The mask of the HDRP Lit shader: R metallic, G occlusion, B 0 (no detail), A smoothness. The pixels
	/// include the metallic and roughness factors.
	std::vector<std::byte> maskPng;
};

/// Make the textures and values of each material of a model, in the order of `model.materials`.
[[nodiscard]] Result<std::vector<RuntimeMaterial>> MakeRuntimeMaterials(const mesh::Model& model);

/// Make the mask image of the HDRP Lit shader from an image with occlusion in R, roughness in G and metallic in B.
[[nodiscard]] mesh::Image MakeMaskImage(const mesh::Image& occlusionRoughnessMetallic, float metallic, float roughness);

} // namespace moa::unitymesh
