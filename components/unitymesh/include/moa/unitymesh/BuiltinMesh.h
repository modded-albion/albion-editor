/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstdint>

#include <optional>
#include <string_view>

#include <moa/mesh/Mesh.h>

namespace moa::unitymesh
{

/// The meshes that Unity keeps in its own resources file. The game data does not hold them: renderers point to them
/// through the external file "Library/unity default resources".
enum class BuiltinMesh : uint8_t
{
	Cube,     ///< 1 x 1 x 1, at the origin.
	Cylinder, ///< Radius 0.5, from y = -1 to y = 1, with caps.
	Sphere,   ///< Radius 0.5.
	Capsule,  ///< Radius 0.5, from y = -1 to y = 1.
	Plane,    ///< 10 x 10 on the XZ plane, faces up, 11 x 11 vertices.
	Quad,     ///< 1 x 1 on the XY plane, faces to -Z.
};

/// The name of the external file that holds the built-in meshes.
constexpr std::string_view k_BuiltinResourcesPath = "Library/unity default resources";

/// Return the built-in mesh that a path identifier in the built-in resources file names, or an empty value.
[[nodiscard]] std::optional<BuiltinMesh> FindBuiltinMesh(int64_t pathId);

/// Make a built-in mesh in the space of the game, with normals, tangents and texture coordinates. The front faces
/// have the winding of Unity.
[[nodiscard]] mesh::Mesh MakeBuiltinMesh(BuiltinMesh which);

} // namespace moa::unitymesh
