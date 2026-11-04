/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include <gtest/gtest.h>
#include <moa/gltf/Gltf.h>

namespace
{
/// A mesh with two sub-meshes and every kind of vertex data that the writer knows.
moa::mesh::Mesh MakeMesh()
{
	moa::mesh::Mesh mesh;
	mesh.name = "TwoParts";
	mesh.positions = {{0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {1.0f, 2.0f, 0.0f}, {0.0f, 2.0f, -3.5f}};
	mesh.normals = {{0.0f, 0.0f, -1.0f}, {0.0f, 0.0f, -1.0f}, {0.6f, 0.0f, -0.8f}, {0.0f, 1.0f, 0.0f}};
	mesh.tangents = {{1.0f, 0.0f, 0.0f, 1.0f}, {1.0f, 0.0f, 0.0f, -1.0f}, {0.0f, 1.0f, 0.0f, 1.0f}, {1.0f, 0.0f, 0.0f, 1.0f}};
	mesh.colours = {{1.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 1.0f, 0.5f}, {1.0f, 1.0f, 1.0f, 1.0f}};
	mesh.texCoords[0] = {{0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.25f, 0.75f}};
	mesh.texCoords[1] = {{0.5f, 0.5f}, {0.5f, 0.5f}, {0.5f, 0.5f}, {0.5f, 0.5f}};
	mesh.subMeshes = {{{0, 1, 2}}, {{0, 2, 3}}};
	return mesh;
}

void ExpectSameMesh(const moa::mesh::Mesh& a, const moa::mesh::Mesh& b)
{
	EXPECT_EQ(a.name, b.name);
	EXPECT_EQ(a.positions, b.positions);
	EXPECT_EQ(a.normals, b.normals);
	EXPECT_EQ(a.tangents, b.tangents);
	EXPECT_EQ(a.colours, b.colours);
	EXPECT_EQ(a.texCoords, b.texCoords);
	ASSERT_EQ(a.subMeshes.size(), b.subMeshes.size());
	for (size_t i = 0; i < a.subMeshes.size(); ++i)
	{
		EXPECT_EQ(a.subMeshes[i].indices, b.subMeshes[i].indices);
	}
}
} // namespace

TEST(Gltf, GlbRoundTripKeepsTheMesh)
{
	const auto mesh = MakeMesh();
	auto glb = moa::gltf::WriteGlb(mesh);
	ASSERT_TRUE(glb) << glb.GetError().message;
	ASSERT_GT(glb->size(), 12u);
	EXPECT_EQ(std::string(reinterpret_cast<const char*>(glb->data()), 4), "glTF");

	auto read = moa::gltf::ReadGlb(*glb);
	ASSERT_TRUE(read) << read.GetError().message;
	ExpectSameMesh(mesh, *read);
}

TEST(Gltf, GltfFileRoundTripKeepsTheMesh)
{
	const auto folder = std::filesystem::temp_directory_path() / "moa_gltf_test";
	std::filesystem::create_directories(folder);
	const auto path = folder / "two_parts.gltf";
	const auto mesh = MakeMesh();
	auto written = moa::gltf::WriteFile(mesh, path);
	ASSERT_TRUE(written) << written.GetError().message;
	EXPECT_TRUE(std::filesystem::exists(path));

	auto read = moa::gltf::ReadFile(path);
	ASSERT_TRUE(read) << read.GetError().message;
	ExpectSameMesh(mesh, *read);
	std::filesystem::remove_all(folder);
}

TEST(Gltf, RefusesBadMeshes)
{
	auto mesh = MakeMesh();
	mesh.normals.pop_back();
	EXPECT_FALSE(moa::gltf::WriteGlb(mesh));

	mesh = MakeMesh();
	mesh.subMeshes[0].indices = {0, 1};
	EXPECT_FALSE(moa::gltf::WriteGlb(mesh));

	mesh = MakeMesh();
	mesh.subMeshes[0].indices = {0, 1, 9};
	EXPECT_FALSE(moa::gltf::WriteGlb(mesh));

	EXPECT_FALSE(moa::gltf::WriteFile(MakeMesh(), "mesh.obj"));
}

namespace
{
/// A model with one mesh on a child node, a material with two textures, and two images.
moa::mesh::Model MakeModel()
{
	moa::mesh::Model model;
	model.meshes.push_back(MakeMesh());
	model.images.push_back(
	    {.name = "Colour", .width = 2, .height = 2, .pixels = {255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 9, 8, 7, 6}});
	model.images.push_back({.name = "Normal", .width = 1, .height = 1, .pixels = {128, 128, 255, 255}});
	moa::mesh::Material material;
	material.name = "Painted";
	material.baseColour = {0.5f, 0.25f, 1.0f, 1.0f};
	material.baseColourTexture =
	    moa::mesh::TextureRef {.image = 0, .transform = {.scale = {2.0f, 3.0f}, .offset = {0.25f, 0.5f}}};
	material.normalTexture = moa::mesh::TextureRef {.image = 1, .transform = {}};
	material.metallic = 0.25f;
	material.roughness = 0.75f;
	material.alphaMode = moa::mesh::AlphaMode::Mask;
	material.alphaCutoff = 0.3f;
	material.doubleSided = true;
	model.materials.push_back(material);

	moa::mesh::Node root {.name = "Root"};
	root.children = {1};
	moa::mesh::Node child {.name = "Child"};
	child.translation = {1.0f, 2.0f, 3.0f};
	child.rotation = {0.0f, 0.70710677f, 0.0f, 0.70710677f};
	child.scale = {2.0f, 2.0f, 2.0f};
	child.mesh = moa::mesh::MeshInstance {.mesh = 0, .materials = {0, std::nullopt}};
	model.nodes = {root, child};
	model.roots = {0};
	return model;
}

void ExpectSameModel(const moa::mesh::Model& a, const moa::mesh::Model& b)
{
	ASSERT_EQ(a.meshes.size(), b.meshes.size());
	ExpectSameMesh(a.meshes[0], b.meshes[0]);
	ASSERT_EQ(b.images.size(), 2u);
	EXPECT_EQ(a.images[0].width, b.images[0].width);
	EXPECT_EQ(a.images[0].pixels, b.images[0].pixels);
	EXPECT_EQ(a.images[1].pixels, b.images[1].pixels);
	ASSERT_EQ(b.materials.size(), 1u);
	const auto& m = b.materials[0];
	EXPECT_EQ(m.name, "Painted");
	EXPECT_EQ(m.baseColour, a.materials[0].baseColour);
	ASSERT_TRUE(m.baseColourTexture);
	EXPECT_EQ(m.baseColourTexture->image, 0u);
	EXPECT_NEAR(m.baseColourTexture->transform.scale[1], 3.0f, 1e-6f);
	EXPECT_NEAR(m.baseColourTexture->transform.offset[0], 0.25f, 1e-6f);
	EXPECT_NEAR(m.baseColourTexture->transform.offset[1], 0.5f, 1e-6f);
	ASSERT_TRUE(m.normalTexture);
	EXPECT_EQ(m.normalTexture->image, 1u);
	EXPECT_TRUE(m.normalTexture->transform.IsIdentity());
	EXPECT_EQ(m.metallic, 0.25f);
	EXPECT_EQ(m.alphaMode, moa::mesh::AlphaMode::Mask);
	EXPECT_NEAR(m.alphaCutoff, 0.3f, 1e-6f);
	EXPECT_TRUE(m.doubleSided);
	ASSERT_EQ(b.nodes.size(), 2u);
	EXPECT_EQ(b.roots, (std::vector<size_t> {0}));
	EXPECT_EQ(b.nodes[0].children, (std::vector<size_t> {1}));
	const auto& child = b.nodes[1];
	EXPECT_EQ(child.translation, a.nodes[1].translation);
	EXPECT_EQ(child.rotation, a.nodes[1].rotation);
	EXPECT_EQ(child.scale, a.nodes[1].scale);
	ASSERT_TRUE(child.mesh);
	EXPECT_EQ(child.mesh->materials, (std::vector<std::optional<size_t>> {0, std::nullopt}));
}
} // namespace

TEST(Gltf, GlbModelRoundTripKeepsMaterialsAndImages)
{
	const auto model = MakeModel();
	auto glb = moa::gltf::WriteModelGlb(model);
	ASSERT_TRUE(glb) << glb.GetError().message;
	auto read = moa::gltf::ReadModelGlb(*glb);
	ASSERT_TRUE(read) << read.GetError().message;
	ExpectSameModel(model, *read);
}

TEST(Gltf, GltfModelFileWritesImagesNextToIt)
{
	const auto folder = std::filesystem::temp_directory_path() / "moa_gltf_model_test";
	std::filesystem::remove_all(folder);
	std::filesystem::create_directories(folder);
	const auto path = folder / "painted.gltf";
	const auto model = MakeModel();
	auto written = moa::gltf::WriteModelFile(model, path);
	ASSERT_TRUE(written) << written.GetError().message;
	EXPECT_TRUE(std::filesystem::exists(folder / "painted_0.png"));
	EXPECT_TRUE(std::filesystem::exists(folder / "painted_1.png"));
	auto read = moa::gltf::ReadModelFile(path);
	ASSERT_TRUE(read) << read.GetError().message;
	ExpectSameModel(model, *read);
	std::filesystem::remove_all(folder);
}

TEST(Gltf, ReadsTheAssetInfoOfAGlbFile)
{
	const std::string json =
	    R"({"asset":{"version":"2.0","generator":"Sketchfab-12.66.0","extras":{"author":"An Author","license":"CC-BY-4.0",)"
	    R"("source":"https://example.com/model","title":"A Model","count":3}}})";
	std::string padded = json;
	while (padded.size() % 4 != 0)
	{
		padded += ' ';
	}
	std::vector<std::byte> glb;
	const auto putU32 = [&glb](uint32_t value) {
		for (int i = 0; i < 4; ++i)
		{
			glb.push_back(static_cast<std::byte>((value >> (8 * i)) & 0xFFu));
		}
	};
	putU32(0x46546C67u);
	putU32(2u);
	putU32(static_cast<uint32_t>(12 + 8 + padded.size()));
	putU32(static_cast<uint32_t>(padded.size()));
	putU32(0x4E4F534Au);
	for (const char c : padded)
	{
		glb.push_back(static_cast<std::byte>(c));
	}

	auto info = moa::gltf::ReadGlbAssetInfo(glb);
	ASSERT_TRUE(info) << info.GetError().message;
	EXPECT_EQ(info->at("version"), "2.0");
	EXPECT_EQ(info->at("generator"), "Sketchfab-12.66.0");
	EXPECT_EQ(info->at("extras.author"), "An Author");
	EXPECT_EQ(info->at("extras.license"), "CC-BY-4.0");
	EXPECT_EQ(info->at("extras.source"), "https://example.com/model");
	EXPECT_EQ(info->at("extras.title"), "A Model");
	// A value that is not text is left out.
	EXPECT_FALSE(info->contains("extras.count"));

	EXPECT_FALSE(moa::gltf::ReadGlbAssetInfo(std::span(glb).first(10)));
	glb[0] = std::byte {0};
	EXPECT_FALSE(moa::gltf::ReadGlbAssetInfo(glb));
}
