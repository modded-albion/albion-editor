/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/unitymesh/BuiltinMesh.h"

#include <cmath>

#include <array>
#include <numbers>

namespace moa::unitymesh
{

namespace
{
using Vec2 = std::array<float, 2>;
using Vec3 = std::array<float, 3>;

constexpr size_t k_RoundSegments = 24; // The segments around the axis of a round mesh.
constexpr size_t k_SphereRings = 16;   // The rings from pole to pole of a sphere.
constexpr size_t k_CapsuleRings = 8;   // The rings of each half sphere of a capsule.
constexpr float k_Radius = 0.5f;
constexpr float k_TwoPi = 2.0f * std::numbers::pi_v<float>;

[[nodiscard]] Vec3 Sub(const Vec3& a, const Vec3& b)
{
	return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}

[[nodiscard]] Vec3 Cross(const Vec3& a, const Vec3& b)
{
	return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

[[nodiscard]] float Dot(const Vec3& a, const Vec3& b)
{
	return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

[[nodiscard]] Vec3 Normalize(const Vec3& v)
{
	const float length = std::sqrt(Dot(v, v));
	if (length <= 0.0f)
	{
		return {0.0f, 0.0f, 0.0f};
	}
	return {v[0] / length, v[1] / length, v[2] / length};
}

/// Collects vertices and triangles of one sub-mesh.
class Builder
{
public:
	explicit Builder(std::string name) { _mesh.name = std::move(name); }

	uint32_t Vertex(const Vec3& position, const Vec3& normal, const Vec2& texCoord)
	{
		_mesh.positions.push_back(position);
		_mesh.normals.push_back(normal);
		_mesh.texCoords[0].push_back(texCoord);
		return static_cast<uint32_t>(_mesh.positions.size() - 1);
	}

	/// Add a triangle that faces to the side of its vertex normals. Unity sees a triangle (a, b, c) as a front face
	/// when cross(b - a, c - a) points to the viewer.
	void Triangle(uint32_t a, uint32_t b, uint32_t c)
	{
		const auto& pa = _mesh.positions[a];
		const auto face = Cross(Sub(_mesh.positions[b], pa), Sub(_mesh.positions[c], pa));
		const auto& na = _mesh.normals[a];
		const auto& nb = _mesh.normals[b];
		const auto& nc = _mesh.normals[c];
		const Vec3 normal {na[0] + nb[0] + nc[0], na[1] + nb[1] + nc[1], na[2] + nb[2] + nc[2]};
		if (Dot(face, face) <= 0.0f)
		{
			return; // A triangle with no area, at a pole.
		}
		auto& indices = _indices;
		if (Dot(face, normal) >= 0.0f)
		{
			indices.insert(indices.end(), {a, b, c});
		}
		else
		{
			indices.insert(indices.end(), {a, c, b});
		}
	}

	/// Add the two triangles of a quad with the corners in order around its edge.
	void Quad(uint32_t a, uint32_t b, uint32_t c, uint32_t d)
	{
		Triangle(a, b, c);
		Triangle(a, c, d);
	}

	mesh::Mesh Finish()
	{
		AddTangents();
		_mesh.subMeshes.push_back({.indices = std::move(_indices)});
		return std::move(_mesh);
	}

private:
	/// Give each vertex the direction in which the first texture coordinate increases, at right angles to the normal.
	void AddTangents()
	{
		const auto count = _mesh.positions.size();
		std::vector<Vec3> uDirections(count, Vec3 {0.0f, 0.0f, 0.0f});
		std::vector<Vec3> vDirections(count, Vec3 {0.0f, 0.0f, 0.0f});
		const auto& uv = _mesh.texCoords[0];
		for (size_t i = 0; i + 2 < _indices.size(); i += 3)
		{
			const std::array corners {_indices[i], _indices[i + 1], _indices[i + 2]};
			const auto e1 = Sub(_mesh.positions[corners[1]], _mesh.positions[corners[0]]);
			const auto e2 = Sub(_mesh.positions[corners[2]], _mesh.positions[corners[0]]);
			const float du1 = uv[corners[1]][0] - uv[corners[0]][0];
			const float dv1 = uv[corners[1]][1] - uv[corners[0]][1];
			const float du2 = uv[corners[2]][0] - uv[corners[0]][0];
			const float dv2 = uv[corners[2]][1] - uv[corners[0]][1];
			const float determinant = du1 * dv2 - du2 * dv1;
			if (std::abs(determinant) < 1e-12f)
			{
				continue;
			}
			const float r = 1.0f / determinant;
			const Vec3 u {(e1[0] * dv2 - e2[0] * dv1) * r, (e1[1] * dv2 - e2[1] * dv1) * r, (e1[2] * dv2 - e2[2] * dv1) * r};
			const Vec3 v {(e2[0] * du1 - e1[0] * du2) * r, (e2[1] * du1 - e1[1] * du2) * r, (e2[2] * du1 - e1[2] * du2) * r};
			for (const auto corner : corners)
			{
				for (size_t axis = 0; axis < 3; ++axis)
				{
					uDirections[corner][axis] += u[axis];
					vDirections[corner][axis] += v[axis];
				}
			}
		}
		_mesh.tangents.reserve(count);
		for (size_t i = 0; i < count; ++i)
		{
			const auto& n = _mesh.normals[i];
			const auto& t = uDirections[i];
			const float along = Dot(n, t);
			auto tangent = Normalize({t[0] - n[0] * along, t[1] - n[1] * along, t[2] - n[2] * along});
			if (Dot(tangent, tangent) == 0.0f)
			{
				// No texture direction here: take any direction at right angles to the normal.
				tangent = Normalize(Cross(std::abs(n[1]) < 0.9f ? Vec3 {0.0f, 1.0f, 0.0f} : Vec3 {1.0f, 0.0f, 0.0f}, n));
			}
			const float sign = Dot(Cross(n, tangent), vDirections[i]) < 0.0f ? -1.0f : 1.0f;
			_mesh.tangents.push_back({tangent[0], tangent[1], tangent[2], sign});
		}
	}

	mesh::Mesh _mesh;
	std::vector<uint32_t> _indices;
};

mesh::Mesh MakeCube()
{
	Builder builder("Cube");
	// Each face: the normal, then the directions of u and v on the face.
	constexpr std::array<std::array<Vec3, 3>, 6> k_Faces {{
	    {{{0.0f, 0.0f, -1.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}}},
	    {{{0.0f, 0.0f, 1.0f}, {-1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}}},
	    {{{1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f}}},
	    {{{-1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f, 0.0f}}},
	    {{{0.0f, 1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}}},
	    {{{0.0f, -1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}}},
	}};
	for (const auto& [normal, u, v] : k_Faces)
	{
		std::array<uint32_t, 4> corners {};
		constexpr std::array<Vec2, 4> k_Corners {{{0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}}};
		for (size_t i = 0; i < 4; ++i)
		{
			const float su = k_Corners[i][0] - 0.5f;
			const float sv = k_Corners[i][1] - 0.5f;
			Vec3 position {};
			for (size_t axis = 0; axis < 3; ++axis)
			{
				position[axis] = normal[axis] * 0.5f + u[axis] * su + v[axis] * sv;
			}
			corners[i] = builder.Vertex(position, normal, k_Corners[i]);
		}
		builder.Quad(corners[0], corners[1], corners[2], corners[3]);
	}
	return builder.Finish();
}

/// Add a grid of vertices on a flat rectangle and its triangles. `origin` is the corner at texture coordinate (0, 0).
void AddGrid(Builder& builder, const Vec3& origin, const Vec3& uEdge, const Vec3& vEdge, const Vec3& normal, size_t cells)
{
	std::vector<uint32_t> vertices;
	vertices.reserve((cells + 1) * (cells + 1));
	for (size_t row = 0; row <= cells; ++row)
	{
		for (size_t column = 0; column <= cells; ++column)
		{
			const float u = static_cast<float>(column) / static_cast<float>(cells);
			const float v = static_cast<float>(row) / static_cast<float>(cells);
			const Vec3 position {origin[0] + uEdge[0] * u + vEdge[0] * v, origin[1] + uEdge[1] * u + vEdge[1] * v,
			                     origin[2] + uEdge[2] * u + vEdge[2] * v};
			vertices.push_back(builder.Vertex(position, normal, {u, v}));
		}
	}
	const auto at = [&](size_t row, size_t column) { return vertices[row * (cells + 1) + column]; };
	for (size_t row = 0; row < cells; ++row)
	{
		for (size_t column = 0; column < cells; ++column)
		{
			builder.Quad(at(row, column), at(row, column + 1), at(row + 1, column + 1), at(row + 1, column));
		}
	}
}

mesh::Mesh MakePlane()
{
	Builder builder("Plane");
	AddGrid(builder, {5.0f, 0.0f, 5.0f}, {-10.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -10.0f}, {0.0f, 1.0f, 0.0f}, 10);
	return builder.Finish();
}

mesh::Mesh MakeQuad()
{
	Builder builder("Quad");
	AddGrid(builder, {-0.5f, -0.5f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, 1);
	return builder.Finish();
}

/// Add rings of vertices around the Y axis. Each ring is a height, a radius and a normal direction in the plane of
/// the axis (the radial part and the Y part). Neighbouring rings make a band of quads.
struct Ring
{
	float y = 0.0f;
	float radius = 0.0f;
	float normalRadial = 1.0f;
	float normalY = 0.0f;
	float v = 0.0f;
};

void AddRevolution(Builder& builder, const std::vector<Ring>& rings)
{
	std::vector<uint32_t> previous;
	for (const auto& ring : rings)
	{
		std::vector<uint32_t> current;
		current.reserve(k_RoundSegments + 1);
		for (size_t segment = 0; segment <= k_RoundSegments; ++segment)
		{
			const float u = static_cast<float>(segment) / static_cast<float>(k_RoundSegments);
			const float angle = u * k_TwoPi;
			const float x = std::cos(angle);
			const float z = std::sin(angle);
			current.push_back(builder.Vertex({x * ring.radius, ring.y, z * ring.radius},
			                                 Normalize({x * ring.normalRadial, ring.normalY, z * ring.normalRadial}),
			                                 {u, ring.v}));
		}
		if (!previous.empty())
		{
			for (size_t segment = 0; segment < k_RoundSegments; ++segment)
			{
				builder.Quad(previous[segment], previous[segment + 1], current[segment + 1], current[segment]);
			}
		}
		previous = std::move(current);
	}
}

/// Add a flat disc that closes a round mesh at a height, with the normal up or down.
void AddCap(Builder& builder, float y, float normalY)
{
	const auto centre = builder.Vertex({0.0f, y, 0.0f}, {0.0f, normalY, 0.0f}, {0.5f, 0.5f});
	std::vector<uint32_t> edge;
	for (size_t segment = 0; segment <= k_RoundSegments; ++segment)
	{
		const float angle = static_cast<float>(segment) / static_cast<float>(k_RoundSegments) * k_TwoPi;
		const float x = std::cos(angle);
		const float z = std::sin(angle);
		edge.push_back(
		    builder.Vertex({x * k_Radius, y, z * k_Radius}, {0.0f, normalY, 0.0f}, {0.5f + x * 0.5f, 0.5f + z * 0.5f}));
	}
	for (size_t segment = 0; segment < k_RoundSegments; ++segment)
	{
		builder.Triangle(centre, edge[segment], edge[segment + 1]);
	}
}

/// The rings of a half sphere of radius 0.5 around a centre height, from the equator to the pole (up or down).
void AddHalfSphereRings(std::vector<Ring>& rings, float centreY, float direction, size_t count, float vEquator, float vPole,
                        bool withEquator)
{
	for (size_t i = withEquator ? 0 : 1; i <= count; ++i)
	{
		const float t = static_cast<float>(i) / static_cast<float>(count);
		const float angle = t * std::numbers::pi_v<float> * 0.5f;
		rings.push_back({.y = centreY + direction * std::sin(angle) * k_Radius,
		                 .radius = std::cos(angle) * k_Radius,
		                 .normalRadial = std::cos(angle),
		                 .normalY = direction * std::sin(angle),
		                 .v = vEquator + (vPole - vEquator) * t});
	}
}

mesh::Mesh MakeSphere()
{
	Builder builder("Sphere");
	std::vector<Ring> rings;
	for (size_t i = 0; i <= k_SphereRings; ++i)
	{
		const float t = static_cast<float>(i) / static_cast<float>(k_SphereRings);
		const float angle = (t - 0.5f) * std::numbers::pi_v<float>;
		rings.push_back({.y = std::sin(angle) * k_Radius,
		                 .radius = std::cos(angle) * k_Radius,
		                 .normalRadial = std::cos(angle),
		                 .normalY = std::sin(angle),
		                 .v = t});
	}
	AddRevolution(builder, rings);
	return builder.Finish();
}

mesh::Mesh MakeCylinder()
{
	Builder builder("Cylinder");
	AddRevolution(builder, {{.y = -1.0f, .radius = k_Radius, .normalRadial = 1.0f, .normalY = 0.0f, .v = 0.0f},
	                        {.y = 1.0f, .radius = k_Radius, .normalRadial = 1.0f, .normalY = 0.0f, .v = 1.0f}});
	AddCap(builder, 1.0f, 1.0f);
	AddCap(builder, -1.0f, -1.0f);
	return builder.Finish();
}

mesh::Mesh MakeCapsule()
{
	Builder builder("Capsule");
	constexpr float k_HalfStraight = 1.0f - k_Radius;
	std::vector<Ring> lower;
	AddHalfSphereRings(lower, -k_HalfStraight, -1.0f, k_CapsuleRings, 0.25f, 0.0f, true);
	std::vector<Ring> rings(lower.rbegin(), lower.rend());
	AddHalfSphereRings(rings, k_HalfStraight, 1.0f, k_CapsuleRings, 0.75f, 1.0f, true);
	AddRevolution(builder, rings);
	return builder.Finish();
}

} // namespace

std::optional<BuiltinMesh> FindBuiltinMesh(int64_t pathId)
{
	switch (pathId)
	{
	case 10202:
		return BuiltinMesh::Cube;
	case 10206:
		return BuiltinMesh::Cylinder;
	case 10207:
		return BuiltinMesh::Sphere;
	case 10208:
		return BuiltinMesh::Capsule;
	case 10209:
		return BuiltinMesh::Plane;
	case 10210:
		return BuiltinMesh::Quad;
	default:
		return std::nullopt;
	}
}

mesh::Mesh MakeBuiltinMesh(BuiltinMesh which)
{
	switch (which)
	{
	case BuiltinMesh::Cube:
		return MakeCube();
	case BuiltinMesh::Cylinder:
		return MakeCylinder();
	case BuiltinMesh::Sphere:
		return MakeSphere();
	case BuiltinMesh::Capsule:
		return MakeCapsule();
	case BuiltinMesh::Plane:
		return MakePlane();
	case BuiltinMesh::Quad:
		return MakeQuad();
	}
	return MakeCube();
}

} // namespace moa::unitymesh
