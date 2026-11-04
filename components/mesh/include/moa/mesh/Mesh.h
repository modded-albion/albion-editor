/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstdint>

#include <array>
#include <string>
#include <vector>

namespace moa::mesh
{

constexpr size_t k_MaxTexCoordSets = 8;

/// One set of triangles that uses one material.
struct SubMesh
{
	std::vector<uint32_t> indices; ///< Three for each triangle, into the vertex arrays of the mesh.
};

/// A static mesh in the space of the game: left-handed, Y up, texture coordinate (0, 0) at the bottom left. The
/// readers and writers of other formats change the space at their border.
///
/// Every vertex array that is not empty has one item for each position.
struct Mesh
{
	std::string name;
	std::vector<std::array<float, 3>> positions;
	std::vector<std::array<float, 3>> normals;
	std::vector<std::array<float, 4>> tangents; ///< xyz and the sign of the bitangent in w.
	std::vector<std::array<float, 4>> colours;  ///< RGBA from 0 to 1.
	std::array<std::vector<std::array<float, 2>>, k_MaxTexCoordSets> texCoords;
	std::vector<SubMesh> subMeshes;

	[[nodiscard]] size_t VertexCount() const { return positions.size(); }
};

} // namespace moa::mesh
