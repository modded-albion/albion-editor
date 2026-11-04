/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/unitymesh/RuntimeMeshFromModel.h"

#include <cmath>

#include <algorithm>
#include <limits>
#include <optional>
#include <utility>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <moa/gltf/Gltf.h>
#include <moa/unitymesh/UnityModel.h>

namespace moa::unitymesh
{
namespace
{

/// The number of node levels that the walk accepts. A deeper tree is a loop in the node references.
constexpr size_t k_MaxNodeDepth = 256;

/// A mesh instance with the transform from its node to the root of the model.
struct PlacedMesh
{
	const mesh::Mesh* mesh = nullptr;
	const mesh::MeshInstance* instance = nullptr;
	glm::mat4 transform {1.0f};
};

[[nodiscard]] glm::mat4 NodeMatrix(const mesh::Node& node)
{
	const glm::vec3 translation(node.translation[0], node.translation[1], node.translation[2]);
	const glm::quat rotation(node.rotation[3], node.rotation[0], node.rotation[1], node.rotation[2]);
	const glm::vec3 scale(node.scale[0], node.scale[1], node.scale[2]);
	return glm::translate(glm::mat4(1.0f), translation) * glm::mat4_cast(rotation) * glm::scale(glm::mat4(1.0f), scale);
}

[[nodiscard]] Result<void> CollectMeshes(const mesh::Model& model, const RuntimeMeshOptions& options, size_t nodeIndex,
                                         const glm::mat4& parent, size_t depth, std::vector<PlacedMesh>& out)
{
	if (nodeIndex >= model.nodes.size())
	{
		return MakeError("the node index {} is out of range", nodeIndex);
	}
	if (depth > k_MaxNodeDepth)
	{
		return MakeError("the node tree has a loop or more than {} levels", k_MaxNodeDepth);
	}
	const auto& node = model.nodes[nodeIndex];
	if (options.skipLowerDetail && IsLowerDetailName(node.name))
	{
		return {};
	}
	const auto transform = parent * NodeMatrix(node);
	if (node.mesh)
	{
		if (node.mesh->mesh >= model.meshes.size())
		{
			return MakeError("the node \"{}\" uses the mesh {}, which does not exist", node.name, node.mesh->mesh);
		}
		out.push_back({.mesh = &model.meshes[node.mesh->mesh], .instance = &*node.mesh, .transform = transform});
	}
	for (const auto child : node.children)
	{
		if (auto result = CollectMeshes(model, options, child, transform, depth + 1, out); !result)
		{
			return result;
		}
	}
	return {};
}

[[nodiscard]] glm::vec3 ToVec(const std::array<float, 3>& value)
{
	return {value[0], value[1], value[2]};
}

[[nodiscard]] std::array<float, 3> ToArray(const glm::vec3& value)
{
	return {value.x, value.y, value.z};
}

/// Return the normalised vector, or the fallback when the vector has no length.
[[nodiscard]] glm::vec3 NormaliseOr(const glm::vec3& value, const glm::vec3& fallback)
{
	const auto length = glm::length(value);
	return length > 1.0e-12f && std::isfinite(length) ? value / length : fallback;
}

/// Return a unit vector at a right angle to the normal.
[[nodiscard]] glm::vec3 AnyTangent(const glm::vec3& normal)
{
	const auto axis = std::abs(normal.x) < 0.9f ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
	return NormaliseOr(axis - normal * glm::dot(normal, axis), glm::vec3(1.0f, 0.0f, 0.0f));
}

/// Calculate the normals of the vertices that have none, from the area-weighted normals of their triangles. A
/// triangle (a, b, c) faces along cross(b - a, c - a), because front faces are clockwise in the space of the game.
void CalculateNormals(RuntimeMesh& out, const std::vector<bool>& hasNormal)
{
	std::vector<glm::vec3> sums(out.vertices.size(), glm::vec3(0.0f));
	for (const auto& triangles : out.subMeshTriangles)
	{
		for (size_t i = 0; i + 2 < triangles.size(); i += 3)
		{
			const auto a = ToVec(out.vertices[triangles[i]]);
			const auto b = ToVec(out.vertices[triangles[i + 1]]);
			const auto c = ToVec(out.vertices[triangles[i + 2]]);
			const auto faceNormal = glm::cross(b - a, c - a);
			for (size_t k = 0; k < 3; ++k)
			{
				sums[triangles[i + k]] += faceNormal;
			}
		}
	}
	for (size_t v = 0; v < out.vertices.size(); ++v)
	{
		if (!hasNormal[v])
		{
			out.normals[v] = ToArray(NormaliseOr(sums[v], glm::vec3(0.0f, 1.0f, 0.0f)));
		}
	}
}

/// Calculate the tangents of the vertices that have none, from the texture coordinates of their triangles.
void CalculateTangents(RuntimeMesh& out, const std::vector<bool>& hasTangent)
{
	std::vector<glm::vec3> uSums(out.vertices.size(), glm::vec3(0.0f));
	std::vector<glm::vec3> vSums(out.vertices.size(), glm::vec3(0.0f));
	if (!out.uv0.empty())
	{
		for (const auto& triangles : out.subMeshTriangles)
		{
			for (size_t i = 0; i + 2 < triangles.size(); i += 3)
			{
				const std::array corners {triangles[i], triangles[i + 1], triangles[i + 2]};
				const auto p0 = ToVec(out.vertices[corners[0]]);
				const auto edge1 = ToVec(out.vertices[corners[1]]) - p0;
				const auto edge2 = ToVec(out.vertices[corners[2]]) - p0;
				const auto& uv0 = out.uv0[corners[0]];
				const auto& uv1 = out.uv0[corners[1]];
				const auto& uv2 = out.uv0[corners[2]];
				const float du1 = uv1[0] - uv0[0];
				const float dv1 = uv1[1] - uv0[1];
				const float du2 = uv2[0] - uv0[0];
				const float dv2 = uv2[1] - uv0[1];
				const float area = du1 * dv2 - du2 * dv1;
				if (std::abs(area) < 1.0e-20f)
				{
					continue;
				}
				const float r = 1.0f / area;
				const auto uDirection = (edge1 * dv2 - edge2 * dv1) * r;
				const auto vDirection = (edge2 * du1 - edge1 * du2) * r;
				for (const auto corner : corners)
				{
					uSums[corner] += uDirection;
					vSums[corner] += vDirection;
				}
			}
		}
	}
	for (size_t v = 0; v < out.vertices.size(); ++v)
	{
		if (hasTangent[v])
		{
			continue;
		}
		const auto normal = ToVec(out.normals[v]);
		const auto tangent = NormaliseOr(uSums[v] - normal * glm::dot(normal, uSums[v]), AnyTangent(normal));
		const float w = glm::dot(glm::cross(normal, tangent), vSums[v]) < 0.0f ? -1.0f : 1.0f;
		out.tangents[v] = {tangent.x, tangent.y, tangent.z, w};
	}
}

/// Return the index of the sub-mesh of a material. Add a sub-mesh for a material that has none.
[[nodiscard]] size_t SubMeshOf(RuntimeMesh& out, int32_t material)
{
	const auto found = std::ranges::find(out.subMeshMaterials, material);
	if (found != out.subMeshMaterials.end())
	{
		return static_cast<size_t>(found - out.subMeshMaterials.begin());
	}
	out.subMeshMaterials.push_back(material);
	out.subMeshTriangles.emplace_back();
	return out.subMeshMaterials.size() - 1;
}

[[nodiscard]] Result<void> AppendMesh(const mesh::Model& model, const PlacedMesh& placed, RuntimeMesh& out,
                                      std::vector<bool>& hasNormal, std::vector<bool>& hasTangent)
{
	const auto& source = *placed.mesh;
	const auto base = out.vertices.size();
	const auto count = source.positions.size();
	if (base + count > std::numeric_limits<uint32_t>::max())
	{
		return MakeError("the model has too many vertices");
	}
	const glm::mat3 linear(placed.transform);
	const float determinant = glm::determinant(linear);
	const float handedness = determinant < 0.0f ? -1.0f : 1.0f;
	// The inverse transpose turns normals. A matrix with no inverse gives values that are not finite, and then the
	// normal gets the fallback.
	const glm::mat3 normalMatrix = glm::transpose(glm::inverse(linear));

	for (size_t v = 0; v < count; ++v)
	{
		const auto position = placed.transform * glm::vec4(ToVec(source.positions[v]), 1.0f);
		out.vertices.push_back({position.x, position.y, position.z});

		const bool normal = source.normals.size() == count;
		const auto turnedNormal = normal ? NormaliseOr(normalMatrix * ToVec(source.normals[v]), glm::vec3(0.0f, 1.0f, 0.0f))
		                                 : glm::vec3(0.0f, 1.0f, 0.0f);
		out.normals.push_back(ToArray(turnedNormal));
		hasNormal.push_back(normal);

		const bool tangent = normal && source.tangents.size() == count;
		if (tangent)
		{
			const auto& t = source.tangents[v];
			const auto turned = NormaliseOr(linear * glm::vec3(t[0], t[1], t[2]), AnyTangent(turnedNormal));
			out.tangents.push_back({turned.x, turned.y, turned.z, (t[3] < 0.0f ? -1.0f : 1.0f) * handedness});
		}
		else
		{
			out.tangents.push_back({1.0f, 0.0f, 0.0f, 1.0f});
		}
		hasTangent.push_back(tangent);
	}

	const auto copySet = [&](const std::vector<std::array<float, 2>>& from, std::vector<std::array<float, 2>>& to) {
		if (from.size() != count && to.empty())
		{
			return;
		}
		to.resize(base, {0.0f, 0.0f});
		if (from.size() == count)
		{
			to.insert(to.end(), from.begin(), from.end());
		}
		else
		{
			to.resize(base + count, {0.0f, 0.0f});
		}
	};
	copySet(source.texCoords[0], out.uv0);
	copySet(source.texCoords[1], out.uv1);
	if (source.colours.size() == count || !out.colours.empty())
	{
		out.colours.resize(base, {1.0f, 1.0f, 1.0f, 1.0f});
		if (source.colours.size() == count)
		{
			out.colours.insert(out.colours.end(), source.colours.begin(), source.colours.end());
		}
		else
		{
			out.colours.resize(base + count, {1.0f, 1.0f, 1.0f, 1.0f});
		}
	}

	for (size_t s = 0; s < source.subMeshes.size(); ++s)
	{
		const auto& indices = source.subMeshes[s].indices;
		if (indices.size() % 3 != 0)
		{
			return MakeError("the mesh \"{}\" has a sub-mesh with {} indices, which do not make full triangles", source.name,
			                 indices.size());
		}
		std::optional<size_t> material;
		if (s < placed.instance->materials.size())
		{
			material = placed.instance->materials[s];
		}
		if (material && *material >= model.materials.size())
		{
			return MakeError("the mesh \"{}\" uses the material {}, which does not exist", source.name, *material);
		}
		auto& triangles = out.subMeshTriangles[SubMeshOf(out, material ? static_cast<int32_t>(*material) : -1)];
		for (size_t i = 0; i < indices.size(); i += 3)
		{
			std::array corner {indices[i], indices[i + 1], indices[i + 2]};
			if (std::ranges::any_of(corner, [count](uint32_t index) { return index >= count; }))
			{
				return MakeError("the mesh \"{}\" has an index out of range", source.name);
			}
			if (determinant < 0.0f)
			{
				std::swap(corner[1], corner[2]);
			}
			for (const auto index : corner)
			{
				triangles.push_back(static_cast<uint32_t>(base + index));
			}
		}
	}
	return {};
}

/// Pad an array that a later mesh started, so that it has one item for each vertex.
template <typename T>
void PadToCount(std::vector<T>& values, size_t count, const T& fill)
{
	if (!values.empty())
	{
		values.resize(count, fill);
	}
}

void CalculateBounds(RuntimeMesh& out)
{
	glm::vec3 low(std::numeric_limits<float>::max());
	glm::vec3 high(std::numeric_limits<float>::lowest());
	for (const auto& vertex : out.vertices)
	{
		low = glm::min(low, ToVec(vertex));
		high = glm::max(high, ToVec(vertex));
	}
	out.boundsCentre = ToArray((low + high) * 0.5f);
	out.boundsExtents = ToArray((high - low) * 0.5f);
}

[[nodiscard]] Result<std::vector<std::byte>> EncodeImage(const mesh::Model& model, size_t image)
{
	if (image >= model.images.size())
	{
		return MakeError("the image {} does not exist", image);
	}
	return gltf::EncodePng(model.images[image]);
}

} // namespace

std::array<float, 3> BoundsSize(const RuntimeMesh& mesh)
{
	return {mesh.boundsExtents[0] * 2.0f, mesh.boundsExtents[1] * 2.0f, mesh.boundsExtents[2] * 2.0f};
}

Result<float> ScaleForSize(const std::array<float, 3>& size, SizeAxis axis, float metres)
{
	if (!std::isfinite(metres) || metres <= 0.0f)
	{
		return MakeError("the target size must be more than 0 metres");
	}
	float side = 0.0f;
	switch (axis)
	{
	case SizeAxis::Longest:
		side = std::max({size[0], size[1], size[2]});
		break;
	case SizeAxis::X:
		side = size[0];
		break;
	case SizeAxis::Y:
		side = size[1];
		break;
	case SizeAxis::Z:
		side = size[2];
		break;
	}
	if (!std::isfinite(side) || side <= 0.0f)
	{
		return MakeError("the model has no length on the side that the size rule measures");
	}
	return metres / side;
}

Result<RuntimeMesh> MakeRuntimeMesh(const mesh::Model& model, const RuntimeMeshOptions& options)
{
	if (!std::isfinite(options.scale) || options.scale <= 0.0f)
	{
		return MakeError("the scale must be more than 0");
	}
	std::vector<PlacedMesh> placed;
	// A turn of -90 degrees about X takes +Z to +Y and keeps the order of the triangles.
	const auto rootTransform = options.up == RuntimeUpAxis::Z
	                               ? glm::rotate(glm::mat4(1.0f), glm::radians(-90.0f), glm::vec3(1.0f, 0.0f, 0.0f))
	                               : glm::mat4(1.0f);
	for (const auto root : model.roots)
	{
		if (auto result = CollectMeshes(model, options, root, rootTransform, 0, placed); !result)
		{
			return result.GetError();
		}
	}
	if (placed.empty())
	{
		return MakeError("the model has no node with a mesh");
	}

	RuntimeMesh out;
	out.name = placed.front().mesh->name;
	std::vector<bool> hasNormal;
	std::vector<bool> hasTangent;
	for (const auto& item : placed)
	{
		if (auto result = AppendMesh(model, item, out, hasNormal, hasTangent); !result)
		{
			return result.GetError();
		}
	}
	const auto count = out.vertices.size();
	if (count == 0)
	{
		return MakeError("the model has no vertices");
	}
	PadToCount(out.uv0, count, {0.0f, 0.0f});
	PadToCount(out.uv1, count, {0.0f, 0.0f});
	PadToCount(out.colours, count, {1.0f, 1.0f, 1.0f, 1.0f});

	CalculateBounds(out);
	glm::vec3 pivot(0.0f);
	const auto centre = ToVec(out.boundsCentre);
	switch (options.pivot)
	{
	case RuntimePivot::BottomCentre:
		pivot = {centre.x, centre.y - out.boundsExtents[1], centre.z};
		break;
	case RuntimePivot::Centre:
		pivot = centre;
		break;
	case RuntimePivot::Origin:
		break;
	case RuntimePivot::Explicit:
		pivot = ToVec(options.pivotPoint);
		break;
	}
	for (auto& vertex : out.vertices)
	{
		vertex = ToArray((ToVec(vertex) - pivot) * options.scale);
	}
	CalculateBounds(out);

	if (std::ranges::find(hasNormal, false) != hasNormal.end())
	{
		CalculateNormals(out, hasNormal);
	}
	if (std::ranges::find(hasTangent, false) != hasTangent.end())
	{
		CalculateTangents(out, hasTangent);
	}
	out.index32 = count > k_MaxIndex16Vertices;
	if (auto check = CheckRuntimeMesh(out); !check)
	{
		return check.GetError();
	}
	return out;
}

mesh::Image MakeMaskImage(const mesh::Image& occlusionRoughnessMetallic, float metallic, float roughness)
{
	const auto& source = occlusionRoughnessMetallic;
	mesh::Image mask {.name = source.name + "_Mask", .width = source.width, .height = source.height, .pixels = {}};
	mask.pixels.resize(source.pixels.size());
	const auto channel = [](float value) { return static_cast<uint8_t>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f)); };
	for (size_t i = 0; i + 3 < source.pixels.size(); i += 4)
	{
		const float occlusion = source.pixels[i] / 255.0f;
		const float pixelRoughness = source.pixels[i + 1] / 255.0f * roughness;
		const float pixelMetallic = source.pixels[i + 2] / 255.0f * metallic;
		mask.pixels[i] = channel(pixelMetallic);
		mask.pixels[i + 1] = channel(occlusion);
		mask.pixels[i + 2] = 0;
		mask.pixels[i + 3] = channel(1.0f - pixelRoughness);
	}
	return mask;
}

Result<std::vector<RuntimeMaterial>> MakeRuntimeMaterials(const mesh::Model& model)
{
	std::vector<RuntimeMaterial> materials;
	materials.reserve(model.materials.size());
	for (const auto& material : model.materials)
	{
		RuntimeMaterial out {
		    .name = material.name,
		    .baseColour = material.baseColour,
		    .metallic = material.metallic,
		    .smoothness = 1.0f - material.roughness,
		    .emissive = material.emissive,
		    .alphaMode = material.alphaMode,
		    .alphaCutoff = material.alphaCutoff,
		    .doubleSided = material.doubleSided,
		    .baseColourPng = {},
		    .baseColourTransform = {},
		    .normalPng = {},
		    .maskPng = {},
		};
		if (material.baseColourTexture)
		{
			auto png = EncodeImage(model, material.baseColourTexture->image);
			if (!png)
			{
				return MakeError("material \"{}\": {}", material.name, png.GetError().message);
			}
			out.baseColourPng = std::move(*png);
			out.baseColourTransform = material.baseColourTexture->transform;
		}
		if (material.normalTexture)
		{
			if (material.normalTexture->image >= model.images.size())
			{
				return MakeError("material \"{}\": the image {} does not exist", material.name, material.normalTexture->image);
			}
			auto normal = model.images[material.normalTexture->image];
			for (size_t i = 3; i < normal.pixels.size(); i += 4)
			{
				normal.pixels[i] = 255;
			}
			auto png = gltf::EncodePng(normal);
			if (!png)
			{
				return MakeError("material \"{}\": {}", material.name, png.GetError().message);
			}
			out.normalPng = std::move(*png);
		}
		if (material.occlusionRoughnessMetallicTexture)
		{
			const auto image = material.occlusionRoughnessMetallicTexture->image;
			if (image >= model.images.size())
			{
				return MakeError("material \"{}\": the image {} does not exist", material.name, image);
			}
			auto png = gltf::EncodePng(MakeMaskImage(model.images[image], material.metallic, material.roughness));
			if (!png)
			{
				return MakeError("material \"{}\": {}", material.name, png.GetError().message);
			}
			out.maskPng = std::move(*png);
		}
		materials.push_back(std::move(out));
	}
	return materials;
}

} // namespace moa::unitymesh
