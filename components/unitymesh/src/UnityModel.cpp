/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/unitymesh/UnityModel.h"

#include <cmath>

#include <algorithm>
#include <array>
#include <format>
#include <map>
#include <set>
#include <tuple>
#include <unordered_map>

// The matrix decomposition of glm is in its experimental extensions.
#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtx/matrix_decompose.hpp>
#include <moa/mesh/Colour.h>
#include <moa/unityfs/AssetSet.h>
#include <moa/unityfs/Objects.h>

#include "moa/unitymesh/BuiltinMesh.h"
#include "moa/unitymesh/UnityMesh.h"
#include "moa/unitymesh/UnityTexture.h"

namespace moa::unitymesh
{

namespace
{
constexpr int32_t k_GameObject = 1;
constexpr int32_t k_Transform = 4;
constexpr int32_t k_MeshRenderer = 23;
constexpr int32_t k_MeshFilter = 33;
constexpr int32_t k_SkinnedMeshRenderer = 137;
constexpr int32_t k_LodGroup = 205;
constexpr size_t k_MaxNodes = 20'000;
/// The opacity of water surfaces. The game makes deep water less clear; a mesh of water has no depth here.
constexpr float k_WaterAlpha = 0.8f;
/// The colour of the water of a waterfall, whose shader keeps no colour of deep water.
constexpr std::array<float, 4> k_FallsColour {0.55f, 0.62f, 0.62f, 1.0f};
/// A transparent surface with less alpha than this is helper geometry.
constexpr float k_HiddenAlpha = 0.1f;
/// The alpha in the control texture of the ivy above which a pixel is a leaf.
constexpr uint8_t k_PlantLeafAlpha = 24;

[[nodiscard]] const TextureProperty* FirstTexture(const MaterialAsset& asset, std::initializer_list<std::string_view> names)
{
	for (const auto name : names)
	{
		if (const auto* property = asset.Texture(name); property != nullptr)
		{
			return property;
		}
	}
	return nullptr;
}

[[nodiscard]] std::optional<float> FirstFloat(const MaterialAsset& asset, std::initializer_list<std::string_view> names)
{
	for (const auto name : names)
	{
		if (auto value = asset.Float(name))
		{
			return value;
		}
	}
	return std::nullopt;
}

[[nodiscard]] std::optional<std::array<float, 4>> FirstColour(const MaterialAsset& asset,
                                                              std::initializer_list<std::string_view> names)
{
	for (const auto name : names)
	{
		if (auto value = asset.Colour(name))
		{
			return value;
		}
	}
	return std::nullopt;
}

[[nodiscard]] std::optional<mesh::TextureRef> MakeReference(const TextureProperty* property, TextureRole role,
                                                            const TextureLoader& loadTexture)
{
	if (property == nullptr)
	{
		return std::nullopt;
	}
	auto image = loadTexture(*property, role);
	if (!image)
	{
		return std::nullopt;
	}
	return mesh::TextureRef {.image = *image,
	                         .transform = mesh::TextureTransform {.scale = property->scale, .offset = property->offset}};
}

[[nodiscard]] glm::mat4 ToMatrix(const unityfs::Transform& transform)
{
	const glm::quat rotation(transform.rotation[3], transform.rotation[0], transform.rotation[1], transform.rotation[2]);
	return glm::translate(glm::mat4(1.0f), {transform.position[0], transform.position[1], transform.position[2]}) *
	       glm::mat4_cast(rotation) * glm::scale(glm::mat4(1.0f), {transform.scale[0], transform.scale[1], transform.scale[2]});
}

/// Read objects of a GameObject tree, and keep the meshes, materials and images that the model already has.
class ModelBuilder
{
public:
	ModelBuilder(unityfs::AssetSet& assets, const ModelOptions& options)
	    : _assets(assets)
	    , _options(options)
	{
	}

	Result<mesh::Model> Build(std::string_view nodePath, int64_t gameObject)
	{
		auto root = AddNode(std::string(nodePath), unityfs::PPtr {.fileId = 0, .pathId = gameObject}, true);
		if (!root)
		{
			return root.GetError();
		}
		_model.roots.push_back(*root);
		if (_model.meshes.empty())
		{
			if (!_options.withChildren)
			{
				// A prefab often keeps its mesh on a child GameObject. Tell the user how to include the children.
				return MakeError("the GameObject {} has no mesh that the reader can export; its children were not read "
				                 "(use --with-children)",
				                 gameObject);
			}
			return MakeError("the GameObject {} and its children have no mesh that the reader can export", gameObject);
		}
		return std::move(_model);
	}

	std::vector<std::string> warnings;

private:
	struct Location
	{
		std::string node;
		int64_t pathId = 0;
		int32_t classId = 0;
		std::vector<std::byte> data;
	};

	Result<Location> ReadAt(const std::string& fromNode, const unityfs::PPtr& pointer)
	{
		auto location = _assets.Resolve(fromNode, pointer);
		if (!location)
		{
			return location.GetError();
		}
		auto data = _assets.Read(*location);
		if (!data)
		{
			return data.GetError();
		}
		return Location {.node = location->node->path,
		                 .pathId = location->object->pathId,
		                 .classId = location->object->classId,
		                 .data = std::move(*data)};
	}

	/// The world matrix of a Transform: the product of the local matrices of the Transform and its parents.
	Result<glm::mat4> WorldMatrix(const std::string& node, const unityfs::Transform& transform)
	{
		glm::mat4 world = ToMatrix(transform);
		std::string parentNode = node;
		auto parent = transform.parent;
		for (size_t depth = 0; !parent.IsNull() && depth < 256; ++depth)
		{
			auto location = ReadAt(parentNode, parent);
			if (!location)
			{
				return location.GetError();
			}
			auto parentTransform = unityfs::ReadTransform(location->data);
			if (!parentTransform)
			{
				return parentTransform.GetError();
			}
			world = ToMatrix(*parentTransform) * world;
			parentNode = location->node;
			parent = parentTransform->parent;
		}
		return world;
	}

	Result<size_t> AddNode(const std::string& fromNode, const unityfs::PPtr& pointer, bool isRoot)
	{
		if (_model.nodes.size() >= k_MaxNodes)
		{
			return MakeError("the GameObject tree has more than {} nodes", k_MaxNodes);
		}
		auto location = ReadAt(fromNode, pointer);
		if (!location)
		{
			return location.GetError();
		}
		if (location->classId != k_GameObject)
		{
			return MakeError("the object {} is class {}, not a GameObject", pointer.pathId, location->classId);
		}
		auto gameObject = unityfs::ReadGameObject(location->data);
		if (!gameObject)
		{
			return gameObject.GetError();
		}

		const auto index = _model.nodes.size();
		_model.nodes.emplace_back().name = gameObject->name;
		const std::string node = location->node;
		if (!isRoot && _options.shownPartsOnly && (!gameObject->active || IsLowerDetailName(gameObject->name)))
		{
			// The game does not show this part. Keep an empty node, so that the tree keeps its form.
			return index;
		}

		std::optional<unityfs::Transform> transform;
		std::optional<MeshFilterAsset> filter;
		std::optional<RendererAsset> renderer;
		for (const auto& component : gameObject->components)
		{
			auto part = ReadAt(node, component);
			if (!part)
			{
				warnings.push_back(
				    std::format("'{}': a component does not load: {}", gameObject->name, part.GetError().message));
				continue;
			}
			if (part->classId == k_Transform)
			{
				if (auto read = unityfs::ReadTransform(part->data); read)
				{
					transform = std::move(*read);
				}
			}
			else if (part->classId == k_MeshFilter)
			{
				if (auto read = ReadMeshFilter(part->data); read)
				{
					filter = *read;
				}
			}
			else if (part->classId == k_MeshRenderer || part->classId == k_SkinnedMeshRenderer)
			{
				if (auto read = ReadRenderer(part->classId, part->data); read)
				{
					renderer = std::move(*read);
				}
				else
				{
					warnings.push_back(std::format("'{}': {}", gameObject->name, read.GetError().message));
				}
			}
		}

		if (transform && !isRoot)
		{
			auto& out = _model.nodes[index];
			out.translation = transform->position;
			out.rotation = transform->rotation;
			out.scale = transform->scale;
		}

		if (renderer && renderer->enabled)
		{
			const auto meshPointer = renderer->skinned ? renderer->skinnedMesh : (filter ? filter->mesh : unityfs::PPtr {});
			if (!meshPointer.IsNull())
			{
				if (auto added = AddMeshToNode(node, index, meshPointer, *renderer, transform); !added)
				{
					warnings.push_back(std::format("'{}': {}", gameObject->name, added.GetError().message));
				}
			}
		}

		if (_options.withChildren && transform)
		{
			for (const auto& child : transform->children)
			{
				auto childTransform = ReadAt(node, child);
				if (!childTransform)
				{
					continue;
				}
				auto read = unityfs::ReadTransform(childTransform->data);
				if (!read)
				{
					continue;
				}
				auto childNode = AddNode(childTransform->node, read->gameObject, false);
				if (!childNode)
				{
					warnings.push_back(childNode.GetError().message);
					continue;
				}
				_model.nodes[index].children.push_back(*childNode);
			}
		}
		return index;
	}

	/// Return the built-in mesh that a mesh PPtr points to, or an empty value for a mesh of the game data.
	std::optional<BuiltinMesh> BuiltinMeshAt(const std::string& node, const unityfs::PPtr& pointer)
	{
		if (pointer.fileId <= 0)
		{
			return std::nullopt;
		}
		auto file = _assets.File(node);
		if (!file)
		{
			return std::nullopt;
		}
		const auto externals = (*file)->GetExternals();
		if (static_cast<size_t>(pointer.fileId) > externals.size() ||
		    externals[static_cast<size_t>(pointer.fileId - 1)].path != k_BuiltinResourcesPath)
		{
			return std::nullopt;
		}
		return FindBuiltinMesh(pointer.pathId);
	}

	Result<void> AddMeshToNode(const std::string& node, size_t nodeIndex, const unityfs::PPtr& meshPointer,
	                           const RendererAsset& renderer, const std::optional<unityfs::Transform>& transform)
	{
		const bool batched = renderer.staticBatchCount > 0;
		const auto builtin = BuiltinMeshAt(node, meshPointer);
		std::string meshNode(k_BuiltinResourcesPath);
		if (!builtin)
		{
			auto meshLocation = _assets.Resolve(node, meshPointer);
			if (!meshLocation)
			{
				return meshLocation.GetError();
			}
			meshNode = meshLocation->node->path;
		}
		const auto key = std::make_tuple(meshNode, meshPointer.pathId, batched ? renderer.staticBatchFirst : uint16_t {0},
		                                 renderer.staticBatchCount);
		auto found = _meshes.find(key);
		if (found == _meshes.end())
		{
			auto loaded =
			    builtin ? Result<mesh::Mesh>(MakeBuiltinMesh(*builtin)) : LoadMesh(_assets, meshNode, meshPointer.pathId);
			if (!loaded)
			{
				return loaded.GetError();
			}
			if (batched)
			{
				*loaded = ExtractSubMeshes(*loaded, renderer.staticBatchFirst, renderer.staticBatchCount);
			}
			_model.meshes.push_back(std::move(*loaded));
			found = _meshes.emplace(key, _model.meshes.size() - 1).first;
		}
		const auto meshIndex = found->second;

		mesh::MeshInstance instance {.mesh = meshIndex, .materials = {}};
		for (const auto& material : renderer.materials)
		{
			instance.materials.push_back(AddMaterial(node, material));
		}

		if (!batched)
		{
			_model.nodes[nodeIndex].mesh = std::move(instance);
			return {};
		}
		// A combined mesh of static batching is in world space. Put it on a child node that cancels the world transform
		// of the GameObject, so that the mesh stands where the object stands.
		if (!transform)
		{
			return MakeError("a static batch renderer has no Transform");
		}
		auto world = WorldMatrix(node, *transform);
		if (!world)
		{
			return world.GetError();
		}
		const auto inverse = glm::inverse(*world);
		glm::vec3 scale;
		glm::quat rotation;
		glm::vec3 translation;
		glm::vec3 skew;
		glm::vec4 perspective;
		glm::decompose(inverse, scale, rotation, translation, skew, perspective);
		mesh::Node child;
		child.name = _model.nodes[nodeIndex].name + " (static batch)";
		child.translation = {translation.x, translation.y, translation.z};
		child.rotation = {rotation.x, rotation.y, rotation.z, rotation.w};
		child.scale = {scale.x, scale.y, scale.z};
		child.mesh = std::move(instance);
		_model.nodes.push_back(std::move(child));
		_model.nodes[nodeIndex].children.push_back(_model.nodes.size() - 1);
		return {};
	}

	std::optional<size_t> AddMaterial(const std::string& node, const unityfs::PPtr& pointer)
	{
		if (pointer.IsNull())
		{
			return std::nullopt;
		}
		auto location = ReadAt(node, pointer);
		if (!location)
		{
			warnings.push_back(std::format("a material does not load: {}", location.GetError().message));
			return std::nullopt;
		}
		const auto key = std::make_pair(location->node, location->pathId);
		if (const auto it = _materials.find(key); it != _materials.end())
		{
			return it->second;
		}
		auto asset = ReadMaterialAsset(location->data);
		if (!asset)
		{
			warnings.push_back(std::format("material {}: {}", location->pathId, asset.GetError().message));
			return std::nullopt;
		}
		const std::string materialNode = location->node;
		auto material = MapMaterial(*asset, [&](const TextureProperty& property, TextureRole role) {
			return AddImage(materialNode, property.texture, role);
		});
		_model.materials.push_back(std::move(material));
		return _materials[key] = _model.materials.size() - 1;
	}

	std::optional<size_t> AddImage(const std::string& node, const unityfs::PPtr& texture, TextureRole role)
	{
		auto location = _assets.Resolve(node, texture);
		if (!location)
		{
			warnings.push_back(std::format("a texture does not resolve: {}", location.GetError().message));
			return std::nullopt;
		}
		const auto key = std::make_tuple(location->node->path, location->object->pathId, role);
		if (const auto it = _images.find(key); it != _images.end())
		{
			return it->second;
		}
		TextureAsset asset;
		auto image = LoadTexture(_assets, location->node->path, {.fileId = 0, .pathId = location->object->pathId},
		                         _options.maxTextureSize, &asset);
		if (!image)
		{
			warnings.push_back(image.GetError().message);
			_images[key] = std::nullopt;
			return std::nullopt;
		}
		if (role == TextureRole::Normal)
		{
			ReconstructNormalMap(*image, asset.usage == static_cast<int32_t>(TextureUsage::NormalMapDxt5nm));
		}
		else if (role == TextureRole::Mask)
		{
			auto name = image->name;
			*image = MaskToOcclusionRoughnessMetallic(*image);
			image->name = name + " (ORM)";
		}
		else if (role == TextureRole::SpeedTreeExtra)
		{
			auto name = image->name;
			*image = SpeedTreeExtraToOcclusionRoughnessMetallic(*image);
			image->name = name + " (ORM)";
		}
		else if (role == TextureRole::AlphaMask)
		{
			auto name = image->name;
			*image = AlphaToCutOut(*image, k_PlantLeafAlpha);
			image->name = name + " (cut-out)";
		}
		_model.images.push_back(std::move(*image));
		return _images[key] = _model.images.size() - 1;
	}

	unityfs::AssetSet& _assets;
	const ModelOptions& _options;
	mesh::Model _model;
	std::map<std::tuple<std::string, int64_t, uint16_t, uint16_t>, size_t> _meshes;
	std::map<std::pair<std::string, int64_t>, size_t> _materials;
	std::map<std::tuple<std::string, int64_t, TextureRole>, std::optional<size_t>> _images;
};
} // namespace

mesh::Material MapMaterial(const MaterialAsset& asset, const TextureLoader& loadTexture)
{
	using mesh::SrgbToLinear;
	mesh::Material material;
	material.name = asset.name;
	const auto linearColour = [](const std::array<float, 4>& colour) {
		return std::array {SrgbToLinear(colour[0]), SrgbToLinear(colour[1]), SrgbToLinear(colour[2]),
		                   std::clamp(colour[3], 0.0f, 1.0f)};
	};
	// The common shader of the game keeps a base colour that it does not use (often black or red).
	const bool commonShader = asset.Colour("_AlbedoToIntensity").has_value();
	const auto* plantControl = asset.Texture("_PlantControl");
	// Water: the stream and lake shaders keep the colour of deep water; the waterfall shader has a flow map.
	const bool flowWater = std::ranges::any_of(
	    asset.textures, [](const TextureProperty& property) { return property.name.starts_with("_FlowMapTime"); });
	const auto water =
	    flowWater ? std::optional(asset.Colour("_DeepWater").value_or(k_FallsColour)) : asset.Colour("_DeepWater");

	if (auto colour = FirstColour(asset, {"_BaseColor", "_Color"}); colour && !commonShader)
	{
		material.baseColour = linearColour(*colour);
	}
	if (commonShader)
	{
		material.colourAdjust = {asset.Float("_Brightness").value_or(1.0f), asset.Float("_Contrast").value_or(1.0f),
		                         asset.Float("_Saturation").value_or(1.0f)};
	}
	material.baseColourTexture = MakeReference(FirstTexture(asset, {"_BaseMap", "_MainTex", "_BaseColorMap", "Base_Map"}),
	                                           TextureRole::BaseColour, loadTexture);
	material.normalTexture = MakeReference(FirstTexture(asset, {"_BumpMap", "_NormalMap", "_Normal_Map", "_PlantNormalMap"}),
	                                       TextureRole::Normal, loadTexture);

	material.occlusionRoughnessMetallicTexture =
	    MakeReference(FirstTexture(asset, {"_MaskMap"}), TextureRole::Mask, loadTexture);
	if (!material.occlusionRoughnessMetallicTexture)
	{
		material.occlusionRoughnessMetallicTexture =
		    MakeReference(FirstTexture(asset, {"_ExtraTex"}), TextureRole::SpeedTreeExtra, loadTexture);
	}
	if (material.occlusionRoughnessMetallicTexture)
	{
		material.metallic = 1.0f;
		material.roughness = 1.0f;
	}
	else
	{
		material.metallic = std::clamp(FirstFloat(asset, {"_Metallic", "_Metalness"}).value_or(0.0f), 0.0f, 1.0f);
		material.roughness = 1.0f - std::clamp(FirstFloat(asset, {"_Smoothness", "_Glossiness"}).value_or(0.5f), 0.0f, 1.0f);
	}

	material.emissiveTexture = MakeReference(FirstTexture(asset, {"_EmisiveMap", "_EmissionMap", "_EmissiveColorMap"}),
	                                         TextureRole::Emissive, loadTexture);
	const auto emission = commonShader ? asset.Colour("_EmisivColor") : asset.Colour("_EmissionColor");
	// Without an emission texture, the emission colour has no effect: Unity keeps a white emission colour on most
	// materials that do not glow.
	if (material.emissiveTexture)
	{
		const auto colour =
		    emission.value_or(commonShader ? std::array {0.0f, 0.0f, 0.0f, 0.0f} : std::array {1.0f, 1.0f, 1.0f, 1.0f});
		material.emissive = {std::clamp(colour[0], 0.0f, 1.0f), std::clamp(colour[1], 0.0f, 1.0f),
		                     std::clamp(colour[2], 0.0f, 1.0f)};
	}
	if (material.emissiveTexture && material.emissive == std::array {0.0f, 0.0f, 0.0f})
	{
		// A black emission colour turns the emission off; then the texture has no effect.
		material.emissiveTexture.reset();
	}

	const bool clip = FirstFloat(asset, {"_AlphaClip", "_AlphaCutoffEnable", "_BUILTIN_AlphaClip"}).value_or(0.0f) > 0.5f ||
	                  asset.HasKeyword("_ALPHATEST_ON");
	const bool transparent = FirstFloat(asset, {"_Surface", "_SurfaceType", "_BUILTIN_Surface"}).value_or(0.0f) > 0.5f;
	if (transparent && commonShader)
	{
		// A transparent surface of the common shader blends by the alpha of its texture and of its base colour. With
		// almost no alpha, it is helper geometry that the game does not show (the blockers of building places).
		const float alpha = asset.Colour("_BaseColor").value_or(std::array {1.0f, 1.0f, 1.0f, 1.0f})[3];
		material.alphaMode = mesh::AlphaMode::Blend;
		material.baseColour[3] = std::clamp(alpha, 0.0f, 1.0f);
		material.hidden = alpha < k_HiddenAlpha;
	}
	else if (clip)
	{
		material.alphaMode = mesh::AlphaMode::Mask;
		material.alphaCutoff =
		    std::clamp(FirstFloat(asset, {"_Cutoff", "_AlphaClipValue", "_AlphaClipThreshold"}).value_or(0.5f), 0.0f, 1.0f);
	}
	else if (transparent)
	{
		material.alphaMode = mesh::AlphaMode::Blend;
	}

	const auto cull = FirstFloat(asset, {"_CullMode", "_Cull"});
	material.doubleSided = (cull && *cull < 0.5f) || FirstFloat(asset, {"_DoubleSidedEnable"}).value_or(0.0f) > 0.5f;

	if (plantControl != nullptr)
	{
		// Ivy: the leaves have the leaf colour; the alpha of the control texture cuts them out.
		// The leaves vary between two colours; the model takes the middle of them.
		const auto leaf = asset.Colour("_PlantColourLeaf").value_or(std::array {1.0f, 1.0f, 1.0f, 1.0f});
		const auto leaf2 = asset.Colour("_PlantColourLeaf2").value_or(leaf);
		material.baseColour =
		    linearColour({(leaf[0] + leaf2[0]) * 0.5f, (leaf[1] + leaf2[1]) * 0.5f, (leaf[2] + leaf2[2]) * 0.5f, 1.0f});
		material.baseColour[3] = 1.0f;
		material.baseColourTexture = MakeReference(plantControl, TextureRole::AlphaMask, loadTexture);
		material.alphaMode = mesh::AlphaMode::Mask;
		material.alphaCutoff = 0.5f;
		material.doubleSided = true;
		material.metallic = 0.0f;
		material.roughness = 1.0f - std::clamp(asset.Float("_PlantSmoothLeaf").value_or(0.4f), 0.0f, 1.0f);
		material.plant = true;
	}
	if (water)
	{
		// Water: the colour of deep water, smooth and partly transparent. The game adds depth, foam and caustics.
		material.baseColour = linearColour(*water);
		material.baseColour[3] = k_WaterAlpha;
		material.baseColourTexture.reset();
		material.occlusionRoughnessMetallicTexture.reset();
		material.emissiveTexture.reset();
		material.alphaMode = mesh::AlphaMode::Blend;
		material.metallic = 0.0f;
		material.roughness = 0.08f;
		material.doubleSided = true;
		material.water = true;
	}
	// Unity draws nothing for a material with no shader. The volumes of the volumetric fog are not surfaces.
	const bool fogVolume =
	    std::ranges::any_of(asset.keywords, [](const std::string& keyword) { return keyword.starts_with("VF2_"); });
	// The inputs of the water simulation (Crest), for example the quads that add foam, write into the data of the water.
	// They are not surfaces of the scene.
	const auto crest = [](std::string_view name) { return name.starts_with("_Crest_"); };
	const bool waterInput =
	    std::ranges::any_of(asset.textures, [&](const TextureProperty& property) { return crest(property.name); }) ||
	    std::ranges::any_of(asset.floats, [&](const auto& property) { return crest(property.first); }) ||
	    std::ranges::any_of(asset.ints, [&](const auto& property) { return crest(property.first); });
	material.hidden = material.hidden || asset.shader.IsNull() || fogVolume || waterInput;
	return material;
}

Result<int64_t> FindGameObject(unityfs::AssetSet& assets, std::string_view nodePath, std::string_view name)
{
	auto file = assets.File(nodePath);
	if (!file)
	{
		return file.GetError();
	}
	const auto* node = assets.GetBundle().FindNode(nodePath);
	for (const auto& object : (*file)->GetObjects())
	{
		if (object.classId != k_GameObject)
		{
			continue;
		}
		auto data = (*file)->ReadObject(assets.GetBundle(), *node, object);
		if (!data)
		{
			return data.GetError();
		}
		if (auto gameObject = unityfs::ReadGameObject(*data); gameObject && gameObject->name == name)
		{
			return object.pathId;
		}
	}
	return MakeError("'{}' has no GameObject with the name '{}'", nodePath, name);
}

bool IsLowerDetailName(std::string_view name)
{
	const auto at = name.rfind("_LOD");
	if (at == std::string_view::npos || at + 4 >= name.size())
	{
		return false;
	}
	const auto digits = name.substr(at + 4);
	return std::ranges::all_of(digits, [](char c) { return c >= '0' && c <= '9'; }) && digits != "0";
}

Result<std::unordered_map<std::string, int64_t>> IndexRootGameObjects(unityfs::AssetSet& assets, std::string_view nodePath)
{
	auto file = assets.File(nodePath);
	if (!file)
	{
		return file.GetError();
	}
	const auto* node = assets.GetBundle().FindNode(nodePath);
	// A root GameObject is the GameObject of a Transform with no parent. Read the Transforms first, then only the
	// GameObjects that they name.
	std::vector<int64_t> roots;
	for (const auto& object : (*file)->GetObjects())
	{
		if (object.classId != k_Transform)
		{
			continue;
		}
		auto data = (*file)->ReadObject(assets.GetBundle(), *node, object);
		if (!data)
		{
			return data.GetError();
		}
		if (auto transform = unityfs::ReadTransform(*data); transform && transform->parent.IsNull())
		{
			roots.push_back(transform->gameObject.pathId);
		}
	}
	std::unordered_map<std::string, int64_t> index;
	index.reserve(roots.size());
	for (const auto pathId : roots)
	{
		const auto* info = (*file)->FindObject(pathId);
		if (info == nullptr || info->classId != k_GameObject)
		{
			continue;
		}
		auto data = (*file)->ReadObject(assets.GetBundle(), *node, *info);
		if (!data)
		{
			return data.GetError();
		}
		if (auto gameObject = unityfs::ReadGameObject(*data); gameObject)
		{
			index.try_emplace(gameObject->name, pathId);
		}
	}
	return index;
}

Result<std::unordered_map<std::string, int64_t>> IndexAllGameObjects(unityfs::AssetSet& assets, std::string_view nodePath)
{
	auto file = assets.File(nodePath);
	if (!file)
	{
		return file.GetError();
	}
	const auto* node = assets.GetBundle().FindNode(nodePath);
	// How well a GameObject shows alone: a LODGroup holds a complete object, a renderer holds one part.
	const auto rank = [&](const unityfs::GameObject& gameObject) {
		int rankValue = 0;
		for (const auto& component : gameObject.components)
		{
			const auto* info = component.fileId == 0 ? (*file)->FindObject(component.pathId) : nullptr;
			if (info == nullptr)
			{
				continue;
			}
			if (info->classId == k_LodGroup)
			{
				rankValue = std::max(rankValue, 2);
			}
			else if (info->classId == k_MeshRenderer || info->classId == k_SkinnedMeshRenderer)
			{
				rankValue = std::max(rankValue, 1);
			}
		}
		return rankValue;
	};
	std::unordered_map<std::string, std::pair<int64_t, int>> best;
	for (const auto& object : (*file)->GetObjects())
	{
		if (object.classId != k_GameObject)
		{
			continue;
		}
		auto data = (*file)->ReadObject(assets.GetBundle(), *node, object);
		if (!data)
		{
			return data.GetError();
		}
		auto gameObject = unityfs::ReadGameObject(*data);
		if (!gameObject)
		{
			continue;
		}
		const int value = rank(*gameObject);
		auto [found, added] = best.try_emplace(std::move(gameObject->name), object.pathId, value);
		if (!added && value > found->second.second)
		{
			found->second = {object.pathId, value};
		}
	}
	std::unordered_map<std::string, int64_t> index;
	index.reserve(best.size());
	for (auto& [name, choice] : best)
	{
		index.emplace(name, choice.first);
	}
	return index;
}

Result<mesh::Model> BuildModel(unityfs::AssetSet& assets, std::string_view nodePath, int64_t gameObject,
                               const ModelOptions& options, std::vector<std::string>* warnings)
{
	ModelBuilder builder(assets, options);
	auto model = builder.Build(nodePath, gameObject);
	if (warnings != nullptr)
	{
		*warnings = std::move(builder.warnings);
	}
	return model;
}

mesh::Mesh ExtractSubMeshes(const mesh::Mesh& source, size_t first, size_t count)
{
	mesh::Mesh result;
	result.name = source.name;
	std::unordered_map<uint32_t, uint32_t> remap;
	auto copyVertex = [&](uint32_t index) {
		auto [it, inserted] = remap.try_emplace(index, static_cast<uint32_t>(result.positions.size()));
		if (inserted)
		{
			result.positions.push_back(source.positions[index]);
			if (!source.normals.empty())
			{
				result.normals.push_back(source.normals[index]);
			}
			if (!source.tangents.empty())
			{
				result.tangents.push_back(source.tangents[index]);
			}
			if (!source.colours.empty())
			{
				result.colours.push_back(source.colours[index]);
			}
			for (size_t set = 0; set < mesh::k_MaxTexCoordSets; ++set)
			{
				if (!source.texCoords[set].empty())
				{
					result.texCoords[set].push_back(source.texCoords[set][index]);
				}
			}
		}
		return it->second;
	};
	const auto end = std::min(source.subMeshes.size(), first + count);
	for (size_t i = first; i < end; ++i)
	{
		mesh::SubMesh subMesh;
		subMesh.indices.reserve(source.subMeshes[i].indices.size());
		for (const auto index : source.subMeshes[i].indices)
		{
			if (index < source.positions.size())
			{
				subMesh.indices.push_back(copyVertex(index));
			}
		}
		result.subMeshes.push_back(std::move(subMesh));
	}
	return result;
}

} // namespace moa::unitymesh
