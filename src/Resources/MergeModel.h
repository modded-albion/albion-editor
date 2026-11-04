/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>

#include <optional>
#include <vector>

#include <moa/mesh/Model.h>

namespace moa::resources
{

/// The meshes of a model in one mesh, in the space of the model.
struct MergedMesh
{
	/// One sub-mesh for each material. The mesh always has normals, tangents and the first texture coordinates.
	mesh::Mesh mesh;
	/// The material of each sub-mesh, or no value for the default material.
	std::vector<std::optional<size_t>> materials;
};

/// Put the meshes of all the nodes of a model in one mesh. Each node transform goes into the vertices, and the
/// triangles of the same material go into one sub-mesh. Then one GPU buffer and one draw for each material can show
/// the full model.
[[nodiscard]] MergedMesh MergeModelMeshes(const mesh::Model& model);

} // namespace moa::resources
