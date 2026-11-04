/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "MergeModel.h"

#include <algorithm>
#include <limits>

#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/mat3x3.hpp>
#include <glm/mat4x4.hpp>
#include <glm/matrix.hpp>

namespace moa::resources
{

namespace
{
[[nodiscard]] glm::vec3 ToVec(const std::array<float, 3>& value)
{
	return {value[0], value[1], value[2]};
}

/// Make the normal of each vertex from the triangles that use it, for a mesh that has no normals.
[[nodiscard]] std::vector<glm::vec3> NormalsFromTriangles(const mesh::Mesh& source)
{
	std::vector<glm::vec3> normals(source.positions.size(), glm::vec3(0.0f));
	for (const auto& subMesh : source.subMeshes)
	{
		for (size_t i = 0; i + 2 < subMesh.indices.size(); i += 3)
		{
			const auto a = subMesh.indices[i];
			const auto b = subMesh.indices[i + 1];
			const auto c = subMesh.indices[i + 2];
			if (a >= normals.size() || b >= normals.size() || c >= normals.size())
			{
				continue;
			}
			const auto pa = ToVec(source.positions[a]);
			const auto face = glm::cross(ToVec(source.positions[b]) - pa, ToVec(source.positions[c]) - pa);
			normals[a] += face;
			normals[b] += face;
			normals[c] += face;
		}
	}
	for (auto& normal : normals)
	{
		const float length = glm::length(normal);
		normal = length > 0.0f ? normal / length : glm::vec3(0.0f, 1.0f, 0.0f);
	}
	return normals;
}

/// Add one mesh at a transform to the merged mesh.
void AddMesh(MergedMesh& merged, const mesh::Mesh& source, const mesh::MeshInstance& instance, const glm::mat4& transform)
{
	const auto count = source.positions.size();
	auto& target = merged.mesh;
	const auto first = target.positions.size();
	if (count == 0 || first + count > std::numeric_limits<uint32_t>::max())
	{
		return;
	}
	const glm::mat3 linear(transform);
	const glm::mat3 normalMatrix = glm::transpose(glm::inverse(linear));
	// A mirror turns the bitangent the other way.
	const float handedness = glm::determinant(linear) < 0.0f ? -1.0f : 1.0f;
	const auto madeNormals = source.normals.size() == count ? std::vector<glm::vec3> {} : NormalsFromTriangles(source);
	const auto& uv = source.texCoords[0];
	for (size_t i = 0; i < count; ++i)
	{
		const auto position = glm::vec3(transform * glm::vec4(ToVec(source.positions[i]), 1.0f));
		target.positions.push_back({position.x, position.y, position.z});
		auto normal = normalMatrix * (madeNormals.empty() ? ToVec(source.normals[i]) : madeNormals[i]);
		const float length = glm::length(normal);
		normal = length > 0.0f ? normal / length : glm::vec3(0.0f, 1.0f, 0.0f);
		target.normals.push_back({normal.x, normal.y, normal.z});
		if (source.tangents.size() == count)
		{
			const auto& t = source.tangents[i];
			auto tangent = linear * glm::vec3(t[0], t[1], t[2]);
			const float tangentLength = glm::length(tangent);
			tangent = tangentLength > 0.0f ? tangent / tangentLength : glm::vec3(1.0f, 0.0f, 0.0f);
			target.tangents.push_back({tangent.x, tangent.y, tangent.z, t[3] * handedness});
		}
		else
		{
			target.tangents.push_back({1.0f, 0.0f, 0.0f, handedness});
		}
		target.texCoords[0].push_back(uv.size() == count ? uv[i] : std::array {0.0f, 0.0f});
	}

	for (size_t subMesh = 0; subMesh < source.subMeshes.size(); ++subMesh)
	{
		const auto material = subMesh < instance.materials.size() ? instance.materials[subMesh] : std::nullopt;
		auto found = std::ranges::find(merged.materials, material);
		if (found == merged.materials.end())
		{
			merged.materials.push_back(material);
			target.subMeshes.emplace_back();
			found = merged.materials.end() - 1;
		}
		auto& indices = target.subMeshes[static_cast<size_t>(found - merged.materials.begin())].indices;
		for (const auto index : source.subMeshes[subMesh].indices)
		{
			// An index outside the vertices would read outside the buffer. Use the first vertex for it.
			indices.push_back(static_cast<uint32_t>(first + (index < count ? index : 0)));
		}
	}
}
} // namespace

MergedMesh MergeModelMeshes(const mesh::Model& model)
{
	MergedMesh merged;
	std::vector<std::pair<size_t, glm::mat4>> stack;
	for (const auto root : model.roots)
	{
		stack.emplace_back(root, glm::mat4(1.0f));
	}
	while (!stack.empty())
	{
		const auto [index, parent] = stack.back();
		stack.pop_back();
		if (index >= model.nodes.size())
		{
			continue;
		}
		const auto& node = model.nodes[index];
		const glm::quat rotation(node.rotation[3], node.rotation[0], node.rotation[1], node.rotation[2]);
		const auto transform = parent * glm::translate(glm::mat4(1.0f), ToVec(node.translation)) * glm::mat4_cast(rotation) *
		                       glm::scale(glm::mat4(1.0f), ToVec(node.scale));
		if (node.mesh && node.mesh->mesh < model.meshes.size())
		{
			AddMesh(merged, model.meshes[node.mesh->mesh], *node.mesh, transform);
		}
		for (const auto child : node.children)
		{
			stack.emplace_back(child, transform);
		}
	}
	return merged;
}

} // namespace moa::resources
