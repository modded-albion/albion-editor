/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/gltf/Gltf.h"

#include <cstring>

#include <algorithm>
#include <format>
#include <fstream>
#include <limits>
#include <map>
#include <string>

#include <fastgltf/core.hpp>
#include <fastgltf/tools.hpp>
#include <fastgltf/types.hpp>

#include "Png.h"

namespace moa::gltf
{

namespace
{
constexpr auto k_Generator = "Masters of Albion Reforged";
constexpr std::string_view k_TextureTransformExtension = "KHR_texture_transform";

[[nodiscard]] std::array<float, 3> MirrorVector(std::array<float, 3> value)
{
	value[0] = -value[0];
	return value;
}

[[nodiscard]] std::array<float, 4> MirrorTangent(std::array<float, 4> value)
{
	value[0] = -value[0];
	value[3] = -value[3];
	return value;
}

[[nodiscard]] std::array<float, 4> MirrorRotation(std::array<float, 4> value)
{
	value[1] = -value[1];
	value[2] = -value[2];
	return value;
}

[[nodiscard]] std::array<float, 2> FlipTexCoord(std::array<float, 2> value)
{
	value[1] = 1.0f - value[1];
	return value;
}

[[nodiscard]] Error ToError(fastgltf::Error error, const char* action)
{
	return MakeError("{}: {}", action, fastgltf::getErrorMessage(error));
}

/// Where the writer puts the images.
struct ImagePlacement
{
	bool external = false;        ///< Write PNG files next to the ".gltf" file.
	std::filesystem::path folder; ///< The folder of the ".gltf" file.
	std::string stem;             ///< The name of the ".gltf" file without its extension.
	std::vector<std::filesystem::path> written;
};

/// Put the arrays of a model into one buffer, and describe them with buffer views and accessors.
class AssetBuilder
{
public:
	AssetBuilder()
	{
		_asset.assetInfo =
		    fastgltf::AssetInfo {.copyright = {}, .generator = k_Generator, .gltfVersion = "2.0", .minVersion = {}};
	}

	fastgltf::Asset& Asset() { return _asset; }

	size_t AddBufferView(std::span<const std::byte> bytes, std::optional<fastgltf::BufferTarget> target)
	{
		_data.resize((_data.size() + 3) / 4 * 4);
		const auto offset = _data.size();
		_data.insert(_data.end(), bytes.begin(), bytes.end());

		fastgltf::BufferView view;
		view.bufferIndex = 0;
		view.byteOffset = offset;
		view.byteLength = bytes.size();
		if (target)
		{
			view.target = *target;
		}
		_asset.bufferViews.push_back(std::move(view));
		return _asset.bufferViews.size() - 1;
	}

	template <typename T>
	size_t AddAccessor(std::span<const T> values, fastgltf::AccessorType type, fastgltf::ComponentType componentType,
	                   std::optional<fastgltf::BufferTarget> target)
	{
		fastgltf::Accessor accessor;
		accessor.count = values.size();
		accessor.type = type;
		accessor.componentType = componentType;
		accessor.bufferViewIndex = AddBufferView(std::as_bytes(values), target);
		_asset.accessors.push_back(std::move(accessor));
		return _asset.accessors.size() - 1;
	}

	/// Set the bounds that glTF needs for the positions.
	void SetBounds(size_t accessorIndex, std::span<const std::array<float, 3>> positions)
	{
		auto minimum = fastgltf::AccessorBoundsArray::ForType<double>(3);
		auto maximum = fastgltf::AccessorBoundsArray::ForType<double>(3);
		for (size_t axis = 0; axis < 3; ++axis)
		{
			double low = std::numeric_limits<double>::max();
			double high = std::numeric_limits<double>::lowest();
			for (const auto& position : positions)
			{
				low = std::min(low, static_cast<double>(position[axis]));
				high = std::max(high, static_cast<double>(position[axis]));
			}
			minimum.set<double>(axis, low);
			maximum.set<double>(axis, high);
		}
		_asset.accessors[accessorIndex].min = std::move(minimum);
		_asset.accessors[accessorIndex].max = std::move(maximum);
	}

	fastgltf::Asset Finish()
	{
		if (!_data.empty())
		{
			fastgltf::Buffer buffer;
			buffer.byteLength = _data.size();
			buffer.data = fastgltf::sources::Vector {.bytes = std::move(_data), .mimeType = fastgltf::MimeType::GltfBuffer};
			_asset.buffers.push_back(std::move(buffer));
		}
		return std::move(_asset);
	}

private:
	fastgltf::Asset _asset;
	std::vector<std::byte> _data;
};

/// Add one mesh with one primitive for each sub-mesh. Each primitive gets the material of its sub-mesh.
[[nodiscard]] Result<size_t> AddMesh(AssetBuilder& builder, const mesh::Mesh& source,
                                     std::span<const std::optional<size_t>> materials)
{
	const auto count = source.VertexCount();
	if (count == 0)
	{
		return MakeError("the mesh '{}' has no vertices", source.name);
	}
	auto checkSize = [&](size_t size, const char* what) -> Result<void> {
		if (size != 0 && size != count)
		{
			return MakeError("the mesh '{}' has {} {} for {} positions", source.name, size, what, count);
		}
		return {};
	};
	for (const auto& check : {checkSize(source.normals.size(), "normals"), checkSize(source.tangents.size(), "tangents"),
	                          checkSize(source.colours.size(), "colours")})
	{
		if (!check)
		{
			return check.GetError();
		}
	}

	std::vector<fastgltf::Attribute> attributes;
	const auto vertexTarget = std::optional(fastgltf::BufferTarget::ArrayBuffer);

	std::vector<std::array<float, 3>> positions(count);
	std::ranges::transform(source.positions, positions.begin(), MirrorVector);
	const auto positionAccessor = builder.AddAccessor<std::array<float, 3>>(positions, fastgltf::AccessorType::Vec3,
	                                                                        fastgltf::ComponentType::Float, vertexTarget);
	builder.SetBounds(positionAccessor, positions);
	attributes.push_back({"POSITION", positionAccessor});

	if (!source.normals.empty())
	{
		std::vector<std::array<float, 3>> normals(count);
		std::ranges::transform(source.normals, normals.begin(), MirrorVector);
		attributes.push_back(
		    {"NORMAL", builder.AddAccessor<std::array<float, 3>>(normals, fastgltf::AccessorType::Vec3,
		                                                         fastgltf::ComponentType::Float, vertexTarget)});
	}
	if (!source.tangents.empty())
	{
		std::vector<std::array<float, 4>> tangents(count);
		std::ranges::transform(source.tangents, tangents.begin(), MirrorTangent);
		attributes.push_back(
		    {"TANGENT", builder.AddAccessor<std::array<float, 4>>(tangents, fastgltf::AccessorType::Vec4,
		                                                          fastgltf::ComponentType::Float, vertexTarget)});
	}
	for (size_t set = 0; set < mesh::k_MaxTexCoordSets; ++set)
	{
		const auto& texCoords = source.texCoords[set];
		if (texCoords.empty())
		{
			continue;
		}
		if (auto check = checkSize(texCoords.size(), "texture coordinates"); !check)
		{
			return check.GetError();
		}
		std::vector<std::array<float, 2>> flipped(count);
		std::ranges::transform(texCoords, flipped.begin(), FlipTexCoord);
		attributes.push_back({std::format("TEXCOORD_{}", set).c_str(),
		                      builder.AddAccessor<std::array<float, 2>>(flipped, fastgltf::AccessorType::Vec2,
		                                                                fastgltf::ComponentType::Float, vertexTarget)});
	}
	if (!source.colours.empty())
	{
		attributes.push_back(
		    {"COLOR_0", builder.AddAccessor<std::array<float, 4>>(source.colours, fastgltf::AccessorType::Vec4,
		                                                          fastgltf::ComponentType::Float, vertexTarget)});
	}

	fastgltf::Mesh mesh;
	mesh.name = source.name.c_str();
	for (size_t subIndex = 0; subIndex < source.subMeshes.size(); ++subIndex)
	{
		const auto& subMesh = source.subMeshes[subIndex];
		if (subMesh.indices.size() % 3 != 0)
		{
			return MakeError("a sub-mesh of '{}' has {} indices, not a multiple of 3", source.name, subMesh.indices.size());
		}
		std::vector<uint32_t> indices(subMesh.indices.size());
		for (size_t i = 0; i < indices.size(); i += 3)
		{
			indices[i] = subMesh.indices[i];
			indices[i + 1] = subMesh.indices[i + 2];
			indices[i + 2] = subMesh.indices[i + 1];
		}
		if (std::ranges::any_of(indices, [count](uint32_t index) { return index >= count; }))
		{
			return MakeError("a sub-mesh of '{}' uses a vertex that does not exist", source.name);
		}

		fastgltf::Primitive primitive;
		primitive.type = fastgltf::PrimitiveType::Triangles;
		for (const auto& attribute : attributes)
		{
			primitive.attributes.emplace_back(attribute);
		}
		if (subIndex < materials.size() && materials[subIndex])
		{
			primitive.materialIndex = *materials[subIndex];
		}
		const auto indexTarget = std::optional(fastgltf::BufferTarget::ElementArrayBuffer);
		if (count <= std::numeric_limits<uint16_t>::max())
		{
			std::vector<uint16_t> small(indices.begin(), indices.end());
			primitive.indicesAccessor = builder.AddAccessor<uint16_t>(small, fastgltf::AccessorType::Scalar,
			                                                          fastgltf::ComponentType::UnsignedShort, indexTarget);
		}
		else
		{
			primitive.indicesAccessor = builder.AddAccessor<uint32_t>(indices, fastgltf::AccessorType::Scalar,
			                                                          fastgltf::ComponentType::UnsignedInt, indexTarget);
		}
		mesh.primitives.emplace_back(std::move(primitive));
	}
	builder.Asset().meshes.push_back(std::move(mesh));
	return builder.Asset().meshes.size() - 1;
}

/// Make a glTF texture reference. Unity measures texture coordinates from the bottom, glTF from the top, so the
/// offset of a transform changes: v' = 1 - (v * scale + offset) = (1 - v) * scale + (1 - scale - offset).
[[nodiscard]] fastgltf::TextureInfo MakeTextureInfo(const mesh::TextureRef& reference, bool& usesTransform)
{
	fastgltf::TextureInfo info;
	info.textureIndex = reference.image; // One texture for each image, with the same index.
	info.texCoordIndex = 0;
	if (!reference.transform.IsIdentity())
	{
		usesTransform = true;
		info.transform = std::make_unique<fastgltf::TextureTransform>();
		info.transform->rotation = 0.0f;
		info.transform->uvScale = fastgltf::math::nvec2(reference.transform.scale[0], reference.transform.scale[1]);
		info.transform->uvOffset = fastgltf::math::nvec2(reference.transform.offset[0],
		                                                 1.0f - reference.transform.scale[1] - reference.transform.offset[1]);
	}
	return info;
}

[[nodiscard]] Result<fastgltf::Asset> BuildModelAsset(const mesh::Model& model, ImagePlacement& placement)
{
	AssetBuilder builder;
	auto& asset = builder.Asset();

	// Images and textures: one texture for each image, all with one sampler that repeats.
	if (!model.images.empty())
	{
		fastgltf::Sampler sampler;
		sampler.magFilter = fastgltf::Filter::Linear;
		sampler.minFilter = fastgltf::Filter::LinearMipMapLinear;
		asset.samplers.push_back(std::move(sampler));
	}
	for (size_t i = 0; i < model.images.size(); ++i)
	{
		const auto& image = model.images[i];
		auto png = EncodePng(image);
		if (!png)
		{
			return MakeError("image '{}': {}", image.name, png.GetError().message);
		}
		fastgltf::Image out;
		out.name = image.name.c_str();
		if (placement.external)
		{
			const auto fileName = std::format("{}_{}.png", placement.stem, i);
			const auto path = placement.folder / fileName;
			std::ofstream file(path, std::ios::binary);
			file.write(reinterpret_cast<const char*>(png->data()), static_cast<std::streamsize>(png->size()));
			if (!file)
			{
				return MakeError("cannot write {}", path.string());
			}
			placement.written.push_back(path);
			out.data = fastgltf::sources::URI {
			    .fileByteOffset = 0, .uri = fastgltf::URI(fileName), .mimeType = fastgltf::MimeType::PNG};
		}
		else
		{
			const auto view = builder.AddBufferView(*png, std::nullopt);
			out.data = fastgltf::sources::BufferView {.bufferViewIndex = view, .mimeType = fastgltf::MimeType::PNG};
		}
		asset.images.push_back(std::move(out));

		fastgltf::Texture texture;
		texture.imageIndex = i;
		texture.samplerIndex = 0;
		texture.name = image.name.c_str();
		asset.textures.push_back(std::move(texture));
	}

	bool usesTransform = false;
	for (const auto& source : model.materials)
	{
		fastgltf::Material material;
		material.name = source.name.c_str();
		material.pbrData.baseColorFactor =
		    fastgltf::math::nvec4(source.baseColour[0], source.baseColour[1], source.baseColour[2], source.baseColour[3]);
		material.pbrData.metallicFactor = source.metallic;
		material.pbrData.roughnessFactor = source.roughness;
		if (source.baseColourTexture)
		{
			material.pbrData.baseColorTexture = MakeTextureInfo(*source.baseColourTexture, usesTransform);
		}
		if (source.occlusionRoughnessMetallicTexture)
		{
			material.pbrData.metallicRoughnessTexture =
			    MakeTextureInfo(*source.occlusionRoughnessMetallicTexture, usesTransform);
			fastgltf::OcclusionTextureInfo occlusion;
			static_cast<fastgltf::TextureInfo&>(occlusion) =
			    MakeTextureInfo(*source.occlusionRoughnessMetallicTexture, usesTransform);
			material.occlusionTexture = std::move(occlusion);
		}
		if (source.normalTexture)
		{
			fastgltf::NormalTextureInfo normal;
			static_cast<fastgltf::TextureInfo&>(normal) = MakeTextureInfo(*source.normalTexture, usesTransform);
			material.normalTexture = std::move(normal);
		}
		if (source.emissiveTexture)
		{
			material.emissiveTexture = MakeTextureInfo(*source.emissiveTexture, usesTransform);
		}
		material.emissiveFactor = fastgltf::math::nvec3(source.emissive[0], source.emissive[1], source.emissive[2]);
		material.alphaMode = source.alphaMode == mesh::AlphaMode::Mask    ? fastgltf::AlphaMode::Mask
		                     : source.alphaMode == mesh::AlphaMode::Blend ? fastgltf::AlphaMode::Blend
		                                                                  : fastgltf::AlphaMode::Opaque;
		material.alphaCutoff = source.alphaCutoff;
		material.doubleSided = source.doubleSided;
		asset.materials.push_back(std::move(material));
	}
	if (usesTransform)
	{
		asset.extensionsUsed.emplace_back(k_TextureTransformExtension);
	}

	// A glTF mesh holds the materials of its primitives, so each pair of mesh and material list is one glTF mesh.
	std::map<std::pair<size_t, std::vector<std::optional<size_t>>>, size_t> meshes;
	for (const auto& node : model.nodes)
	{
		fastgltf::Node out;
		out.name = node.name.c_str();
		const auto translation = MirrorVector(node.translation);
		const auto rotation = MirrorRotation(node.rotation);
		out.transform = fastgltf::TRS {
		    .translation = fastgltf::math::fvec3(translation[0], translation[1], translation[2]),
		    .rotation = fastgltf::math::fquat(rotation[0], rotation[1], rotation[2], rotation[3]),
		    .scale = fastgltf::math::fvec3(node.scale[0], node.scale[1], node.scale[2]),
		};
		for (const auto child : node.children)
		{
			out.children.push_back(child);
		}
		if (node.mesh)
		{
			if (node.mesh->mesh >= model.meshes.size())
			{
				return MakeError("the node '{}' uses mesh {}, which does not exist", node.name, node.mesh->mesh);
			}
			const auto key = std::make_pair(node.mesh->mesh, node.mesh->materials);
			auto found = meshes.find(key);
			if (found == meshes.end())
			{
				auto index = AddMesh(builder, model.meshes[node.mesh->mesh], node.mesh->materials);
				if (!index)
				{
					return index.GetError();
				}
				found = meshes.emplace(key, *index).first;
			}
			out.meshIndex = found->second;
		}
		asset.nodes.push_back(std::move(out));
	}

	fastgltf::Scene scene;
	for (const auto root : model.roots)
	{
		scene.nodeIndices.push_back(root);
	}
	asset.scenes.push_back(std::move(scene));
	asset.defaultScene = 0;
	return builder.Finish();
}

/// A model with one node for one mesh, and no materials: the form of the mesh functions.
[[nodiscard]] mesh::Model SingleMeshModel(const mesh::Mesh& source)
{
	mesh::Model model;
	model.meshes.push_back(source);
	mesh::Node node;
	node.name = source.name;
	node.mesh = mesh::MeshInstance {.mesh = 0, .materials = {}};
	model.nodes.push_back(std::move(node));
	model.roots.push_back(0);
	return model;
}

template <size_t N>
void ReadVectors(const fastgltf::Asset& asset, const fastgltf::Accessor& accessor, std::vector<std::array<float, N>>& out)
{
	using Element = std::conditional_t<N == 2, fastgltf::math::fvec2,
	                                   std::conditional_t<N == 3, fastgltf::math::fvec3, fastgltf::math::fvec4>>;
	fastgltf::iterateAccessor<Element>(asset, accessor, [&](Element value) {
		std::array<float, N> item {};
		for (size_t i = 0; i < N; ++i)
		{
			item[i] = value[i];
		}
		out.push_back(item);
	});
}

/// Read one glTF mesh. The material of each primitive goes to `materials`.
[[nodiscard]] Result<mesh::Mesh> ConvertMesh(const fastgltf::Asset& asset, const fastgltf::Mesh& source,
                                             std::vector<std::optional<size_t>>* materials)
{
	mesh::Mesh result;
	result.name = std::string(source.name);

	// Primitives can share vertex arrays (as the writer makes them) or have their own. Read each position array one
	// time, and keep where its vertices start.
	std::map<size_t, uint32_t> baseVertexByPositions;
	for (const auto& primitive : source.primitives)
	{
		if (primitive.type != fastgltf::PrimitiveType::Triangles)
		{
			return MakeError("a primitive of '{}' is not a triangle list", result.name);
		}
		const auto* position = primitive.findAttribute("POSITION");
		if (position == primitive.attributes.end())
		{
			return MakeError("a primitive of '{}' has no positions", result.name);
		}
		auto [found, inserted] =
		    baseVertexByPositions.try_emplace(position->accessorIndex, static_cast<uint32_t>(result.positions.size()));
		const auto baseVertex = found->second;
		if (inserted)
		{
			const auto before = result.positions.size();
			ReadVectors(asset, asset.accessors[position->accessorIndex], result.positions);
			const auto added = result.positions.size() - before;
			auto readOptional = [&]<size_t N>(const char* name, std::vector<std::array<float, N>>& out,
			                                  std::array<float, N> missing) {
				const auto* attribute = primitive.findAttribute(name);
				if (attribute != primitive.attributes.end())
				{
					out.resize(before, missing);
					ReadVectors(asset, asset.accessors[attribute->accessorIndex], out);
				}
				else if (!out.empty())
				{
					out.resize(before + added, missing);
				}
			};
			readOptional("NORMAL", result.normals, std::array<float, 3> {0.0f, 1.0f, 0.0f});
			readOptional("TANGENT", result.tangents, std::array<float, 4> {1.0f, 0.0f, 0.0f, 1.0f});
			readOptional("COLOR_0", result.colours, std::array<float, 4> {1.0f, 1.0f, 1.0f, 1.0f});
			for (size_t set = 0; set < mesh::k_MaxTexCoordSets; ++set)
			{
				readOptional(std::format("TEXCOORD_{}", set).c_str(), result.texCoords[set], std::array<float, 2> {0.0f, 0.0f});
			}
		}

		mesh::SubMesh subMesh;
		if (primitive.indicesAccessor)
		{
			const auto& accessor = asset.accessors[*primitive.indicesAccessor];
			subMesh.indices.resize(accessor.count);
			fastgltf::copyFromAccessor<uint32_t>(asset, accessor, subMesh.indices.data());
		}
		else
		{
			subMesh.indices.resize(result.positions.size() - baseVertex);
			for (uint32_t i = 0; i < subMesh.indices.size(); ++i)
			{
				subMesh.indices[i] = i;
			}
		}
		for (size_t i = 0; i + 2 < subMesh.indices.size(); i += 3)
		{
			std::swap(subMesh.indices[i + 1], subMesh.indices[i + 2]);
		}
		for (auto& index : subMesh.indices)
		{
			index += baseVertex;
		}
		result.subMeshes.push_back(std::move(subMesh));
		if (materials != nullptr)
		{
			materials->push_back(primitive.materialIndex ? std::optional<size_t>(*primitive.materialIndex) : std::nullopt);
		}
	}

	std::ranges::transform(result.positions, result.positions.begin(), MirrorVector);
	std::ranges::transform(result.normals, result.normals.begin(), MirrorVector);
	std::ranges::transform(result.tangents, result.tangents.begin(), MirrorTangent);
	for (auto& texCoords : result.texCoords)
	{
		std::ranges::transform(texCoords, texCoords.begin(), FlipTexCoord);
	}
	return result;
}

/// Return the bytes of an image: from a buffer view, or from the data that the parser loaded for a file.
[[nodiscard]] Result<std::span<const std::byte>> ImageBytes(const fastgltf::Asset& asset, const fastgltf::Image& image)
{
	if (const auto* view = std::get_if<fastgltf::sources::BufferView>(&image.data))
	{
		const auto& bufferView = asset.bufferViews[view->bufferViewIndex];
		const auto& buffer = asset.buffers[bufferView.bufferIndex];
		std::span<const std::byte> bytes;
		if (const auto* vector = std::get_if<fastgltf::sources::Vector>(&buffer.data))
		{
			bytes = vector->bytes;
		}
		else if (const auto* array = std::get_if<fastgltf::sources::Array>(&buffer.data))
		{
			bytes = std::span(array->bytes.data(), array->bytes.size());
		}
		else
		{
			return MakeError("the buffer of image '{}' is not loaded", image.name);
		}
		return bytes.subspan(bufferView.byteOffset, bufferView.byteLength);
	}
	if (const auto* vector = std::get_if<fastgltf::sources::Vector>(&image.data))
	{
		return std::span<const std::byte>(vector->bytes);
	}
	if (const auto* array = std::get_if<fastgltf::sources::Array>(&image.data))
	{
		return std::span<const std::byte>(array->bytes.data(), array->bytes.size());
	}
	return MakeError("the image '{}' has no data that the reader can use", image.name);
}

[[nodiscard]] mesh::TextureRef ConvertTextureInfo(const fastgltf::Asset& asset, const fastgltf::TextureInfo& info)
{
	mesh::TextureRef reference;
	const auto& texture = asset.textures[info.textureIndex];
	reference.image = texture.imageIndex ? *texture.imageIndex : 0;
	if (info.transform)
	{
		const float scaleV = info.transform->uvScale.y();
		reference.transform.scale = {info.transform->uvScale.x(), scaleV};
		reference.transform.offset = {info.transform->uvOffset.x(), 1.0f - scaleV - info.transform->uvOffset.y()};
	}
	return reference;
}

[[nodiscard]] Result<mesh::Model> ConvertModel(const fastgltf::Asset& asset)
{
	mesh::Model model;
	for (const auto& image : asset.images)
	{
		auto bytes = ImageBytes(asset, image);
		if (!bytes)
		{
			return bytes.GetError();
		}
		auto decoded = DecodePng(*bytes);
		if (!decoded)
		{
			return MakeError("image '{}': {}", image.name, decoded.GetError().message);
		}
		decoded->name = std::string(image.name);
		model.images.push_back(std::move(*decoded));
	}
	for (const auto& source : asset.materials)
	{
		mesh::Material material;
		material.name = std::string(source.name);
		const auto& colour = source.pbrData.baseColorFactor;
		material.baseColour = {colour.x(), colour.y(), colour.z(), colour.w()};
		material.metallic = source.pbrData.metallicFactor;
		material.roughness = source.pbrData.roughnessFactor;
		if (source.pbrData.baseColorTexture)
		{
			material.baseColourTexture = ConvertTextureInfo(asset, *source.pbrData.baseColorTexture);
		}
		if (source.pbrData.metallicRoughnessTexture)
		{
			material.occlusionRoughnessMetallicTexture = ConvertTextureInfo(asset, *source.pbrData.metallicRoughnessTexture);
		}
		if (source.normalTexture)
		{
			material.normalTexture = ConvertTextureInfo(asset, *source.normalTexture);
		}
		if (source.emissiveTexture)
		{
			material.emissiveTexture = ConvertTextureInfo(asset, *source.emissiveTexture);
		}
		material.emissive = {source.emissiveFactor.x(), source.emissiveFactor.y(), source.emissiveFactor.z()};
		material.alphaMode = source.alphaMode == fastgltf::AlphaMode::Mask    ? mesh::AlphaMode::Mask
		                     : source.alphaMode == fastgltf::AlphaMode::Blend ? mesh::AlphaMode::Blend
		                                                                      : mesh::AlphaMode::Opaque;
		material.alphaCutoff = source.alphaCutoff;
		material.doubleSided = source.doubleSided;
		model.materials.push_back(std::move(material));
	}

	std::vector<std::vector<std::optional<size_t>>> meshMaterials;
	for (const auto& source : asset.meshes)
	{
		std::vector<std::optional<size_t>> materials;
		auto converted = ConvertMesh(asset, source, &materials);
		if (!converted)
		{
			return converted.GetError();
		}
		model.meshes.push_back(std::move(*converted));
		meshMaterials.push_back(std::move(materials));
	}
	for (const auto& source : asset.nodes)
	{
		mesh::Node node;
		node.name = std::string(source.name);
		if (const auto* trs = std::get_if<fastgltf::TRS>(&source.transform))
		{
			node.translation = MirrorVector({trs->translation.x(), trs->translation.y(), trs->translation.z()});
			node.rotation = MirrorRotation({trs->rotation.x(), trs->rotation.y(), trs->rotation.z(), trs->rotation.w()});
			node.scale = {trs->scale.x(), trs->scale.y(), trs->scale.z()};
		}
		for (const auto child : source.children)
		{
			node.children.push_back(child);
		}
		if (source.meshIndex)
		{
			node.mesh = mesh::MeshInstance {.mesh = *source.meshIndex, .materials = meshMaterials[*source.meshIndex]};
		}
		model.nodes.push_back(std::move(node));
	}
	const auto sceneIndex = asset.defaultScene ? *asset.defaultScene : 0;
	if (sceneIndex < asset.scenes.size())
	{
		for (const auto root : asset.scenes[sceneIndex].nodeIndices)
		{
			model.roots.push_back(root);
		}
	}
	return model;
}

constexpr auto k_ParserExtensions = fastgltf::Extensions::KHR_texture_transform;
constexpr auto k_ParserOptions = fastgltf::Options::LoadExternalBuffers | fastgltf::Options::LoadExternalImages;

[[nodiscard]] Result<fastgltf::Asset> ParseGlb(std::span<const std::byte> data)
{
	auto buffer = fastgltf::GltfDataBuffer::FromBytes(data.data(), data.size());
	if (buffer.error() != fastgltf::Error::None)
	{
		return ToError(buffer.error(), "read the GLB data");
	}
	fastgltf::Parser parser(k_ParserExtensions);
	auto asset = parser.loadGltfBinary(buffer.get(), {}, fastgltf::Options::None);
	if (asset.error() != fastgltf::Error::None)
	{
		return ToError(asset.error(), "parse the GLB data");
	}
	return std::move(asset.get());
}

[[nodiscard]] Result<fastgltf::Asset> ParseFile(const std::filesystem::path& path)
{
	auto buffer = fastgltf::GltfDataBuffer::FromPath(path);
	if (buffer.error() != fastgltf::Error::None)
	{
		return ToError(buffer.error(), "read the glTF file");
	}
	fastgltf::Parser parser(k_ParserExtensions);
	auto asset = parser.loadGltf(buffer.get(), path.parent_path(), k_ParserOptions);
	if (asset.error() != fastgltf::Error::None)
	{
		return ToError(asset.error(), "parse the glTF file");
	}
	return std::move(asset.get());
}

[[nodiscard]] Result<mesh::Mesh> FirstMesh(const fastgltf::Asset& asset)
{
	if (asset.meshes.empty())
	{
		return MakeError("the glTF file has no mesh");
	}
	return ConvertMesh(asset, asset.meshes.front(), nullptr);
}
} // namespace

Result<std::vector<std::byte>> EncodePng(const mesh::Image& image)
{
	return EncodePngBytes(image);
}

Result<std::vector<std::byte>> WriteModelGlb(const mesh::Model& model)
{
	ImagePlacement placement;
	auto asset = BuildModelAsset(model, placement);
	if (!asset)
	{
		return asset.GetError();
	}
	fastgltf::Exporter exporter;
	auto result = exporter.writeGltfBinary(*asset, fastgltf::ExportOptions::ValidateAsset);
	if (result.error() != fastgltf::Error::None)
	{
		return ToError(result.error(), "write the GLB data");
	}
	return std::move(result.get().output);
}

Result<void> WriteModelFile(const mesh::Model& model, const std::filesystem::path& path)
{
	const auto extension = path.extension().string();
	if (extension != ".glb" && extension != ".gltf")
	{
		return MakeError("the path '{}' must end with .glb or .gltf", path.string());
	}
	ImagePlacement placement {
	    .external = extension == ".gltf", .folder = path.parent_path(), .stem = path.stem().string(), .written = {}};
	auto asset = BuildModelAsset(model, placement);
	if (!asset)
	{
		return asset.GetError();
	}
	fastgltf::FileExporter exporter;
	fastgltf::Error error = fastgltf::Error::None;
	if (extension == ".glb")
	{
		error = exporter.writeGltfBinary(*asset, path, fastgltf::ExportOptions::ValidateAsset);
	}
	else
	{
		// Give the buffer the name of the file, so that the binary file is "<name>.bin" next to it.
		if (!asset->buffers.empty())
		{
			asset->buffers.front().name = path.stem().string().c_str();
		}
		error = exporter.writeGltfJson(*asset, path,
		                               fastgltf::ExportOptions::ValidateAsset | fastgltf::ExportOptions::PrettyPrintJson);
	}
	if (error != fastgltf::Error::None)
	{
		return ToError(error, "write the glTF file");
	}
	return {};
}

Result<mesh::Model> ReadModelGlb(std::span<const std::byte> data)
{
	auto asset = ParseGlb(data);
	if (!asset)
	{
		return asset.GetError();
	}
	return ConvertModel(*asset);
}

Result<mesh::Model> ReadModelFile(const std::filesystem::path& path)
{
	auto asset = ParseFile(path);
	if (!asset)
	{
		return asset.GetError();
	}
	return ConvertModel(*asset);
}

Result<std::vector<std::byte>> WriteGlb(const mesh::Mesh& mesh)
{
	return WriteModelGlb(SingleMeshModel(mesh));
}

Result<void> WriteFile(const mesh::Mesh& mesh, const std::filesystem::path& path)
{
	return WriteModelFile(SingleMeshModel(mesh), path);
}

Result<mesh::Mesh> ReadGlb(std::span<const std::byte> data)
{
	auto asset = ParseGlb(data);
	if (!asset)
	{
		return asset.GetError();
	}
	return FirstMesh(*asset);
}

Result<mesh::Mesh> ReadFile(const std::filesystem::path& path)
{
	auto asset = ParseFile(path);
	if (!asset)
	{
		return asset.GetError();
	}
	return FirstMesh(*asset);
}

} // namespace moa::gltf
