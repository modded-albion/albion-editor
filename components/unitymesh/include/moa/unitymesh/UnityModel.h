/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <moa/common/Result.h>
#include <moa/mesh/Model.h>

#include "UnityMaterial.h"

namespace moa::unityfs
{
class AssetSet;
}

namespace moa::unitymesh
{

/// The jobs of the textures of a material. Each job can need its own image.
enum class TextureRole : uint8_t
{
	BaseColour,
	Normal,
	Mask,
	Emissive,
	AlphaMask,      ///< A cut-out only: the image becomes white, with an alpha of 0 or 1.
	SpeedTreeExtra, ///< The extra texture of SpeedTree: smoothness, metallic and occlusion.
};

/// Return the image index of a texture property for a job, or an empty value if the texture does not load.
using TextureLoader = std::function<std::optional<size_t>(const TextureProperty& property, TextureRole role)>;

/// Map the properties of a game material to the metallic-roughness model of glTF:
/// - base colour: `_BaseMap` or `_MainTex`, factor `_BaseColor` or `_Color` (sRGB values, which become linear);
/// - normal map: `_BumpMap` or `_NormalMap`;
/// - mask map (`_MaskMap`, HDRP channels): occlusion, roughness and metallic; without it, `_Metallic` and
///   `_Smoothness` or `_Glossiness`;
/// - emission: `_EmisiveMap` (the spelling of the game), `_EmissionMap`, factor `_EmissionColor`;
/// - alpha: a clip property gives the mask mode with `_Cutoff`; a transparent surface gives the blend mode;
/// - double-sided: a cull mode of 0 or the double-sided flag.
/// Some shaders of the game need their own rules:
/// - the common shader of the game (it has `_AlbedoToIntensity`) does not use `_BaseColor`, and its emission colour is
///   `_EmisivColor`; a transparent surface of it blends by the alpha of `_BaseColor`, and is hidden with almost none;
/// - a material with no shader is hidden;
/// - SpeedTree (`_ExtraTex`): smoothness, metallic and occlusion come from the extra texture;
/// - the ivy shader (`_PlantControl`): the leaf colour, cut out by the alpha of the control texture, on both sides;
/// - water (`_DeepWater`, or a `_FlowMapTime` texture of a waterfall): the deep water colour, smooth and partly
///   transparent, marked as water;
/// - the common shader changes its base colour by `_Brightness`, `_Contrast` and `_Saturation`.
[[nodiscard]] mesh::Material MapMaterial(const MaterialAsset& asset, const TextureLoader& loadTexture);

struct ModelOptions
{
	uint32_t maxTextureSize = 2048; ///< The largest side of an exported image; 0 for no limit.
	bool withChildren = false;      ///< Also export the children of the GameObject, with their transforms.
	/// Leave out the children that are not active, and the levels of detail after the first (names that end in
	/// "_LOD1", "_LOD2" and so on). The game shows only these parts, so a viewer needs only them.
	bool shownPartsOnly = false;
};

/// Return true if a GameObject name is a level of detail after the first, for example "Oak_LOD1".
[[nodiscard]] bool IsLowerDetailName(std::string_view name);

/// Find each GameObject that has no parent in a serialized file, by name. The first object with a name wins.
[[nodiscard]] Result<std::unordered_map<std::string, int64_t>> IndexRootGameObjects(unityfs::AssetSet& assets,
                                                                                    std::string_view nodePath);

/// Find each GameObject of a serialized file by name, also the children of prefabs. When two GameObjects have the same
/// name, a GameObject with a LODGroup wins over one with a renderer, which wins over one with neither; then the first
/// wins.
[[nodiscard]] Result<std::unordered_map<std::string, int64_t>> IndexAllGameObjects(unityfs::AssetSet& assets,
                                                                                   std::string_view nodePath);

/// Find a GameObject by its name in a serialized file. Return its path identifier.
[[nodiscard]] Result<int64_t> FindGameObject(unityfs::AssetSet& assets, std::string_view nodePath, std::string_view name);

/// Make a model from a GameObject: its mesh (MeshFilter or SkinnedMeshRenderer), the materials of its renderer with
/// their textures, and with `withChildren` its children. The root node has no transform, so the object stands at the
/// origin. Skinned meshes are in their bind pose.
/// Parts that do not load (a texture, a material) do not stop the export: their messages go to `warnings`.
[[nodiscard]] Result<mesh::Model> BuildModel(unityfs::AssetSet& assets, std::string_view nodePath, int64_t gameObject,
                                             const ModelOptions& options, std::vector<std::string>* warnings = nullptr);

/// Keep only `count` sub-meshes from `first`, and only the vertices that they use. Static batching keeps the meshes of
/// many objects in one combined mesh; this takes out the part of one object.
[[nodiscard]] mesh::Mesh ExtractSubMeshes(const mesh::Mesh& source, size_t first, size_t count);

} // namespace moa::unitymesh
