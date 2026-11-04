/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>

#include <span>
#include <string>
#include <vector>

#include <moa/common/Result.h>
#include <moa/mesh/Mesh.h>

#include "UnityMesh.h"

namespace moa::unitymesh
{

/// Write a Mesh object: the inverse of `ReadMeshAsset`. The parts that the tools do not change come from `asset.raw`,
/// so a mesh that the reader read gives the same bytes again.
[[nodiscard]] std::vector<std::byte> WriteMeshAsset(const MeshAsset& asset);

/// Encode the vertices of a neutral mesh with the channels of `layout`. `base` can hold vertex data with the same
/// layout and vertex count: then the components that the neutral mesh does not hold keep their values from `base`.
/// Without `base`, those components are zero, a missing tangent is (1, 0, 0, 1), and a missing colour is white.
[[nodiscard]] Result<std::vector<std::byte>> EncodeVertices(const mesh::Mesh& mesh, const MeshAsset& layout,
                                                            std::span<const std::byte> base = {});

struct ReplaceOptions
{
	/// Remove the blend shapes and the skin of the original mesh. Without it, a mesh with blend shapes or a skin is
	/// refused, because they refer to the old vertices.
	bool dropSkinAndShapes = false;
};

/// Make a Mesh object with the geometry of `replacement` and the vertex layout, name and settings of `original`. The
/// vertex data is in the object (no stream file). The bounds come from the new vertices, and the baked collision
/// meshes are removed, because they belong to the old geometry. `warnings` gets the attributes that the layout does
/// not have room for, and the attributes that the layout needs but `replacement` does not have.
[[nodiscard]] Result<MeshAsset> ReplaceGeometry(const MeshAsset& original, const mesh::Mesh& replacement,
                                                const ReplaceOptions& options, std::vector<std::string>* warnings = nullptr);

} // namespace moa::unitymesh
