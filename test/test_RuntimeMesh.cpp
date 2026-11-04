/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <cmath>
#include <cstddef>
#include <cstring>

#include <algorithm>
#include <array>
#include <filesystem>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include <gtest/gtest.h>
#include <moa/gltf/Gltf.h>
#include <moa/unityfs/AssetSet.h>
#include <moa/unityfs/Bundle.h>
#include <moa/unityfs/ByteSource.h>
#include <moa/unitymesh/RuntimeMesh.h>
#include <moa/unitymesh/RuntimeMeshFromModel.h>
#include <moa/unitymesh/UnityModel.h>

#include "TestData.h"

using namespace moa::unitymesh;

namespace
{

constexpr float k_Tolerance = 1.0e-5f;

/// A small mesh as the Unity reader gives it: a box corner of two quads with two materials, all vertex arrays.
moa::mesh::Mesh MakeUnityMesh()
{
	moa::mesh::Mesh mesh;
	mesh.name = "PickupTest";
	// A quad that faces -Z (clockwise from the front) and a quad on the top that faces +Y.
	mesh.positions = {{-0.5f, 0.0f, -0.5f}, {-0.5f, 1.0f, -0.5f}, {0.5f, 1.0f, -0.5f}, {0.5f, 0.0f, -0.5f},
	                  {-0.5f, 1.0f, -0.5f}, {-0.5f, 1.0f, 0.5f},  {0.5f, 1.0f, 0.5f},  {0.5f, 1.0f, -0.5f}};
	mesh.normals = {{0.0f, 0.0f, -1.0f}, {0.0f, 0.0f, -1.0f}, {0.0f, 0.0f, -1.0f}, {0.0f, 0.0f, -1.0f},
	                {0.0f, 1.0f, 0.0f},  {0.0f, 1.0f, 0.0f},  {0.0f, 1.0f, 0.0f},  {0.0f, 1.0f, 0.0f}};
	mesh.tangents = {{1.0f, 0.0f, 0.0f, -1.0f}, {1.0f, 0.0f, 0.0f, -1.0f}, {1.0f, 0.0f, 0.0f, -1.0f},
	                 {1.0f, 0.0f, 0.0f, -1.0f}, {1.0f, 0.0f, 0.0f, -1.0f}, {1.0f, 0.0f, 0.0f, -1.0f},
	                 {1.0f, 0.0f, 0.0f, -1.0f}, {1.0f, 0.0f, 0.0f, -1.0f}};
	mesh.texCoords[0] = {{0.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f},
	                     {0.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f}};
	mesh.subMeshes = {{{0, 1, 2, 0, 2, 3}}, {{4, 5, 6, 4, 6, 7}}};
	return mesh;
}

moa::mesh::Model MakeModel(moa::mesh::Mesh mesh, std::vector<std::optional<size_t>> materials)
{
	moa::mesh::Model model;
	model.meshes.push_back(std::move(mesh));
	model.materials.resize(2);
	model.materials[0].name = "Side";
	model.materials[1].name = "Top";
	moa::mesh::Node node;
	node.name = "PickupTest";
	node.mesh = moa::mesh::MeshInstance {.mesh = 0, .materials = std::move(materials)};
	model.nodes = {node};
	model.roots = {0};
	return model;
}

template <size_t N>
void ExpectNear(const std::vector<std::array<float, N>>& actual, const std::vector<std::array<float, N>>& expected)
{
	ASSERT_EQ(actual.size(), expected.size());
	for (size_t i = 0; i < actual.size(); ++i)
	{
		for (size_t k = 0; k < N; ++k)
		{
			EXPECT_NEAR(actual[i][k], expected[i][k], k_Tolerance) << "item " << i << ", component " << k;
		}
	}
}

/// Return the normal of the triangle as the game sees its front: cross(b - a, c - a), not normalised.
std::array<float, 3> FaceNormal(const RuntimeMesh& mesh, size_t subMesh, size_t triangle)
{
	const auto& t = mesh.subMeshTriangles[subMesh];
	const auto& a = mesh.vertices[t[triangle * 3]];
	const auto& b = mesh.vertices[t[triangle * 3 + 1]];
	const auto& c = mesh.vertices[t[triangle * 3 + 2]];
	const std::array e1 {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
	const std::array e2 {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
	return {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
}

} // namespace

TEST(RuntimeMesh, GlbRoundTripGivesTheUnityArrays)
{
	const auto source = MakeUnityMesh();
	const auto model = MakeModel(source, {0, 1});
	auto glb = moa::gltf::WriteModelGlb(model);
	ASSERT_TRUE(glb) << glb.GetError().message;
	auto read = moa::gltf::ReadModelGlb(*glb);
	ASSERT_TRUE(read) << read.GetError().message;

	auto mesh = MakeRuntimeMesh(
	    *read,
	    {.scale = 1.0f, .pivot = RuntimePivot::Origin, .pivotPoint = {}, .skipLowerDetail = true, .up = RuntimeUpAxis::Y});
	ASSERT_TRUE(mesh) << mesh.GetError().message;
	EXPECT_EQ(mesh->name, "PickupTest");
	ExpectNear(mesh->vertices, source.positions);
	ExpectNear(mesh->normals, source.normals);
	ExpectNear(mesh->tangents, source.tangents);
	ExpectNear(mesh->uv0, source.texCoords[0]);
	EXPECT_TRUE(mesh->uv1.empty());
	EXPECT_TRUE(mesh->colours.empty());
	EXPECT_FALSE(mesh->index32);
	ASSERT_EQ(mesh->subMeshTriangles.size(), 2u);
	EXPECT_EQ(mesh->subMeshTriangles[0], source.subMeshes[0].indices);
	EXPECT_EQ(mesh->subMeshTriangles[1], source.subMeshes[1].indices);
	EXPECT_EQ(mesh->subMeshMaterials, (std::vector<int32_t> {0, 1}));
	ExpectNear<3>({mesh->boundsCentre}, {{0.0f, 0.5f, 0.0f}});
	ExpectNear<3>({mesh->boundsExtents}, {{0.5f, 0.5f, 0.5f}});

	// The winding agrees with the normals: the front of each triangle is on the side of its vertex normals.
	const auto front = FaceNormal(*mesh, 0, 0);
	EXPECT_LT(front[2], 0.0f);
	EXPECT_GT(FaceNormal(*mesh, 1, 0)[1], 0.0f);
}

TEST(RuntimeMesh, CalculatesNormalsAndTangentsAsUnity)
{
	auto source = MakeUnityMesh();
	const auto expectedNormals = source.normals;
	const auto expectedTangents = source.tangents;
	source.normals.clear();
	source.tangents.clear();
	auto mesh = MakeRuntimeMesh(
	    MakeModel(source, {0, 1}),
	    {.scale = 1.0f, .pivot = RuntimePivot::Origin, .pivotPoint = {}, .skipLowerDetail = true, .up = RuntimeUpAxis::Y});
	ASSERT_TRUE(mesh) << mesh.GetError().message;
	// The vertices on the edge of the two quads keep their own normals, because each quad has its own vertices.
	ExpectNear(mesh->normals, expectedNormals);
	// The default quad of Unity faces -Z with the tangent (1, 0, 0, -1).
	ExpectNear(mesh->tangents, expectedTangents);
}

TEST(RuntimeMesh, BakesTheNodeTransformsAndAMirror)
{
	auto model = MakeModel(MakeUnityMesh(), {0, 1});
	// A parent that moves the model, and a child with a mirror on X.
	moa::mesh::Node parent;
	parent.name = "Parent";
	parent.translation = {10.0f, 0.0f, 0.0f};
	parent.children = {0};
	model.nodes[0].scale = {-1.0f, 1.0f, 1.0f};
	model.nodes.push_back(parent);
	model.roots = {1};

	auto mesh = MakeRuntimeMesh(
	    model,
	    {.scale = 1.0f, .pivot = RuntimePivot::Origin, .pivotPoint = {}, .skipLowerDetail = true, .up = RuntimeUpAxis::Y});
	ASSERT_TRUE(mesh) << mesh.GetError().message;
	EXPECT_NEAR(mesh->vertices[0][0], 10.5f, k_Tolerance);
	EXPECT_NEAR(mesh->vertices[2][0], 9.5f, k_Tolerance);
	// The mirror changes the winding, so the quad still faces along its normal (-Z).
	EXPECT_LT(FaceNormal(*mesh, 0, 0)[2], 0.0f);
	ExpectNear<3>({mesh->normals[0]}, {{0.0f, 0.0f, -1.0f}});
	// The tangent turns to -X, and its w changes sign.
	ExpectNear<4>({mesh->tangents[0]}, {{-1.0f, 0.0f, 0.0f, 1.0f}});
}

TEST(RuntimeMesh, MovesThePivotAndScales)
{
	auto source = MakeUnityMesh();
	for (auto& position : source.positions)
	{
		position[0] += 3.0f;
		position[1] += 2.0f;
	}
	const auto model = MakeModel(source, {0, 1});

	auto bottom = MakeRuntimeMesh(model, {.scale = 2.0f,
	                                      .pivot = RuntimePivot::BottomCentre,
	                                      .pivotPoint = {},
	                                      .skipLowerDetail = true,
	                                      .up = RuntimeUpAxis::Y});
	ASSERT_TRUE(bottom) << bottom.GetError().message;
	ExpectNear<3>({bottom->vertices[0]}, {{-1.0f, 0.0f, -1.0f}});
	ExpectNear<3>({bottom->boundsCentre}, {{0.0f, 1.0f, 0.0f}});
	ExpectNear<3>({bottom->boundsExtents}, {{1.0f, 1.0f, 1.0f}});

	auto centre = MakeRuntimeMesh(
	    model,
	    {.scale = 1.0f, .pivot = RuntimePivot::Centre, .pivotPoint = {}, .skipLowerDetail = true, .up = RuntimeUpAxis::Y});
	ASSERT_TRUE(centre) << centre.GetError().message;
	ExpectNear<3>({centre->boundsCentre}, {{0.0f, 0.0f, 0.0f}});

	auto point = MakeRuntimeMesh(model, {.scale = 1.0f,
	                                     .pivot = RuntimePivot::Explicit,
	                                     .pivotPoint = {3.0f, 2.0f, 0.0f},
	                                     .skipLowerDetail = true,
	                                     .up = RuntimeUpAxis::Y});
	ASSERT_TRUE(point) << point.GetError().message;
	ExpectNear(point->vertices, MakeUnityMesh().positions);

	EXPECT_FALSE(MakeRuntimeMesh(
	    model,
	    {.scale = 0.0f, .pivot = RuntimePivot::Origin, .pivotPoint = {}, .skipLowerDetail = true, .up = RuntimeUpAxis::Y}));
}

TEST(RuntimeMesh, MergesSubMeshesOfOneMaterial)
{
	auto model = MakeModel(MakeUnityMesh(), {1, 1});
	// A second instance of the mesh, with the materials 0 and none.
	moa::mesh::Node second;
	second.name = "Second";
	second.translation = {0.0f, 5.0f, 0.0f};
	second.mesh = moa::mesh::MeshInstance {.mesh = 0, .materials = {0, std::nullopt}};
	model.nodes.push_back(second);
	model.roots = {0, 1};

	auto mesh = MakeRuntimeMesh(
	    model,
	    {.scale = 1.0f, .pivot = RuntimePivot::Origin, .pivotPoint = {}, .skipLowerDetail = true, .up = RuntimeUpAxis::Y});
	ASSERT_TRUE(mesh) << mesh.GetError().message;
	EXPECT_EQ(mesh->vertices.size(), 16u);
	EXPECT_EQ(mesh->subMeshMaterials, (std::vector<int32_t> {1, 0, -1}));
	ASSERT_EQ(mesh->subMeshTriangles.size(), 3u);
	EXPECT_EQ(mesh->subMeshTriangles[0], (std::vector<uint32_t> {0, 1, 2, 0, 2, 3, 4, 5, 6, 4, 6, 7}));
	EXPECT_EQ(mesh->subMeshTriangles[1], (std::vector<uint32_t> {8, 9, 10, 8, 10, 11}));
	EXPECT_EQ(mesh->subMeshTriangles[2], (std::vector<uint32_t> {12, 13, 14, 12, 14, 15}));
	EXPECT_NEAR(mesh->vertices[9][1], 6.0f, k_Tolerance);
}

TEST(RuntimeMesh, UsesThirtyTwoBitIndicesForLargeMeshes)
{
	moa::mesh::Mesh large;
	large.name = "Large";
	large.positions.resize(k_MaxIndex16Vertices + 1, {0.0f, 0.0f, 0.0f});
	large.positions[1] = {0.0f, 1.0f, 0.0f};
	large.positions[2] = {1.0f, 0.0f, 0.0f};
	large.subMeshes = {{{0, 1, 2, 3, 4, static_cast<uint32_t>(k_MaxIndex16Vertices)}}};
	auto mesh = MakeRuntimeMesh(
	    MakeModel(large, {0}),
	    {.scale = 1.0f, .pivot = RuntimePivot::Origin, .pivotPoint = {}, .skipLowerDetail = true, .up = RuntimeUpAxis::Y});
	ASSERT_TRUE(mesh) << mesh.GetError().message;
	EXPECT_TRUE(mesh->index32);
	ExpectNear<3>({mesh->normals[0]}, {{0.0f, 0.0f, -1.0f}});

	large.positions.pop_back();
	large.subMeshes = {{{0, 1, 2}}};
	auto small = MakeRuntimeMesh(
	    MakeModel(large, {0}),
	    {.scale = 1.0f, .pivot = RuntimePivot::Origin, .pivotPoint = {}, .skipLowerDetail = true, .up = RuntimeUpAxis::Y});
	ASSERT_TRUE(small) << small.GetError().message;
	EXPECT_FALSE(small->index32);
}

TEST(RuntimeMesh, RefusesBadModels)
{
	EXPECT_FALSE(MakeRuntimeMesh(moa::mesh::Model {}));
	auto badIndex = MakeUnityMesh();
	badIndex.subMeshes[0].indices[0] = 99;
	EXPECT_FALSE(MakeRuntimeMesh(MakeModel(badIndex, {0, 1})));
	auto badMaterial = MakeModel(MakeUnityMesh(), {0, 7});
	EXPECT_FALSE(MakeRuntimeMesh(badMaterial));
	auto loop = MakeModel(MakeUnityMesh(), {0, 1});
	loop.nodes[0].children = {0};
	EXPECT_FALSE(MakeRuntimeMesh(loop));
}

TEST(RuntimeMesh, BinaryRoundTripKeepsAllArrays)
{
	auto source = MakeUnityMesh();
	source.colours.assign(source.positions.size(), {0.25f, 0.5f, 0.75f, 1.0f});
	source.texCoords[1].assign(source.positions.size(), {0.5f, 0.25f});
	auto mesh = MakeRuntimeMesh(MakeModel(source, {0, std::nullopt}));
	ASSERT_TRUE(mesh) << mesh.GetError().message;
	auto bytes = WriteRuntimeMesh(*mesh);
	ASSERT_TRUE(bytes) << bytes.GetError().message;
	EXPECT_EQ(std::memcmp(bytes->data(), "MOARMESH\x01\x00\x00\x00", 12), 0);

	auto read = ReadRuntimeMesh(*bytes);
	ASSERT_TRUE(read) << read.GetError().message;
	EXPECT_EQ(read->name, mesh->name);
	EXPECT_EQ(read->vertices, mesh->vertices);
	EXPECT_EQ(read->normals, mesh->normals);
	EXPECT_EQ(read->tangents, mesh->tangents);
	EXPECT_EQ(read->uv0, mesh->uv0);
	EXPECT_EQ(read->uv1, mesh->uv1);
	EXPECT_EQ(read->colours, mesh->colours);
	EXPECT_EQ(read->index32, mesh->index32);
	EXPECT_EQ(read->subMeshTriangles, mesh->subMeshTriangles);
	EXPECT_EQ(read->subMeshMaterials, (std::vector<int32_t> {0, -1}));
	EXPECT_EQ(read->boundsCentre, mesh->boundsCentre);
	EXPECT_EQ(read->boundsExtents, mesh->boundsExtents);

	// Every shorter part of the data, and the data with one more byte, is not correct.
	for (size_t size = 0; size < bytes->size(); ++size)
	{
		EXPECT_FALSE(ReadRuntimeMesh(std::span(*bytes).first(size))) << size;
	}
	auto longer = *bytes;
	longer.push_back(std::byte {0});
	EXPECT_FALSE(ReadRuntimeMesh(longer));
	auto badMagic = *bytes;
	badMagic[0] = std::byte {'X'};
	EXPECT_FALSE(ReadRuntimeMesh(badMagic));
	auto badIndex = *bytes;
	badIndex[badIndex.size() - 1] = std::byte {0x7f};
	EXPECT_FALSE(ReadRuntimeMesh(badIndex));
}

TEST(RuntimeMesh, CheckRefusesArraysThatDoNotAgree)
{
	RuntimeMesh mesh;
	EXPECT_FALSE(CheckRuntimeMesh(mesh));
	mesh.vertices = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}};
	mesh.subMeshTriangles = {{0, 2, 1}};
	mesh.subMeshMaterials = {0};
	EXPECT_TRUE(CheckRuntimeMesh(mesh));
	mesh.normals = {{0, 0, 1}};
	EXPECT_FALSE(CheckRuntimeMesh(mesh));
	mesh.normals.clear();
	mesh.subMeshTriangles = {{0, 2}};
	EXPECT_FALSE(CheckRuntimeMesh(mesh));
	mesh.subMeshTriangles = {{0, 2, 3}};
	EXPECT_FALSE(CheckRuntimeMesh(mesh));
	mesh.subMeshTriangles = {{0, 2, 1}};
	mesh.subMeshMaterials = {};
	EXPECT_FALSE(CheckRuntimeMesh(mesh));
	mesh.subMeshMaterials = {0};
	mesh.vertices.resize(k_MaxIndex16Vertices + 1);
	EXPECT_FALSE(CheckRuntimeMesh(mesh));
	mesh.index32 = true;
	EXPECT_TRUE(CheckRuntimeMesh(mesh));
}

TEST(RuntimeMesh, MakesTheMaterialTextures)
{
	auto model = MakeModel(MakeUnityMesh(), {0, 1});
	model.images.push_back({.name = "Colour", .width = 1, .height = 1, .pixels = {200, 100, 50, 255}});
	model.images.push_back({.name = "Normal", .width = 1, .height = 1, .pixels = {128, 128, 255, 0}});
	// Occlusion 255, roughness 128, metallic 255.
	model.images.push_back({.name = "Orm", .width = 2, .height = 1, .pixels = {255, 128, 255, 255, 51, 0, 0, 255}});
	auto& side = model.materials[0];
	side.baseColour = {0.5f, 0.5f, 0.5f, 1.0f};
	side.baseColourTexture = moa::mesh::TextureRef {.image = 0, .transform = {.scale = {2.0f, 2.0f}, .offset = {}}};
	side.normalTexture = moa::mesh::TextureRef {.image = 1, .transform = {}};
	side.occlusionRoughnessMetallicTexture = moa::mesh::TextureRef {.image = 2, .transform = {}};
	side.metallic = 0.5f;
	side.roughness = 1.0f;

	auto materials = MakeRuntimeMaterials(model);
	ASSERT_TRUE(materials) << materials.GetError().message;
	ASSERT_EQ(materials->size(), 2u);
	const auto& out = (*materials)[0];
	EXPECT_EQ(out.name, "Side");
	EXPECT_EQ(out.baseColour, side.baseColour);
	EXPECT_FLOAT_EQ(out.smoothness, 0.0f);
	EXPECT_EQ(out.baseColourTransform.scale, (std::array {2.0f, 2.0f}));
	const std::array<std::byte, 4> png {std::byte {0x89}, std::byte {'P'}, std::byte {'N'}, std::byte {'G'}};
	for (const auto* bytes : {&out.baseColourPng, &out.normalPng, &out.maskPng})
	{
		ASSERT_GE(bytes->size(), 4u);
		EXPECT_TRUE(std::equal(png.begin(), png.end(), bytes->begin()));
	}
	EXPECT_TRUE((*materials)[1].baseColourPng.empty());
	EXPECT_TRUE((*materials)[1].maskPng.empty());

	const auto mask = MakeMaskImage(model.images[2], 0.5f, 1.0f);
	EXPECT_EQ(mask.pixels, (std::vector<uint8_t> {128, 255, 0, 127, 0, 51, 0, 255}));

	model.materials[1].normalTexture = moa::mesh::TextureRef {.image = 9, .transform = {}};
	EXPECT_FALSE(MakeRuntimeMaterials(model));
}

TEST(RuntimeMesh, LeavesOutLowerLevelsOfDetail)
{
	auto model = MakeModel(MakeUnityMesh(), {0, 1});
	model.nodes[0].name = "Pickup_LOD0";
	moa::mesh::Node lower;
	lower.name = "Pickup_LOD1";
	lower.mesh = moa::mesh::MeshInstance {.mesh = 0, .materials = {0, 1}};
	model.nodes.push_back(lower);
	model.roots = {0, 1};

	auto skipped = MakeRuntimeMesh(model);
	ASSERT_TRUE(skipped) << skipped.GetError().message;
	EXPECT_EQ(skipped->vertices.size(), 8u);
	auto all = MakeRuntimeMesh(
	    model,
	    {.scale = 1.0f, .pivot = RuntimePivot::Origin, .pivotPoint = {}, .skipLowerDetail = false, .up = RuntimeUpAxis::Y});
	ASSERT_TRUE(all) << all.GetError().message;
	EXPECT_EQ(all->vertices.size(), 16u);
}

TEST(RuntimeMesh, GameMeshComesBackFromGlb)
{
	const std::filesystem::path path = moa::test::GameFolder() / "moa_Data" / "data.unity3d";
	if (!std::filesystem::exists(path))
	{
		GTEST_SKIP() << "The game data is not on this computer.";
	}
	auto source = moa::unityfs::FileSource::Open(path.string());
	ASSERT_TRUE(source) << source.GetError().message;
	auto bundle = moa::unityfs::Bundle::Open(std::move(*source));
	ASSERT_TRUE(bundle) << bundle.GetError().message;
	moa::unityfs::AssetSet assets(*bundle);
	constexpr std::string_view k_Node = "resources.assets";
	auto pickup = moa::unitymesh::FindGameObject(assets, k_Node, "PickupCotton");
	ASSERT_TRUE(pickup) << pickup.GetError().message;
	auto model = moa::unitymesh::BuildModel(assets, k_Node, *pickup,
	                                        {.maxTextureSize = 64, .withChildren = true, .shownPartsOnly = false});
	ASSERT_TRUE(model) << model.GetError().message;
	// Keep only the first mesh (the first level of detail).
	bool first = true;
	for (auto& node : model->nodes)
	{
		if (node.mesh && !std::exchange(first, false))
		{
			node.mesh.reset();
		}
	}
	ASSERT_FALSE(first);

	const RuntimeMeshOptions origin {
	    .scale = 1.0f, .pivot = RuntimePivot::Origin, .pivotPoint = {}, .skipLowerDetail = true, .up = RuntimeUpAxis::Y};
	auto direct = MakeRuntimeMesh(*model, origin);
	ASSERT_TRUE(direct) << direct.GetError().message;
	auto glb = moa::gltf::WriteModelGlb(*model);
	ASSERT_TRUE(glb) << glb.GetError().message;
	auto read = moa::gltf::ReadModelGlb(*glb);
	ASSERT_TRUE(read) << read.GetError().message;
	auto back = MakeRuntimeMesh(*read, origin);
	ASSERT_TRUE(back) << back.GetError().message;

	ExpectNear(back->vertices, direct->vertices);
	ExpectNear(back->normals, direct->normals);
	ExpectNear(back->tangents, direct->tangents);
	ExpectNear(back->uv0, direct->uv0);
	EXPECT_EQ(back->subMeshTriangles, direct->subMeshTriangles);
	EXPECT_EQ(back->subMeshMaterials, direct->subMeshMaterials);
	EXPECT_EQ(back->index32, direct->index32);

	// The source mesh has the same triangles: the runtime mesh keeps the order of the game.
	const auto& gameMesh = model->meshes[0];
	ASSERT_EQ(gameMesh.subMeshes.size(), 1u);
	EXPECT_EQ(direct->subMeshTriangles[0], gameMesh.subMeshes[0].indices);
	EXPECT_EQ(direct->vertices.size(), gameMesh.positions.size());

	// The game mesh has clockwise front faces: cross(b - a, c - a) points to the side of the vertex normals.
	size_t agree = 0;
	const auto& triangles = direct->subMeshTriangles[0];
	for (size_t t = 0; t < triangles.size() / 3; ++t)
	{
		const auto face = FaceNormal(*direct, 0, t);
		float dot = 0.0f;
		for (size_t k = 0; k < 3; ++k)
		{
			const auto& normal = direct->normals[triangles[t * 3 + k]];
			dot += face[0] * normal[0] + face[1] * normal[1] + face[2] * normal[2];
		}
		agree += dot > 0.0f ? 1u : 0u;
	}
	EXPECT_GT(agree * 100, triangles.size() / 3 * 95) << agree << " of " << triangles.size() / 3;
}

namespace
{

/// A box mesh with the given low and high corners, in the units of the source.
moa::mesh::Mesh MakeBoxMesh(const std::array<float, 3>& low, const std::array<float, 3>& high)
{
	moa::mesh::Mesh mesh;
	mesh.name = "Coffin_low";
	for (int i = 0; i < 8; ++i)
	{
		mesh.positions.push_back(
		    {(i & 1) != 0 ? high[0] : low[0], (i & 2) != 0 ? high[1] : low[1], (i & 4) != 0 ? high[2] : low[2]});
	}
	mesh.subMeshes = {{{0, 1, 3, 0, 3, 2, 4, 6, 7, 4, 7, 5}}};
	return mesh;
}

/// A model as a Sketchfab export gives it: a root that turns Z up to Y up, a child that turns it back, and a mesh in
/// centimetres.
moa::mesh::Model MakeSketchfabModel()
{
	moa::mesh::Model model;
	model.meshes.push_back(MakeBoxMesh({-23.809f, 0.54f, -36.149f}, {16.583f, 16.631f, 38.869f}));
	model.materials.resize(1);
	const float half = std::sqrt(0.5f);
	moa::mesh::Node root;
	root.name = "Sketchfab_model";
	root.rotation = {-half, 0.0f, 0.0f, half}; // -90 degrees about X.
	root.children = {1};
	moa::mesh::Node fbx;
	fbx.name = "model.fbx";
	fbx.rotation = {half, 0.0f, 0.0f, half}; // +90 degrees about X.
	fbx.children = {2};
	moa::mesh::Node node;
	node.name = "Coffin_low_Coffin_texture_0";
	node.mesh = moa::mesh::MeshInstance {.mesh = 0, .materials = {0}};
	model.nodes = {root, fbx, node};
	model.roots = {0};
	return model;
}

} // namespace

TEST(RuntimeMesh, SketchfabTransformsAndSizeGiveMetresOnTheGround)
{
	const auto model = MakeSketchfabModel();
	RuntimeMeshOptions options {
	    .scale = 1.0f, .pivot = RuntimePivot::BottomCentre, .pivotPoint = {}, .skipLowerDetail = true, .up = RuntimeUpAxis::Y};
	auto source = MakeRuntimeMesh(model, options);
	ASSERT_TRUE(source) << source.GetError().message;
	// The two turns cancel: the model stays Y up, 75 units long on Z.
	const auto sourceSize = BoundsSize(*source);
	EXPECT_NEAR(sourceSize[0], 40.392f, 1.0e-3f);
	EXPECT_NEAR(sourceSize[1], 16.091f, 1.0e-3f);
	EXPECT_NEAR(sourceSize[2], 75.018f, 1.0e-3f);

	auto scale = ScaleForSize(sourceSize, SizeAxis::Longest, 4.0f);
	ASSERT_TRUE(scale) << scale.GetError().message;
	options.scale = *scale;
	auto mesh = MakeRuntimeMesh(model, options);
	ASSERT_TRUE(mesh) << mesh.GetError().message;
	const auto size = BoundsSize(*mesh);
	EXPECT_NEAR(size[2], 4.0f, 1.0e-4f);
	EXPECT_NEAR(size[0], 40.392f * 4.0f / 75.018f, 1.0e-3f);
	EXPECT_NEAR(size[1], 16.091f * 4.0f / 75.018f, 1.0e-3f);
	// The bottom is on the ground, and the pivot is at the bottom centre.
	EXPECT_NEAR(mesh->boundsCentre[1] - mesh->boundsExtents[1], 0.0f, k_Tolerance);
	EXPECT_NEAR(mesh->boundsCentre[0], 0.0f, k_Tolerance);
	EXPECT_NEAR(mesh->boundsCentre[2], 0.0f, k_Tolerance);
}

TEST(RuntimeMesh, TurnsAZUpModelToYUp)
{
	moa::mesh::Model model;
	model.meshes.push_back(MakeBoxMesh({-1.0f, -2.0f, 0.0f}, {1.0f, 2.0f, 10.0f}));
	model.materials.resize(1);
	moa::mesh::Node node;
	node.name = "Tower";
	node.mesh = moa::mesh::MeshInstance {.mesh = 0, .materials = {0}};
	model.nodes = {node};
	model.roots = {0};
	auto mesh = MakeRuntimeMesh(
	    model,
	    {.scale = 1.0f, .pivot = RuntimePivot::Origin, .pivotPoint = {}, .skipLowerDetail = true, .up = RuntimeUpAxis::Z});
	ASSERT_TRUE(mesh) << mesh.GetError().message;
	const auto size = BoundsSize(*mesh);
	EXPECT_NEAR(size[0], 2.0f, k_Tolerance);
	EXPECT_NEAR(size[1], 10.0f, k_Tolerance);
	EXPECT_NEAR(size[2], 4.0f, k_Tolerance);
	// +Z goes to +Y, and +Y goes to -Z.
	EXPECT_NEAR(mesh->boundsCentre[1], 5.0f, k_Tolerance);
}

TEST(RuntimeMesh, ScaleForSizeMeasuresTheChosenSide)
{
	const std::array size {2.0f, 1.0f, 8.0f};
	EXPECT_FLOAT_EQ(*ScaleForSize(size, SizeAxis::Longest, 4.0f), 0.5f);
	EXPECT_FLOAT_EQ(*ScaleForSize(size, SizeAxis::X, 4.0f), 2.0f);
	EXPECT_FLOAT_EQ(*ScaleForSize(size, SizeAxis::Y, 4.0f), 4.0f);
	EXPECT_FLOAT_EQ(*ScaleForSize(size, SizeAxis::Z, 4.0f), 0.5f);
	EXPECT_FALSE(ScaleForSize(size, SizeAxis::Longest, 0.0f));
	EXPECT_FALSE(ScaleForSize({0.0f, 0.0f, 0.0f}, SizeAxis::Longest, 1.0f));
}
