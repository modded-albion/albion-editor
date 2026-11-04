/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <cstddef>
#include <cstdint>
#include <cstring>

#include <array>
#include <bit>
#include <string>
#include <vector>

#include <gtest/gtest.h>
#include <moa/unitymesh/UnityMesh.h>
#include <moa/unitymesh/UnityMeshWriter.h>

using namespace moa::unitymesh;

namespace
{
class Bytes
{
public:
	template <typename T>
	Bytes& Add(T value)
	{
		const auto bits = std::bit_cast<std::array<std::byte, sizeof(T)>>(value);
		data.insert(data.end(), bits.begin(), bits.end());
		return *this;
	}
	Bytes& Zeros(size_t count)
	{
		data.resize(data.size() + count);
		return *this;
	}
	Bytes& Align()
	{
		data.resize((data.size() + 3) / 4 * 4);
		return *this;
	}
	Bytes& String(const std::string& text)
	{
		Add(static_cast<uint32_t>(text.size()));
		for (const auto c : text)
		{
			data.push_back(static_cast<std::byte>(c));
		}
		return Align();
	}
	Bytes& Raw(const std::vector<std::byte>& bytes)
	{
		Add(static_cast<uint32_t>(bytes.size()));
		data.insert(data.end(), bytes.begin(), bytes.end());
		return Align();
	}

	std::vector<std::byte> data;
};

struct TestMesh
{
	std::string name = "Quad";
	uint8_t compression = 0;
	int32_t topology = 0;
	uint32_t baseVertex = 0;
	std::vector<uint16_t> indices {0, 1, 2, 0, 2, 3};
	uint32_t vertexCount = 4;
	std::array<std::array<uint8_t, 4>, 14> channels {};
	std::vector<std::byte> vertexData;
	uint64_t streamOffset = 0;
	uint32_t streamSize = 0;
	std::string streamPath;
	bool extraByte = false;
};

/// Write a Mesh object with the layout of Unity 6000.5, as the game data has it.
std::vector<std::byte> MakeMeshBytes(const TestMesh& mesh)
{
	Bytes bytes;
	bytes.String(mesh.name);
	bytes.Add(int32_t {1});
	bytes.Add(uint32_t {0}).Add(static_cast<uint32_t>(mesh.indices.size())).Add(mesh.topology).Add(mesh.baseVertex);
	bytes.Add(uint32_t {0}).Add(mesh.vertexCount).Zeros(24);
	bytes.Zeros(16);                // Blend shapes.
	bytes.Zeros(4 + 4 + 4 + 4 + 4); // Bind poses, bone hashes, root bone hash, bone bounds, variable weights.
	bytes.Add(mesh.compression).Add(uint8_t {1}).Add(uint8_t {0}).Add(uint8_t {0});
	bytes.Add(int32_t {0});
	std::vector<std::byte> indexBytes(mesh.indices.size() * 2);
	std::memcpy(indexBytes.data(), mesh.indices.data(), indexBytes.size());
	bytes.Raw(indexBytes);
	bytes.Add(mesh.vertexCount);
	bytes.Add(int32_t {14});
	for (const auto& channel : mesh.channels)
	{
		for (const auto value : channel)
		{
			bytes.Add(value);
		}
	}
	bytes.Raw(mesh.vertexData);
	for (int i = 0; i < 4; ++i)
	{
		bytes.Zeros(12).Raw({}).Add(uint8_t {0}).Align();
	}
	for (int i = 0; i < 3; ++i)
	{
		bytes.Zeros(4).Raw({}).Add(uint8_t {0}).Align();
	}
	bytes.Zeros(12).Raw({}).Add(uint8_t {0}).Align();
	for (int i = 0; i < 2; ++i)
	{
		bytes.Zeros(4).Raw({}).Add(uint8_t {0}).Align();
	}
	bytes.Zeros(4);  // Texture coordinate information.
	bytes.Zeros(24); // Bounds.
	bytes.Add(int32_t {0}).Add(int32_t {30});
	bytes.Raw({}).Raw({});
	bytes.Add(1.0f).Add(1.0f);
	bytes.Add(mesh.streamOffset).Add(mesh.streamSize).String(mesh.streamPath);
	bytes.Zeros(8).Add(int32_t {1}).Add(int32_t {1}).Add(int32_t {1}).Zeros(8);
	if (mesh.extraByte)
	{
		bytes.Zeros(1);
	}
	return bytes.data;
}

uint16_t Half(float value)
{
	// Exact for the simple values that the tests use.
	if (value == 0.0f)
	{
		return 0;
	}
	const auto bits = std::bit_cast<uint32_t>(value);
	const auto sign = (bits >> 16) & 0x8000u;
	const auto exponent = ((bits >> 23) & 0xffu) - 127 + 15;
	const auto mantissa = (bits >> 13) & 0x3ffu;
	return static_cast<uint16_t>(sign | exponent << 10 | mantissa);
}

/// A quad with float positions and half normals in stream 0, and half texture coordinates in stream 1.
TestMesh MakeQuad()
{
	TestMesh mesh;
	mesh.channels[0] = {0, 0, 0, 3};     // Positions: float x 3 at 0.
	mesh.channels[1] = {0, 12, 1, 0x34}; // Normals: half x 4 at 12, with the high flag bits that Unity 6 sets.
	mesh.channels[4] = {1, 0, 1, 2};     // Texture coordinates: half x 2 in stream 1.
	const std::array<std::array<float, 3>, 4> positions {{{0, 0, 0}, {1, 0, 0}, {1, 0, 1}, {0, 0, 1}}};
	Bytes data;
	for (const auto& position : positions)
	{
		data.Add(position[0]).Add(position[1]).Add(position[2]);
		data.Add(Half(0.0f)).Add(Half(1.0f)).Add(Half(0.0f)).Add(Half(0.0f));
	}
	data.Zeros(16 - data.data.size() % 16 == 16 ? 0 : 16 - data.data.size() % 16);
	for (const auto& position : positions)
	{
		data.Add(Half(position[0])).Add(Half(position[2]));
	}
	mesh.vertexData = data.data;
	return mesh;
}
} // namespace

TEST(UnityMesh, ReadsTheLayoutOfUnity6)
{
	const auto bytes = MakeMeshBytes(MakeQuad());
	auto asset = ReadMeshAsset(bytes);
	ASSERT_TRUE(asset) << asset.GetError().message;
	EXPECT_EQ(asset->name, "Quad");
	EXPECT_EQ(asset->vertexCount, 4u);
	ASSERT_EQ(asset->subMeshes.size(), 1u);
	EXPECT_EQ(asset->subMeshes[0].indexCount, 6u);
	EXPECT_EQ(asset->channels[1].dimension, 4);
	EXPECT_EQ(asset->channels[1].flags, 3);
	EXPECT_EQ(asset->channels[4].stream, 1);
	EXPECT_FALSE(asset->use32BitIndices);
	EXPECT_EQ(asset->streamData.size, 0u);
}

TEST(UnityMesh, RefusesBytesLeftAtTheEnd)
{
	auto mesh = MakeQuad();
	mesh.extraByte = true;
	EXPECT_FALSE(ReadMeshAsset(MakeMeshBytes(mesh)));
}

TEST(UnityMesh, DecodesTwoStreamsAndHalfFloats)
{
	auto asset = ReadMeshAsset(MakeMeshBytes(MakeQuad()));
	ASSERT_TRUE(asset);
	auto mesh = DecodeMesh(*asset, asset->vertexData);
	ASSERT_TRUE(mesh) << mesh.GetError().message;
	ASSERT_EQ(mesh->VertexCount(), 4u);
	EXPECT_FLOAT_EQ(mesh->positions[2][0], 1.0f);
	EXPECT_FLOAT_EQ(mesh->positions[2][2], 1.0f);
	ASSERT_EQ(mesh->normals.size(), 4u);
	EXPECT_FLOAT_EQ(mesh->normals[3][1], 1.0f);
	ASSERT_EQ(mesh->texCoords[0].size(), 4u);
	EXPECT_FLOAT_EQ(mesh->texCoords[0][2][0], 1.0f);
	EXPECT_FLOAT_EQ(mesh->texCoords[0][2][1], 1.0f);
	ASSERT_EQ(mesh->subMeshes.size(), 1u);
	EXPECT_EQ(mesh->subMeshes[0].indices, (std::vector<uint32_t> {0, 1, 2, 0, 2, 3}));
}

TEST(UnityMesh, AddsTheBaseVertexAndMakesQuadsIntoTriangles)
{
	auto quad = MakeQuad();
	quad.topology = 2; // Quads.
	quad.indices = {0, 1, 2, 3};
	auto asset = ReadMeshAsset(MakeMeshBytes(quad));
	ASSERT_TRUE(asset);
	auto mesh = DecodeMesh(*asset, asset->vertexData);
	ASSERT_TRUE(mesh) << mesh.GetError().message;
	EXPECT_EQ(mesh->subMeshes[0].indices, (std::vector<uint32_t> {0, 1, 2, 0, 2, 3}));

	quad = MakeQuad();
	quad.indices = {0, 1, 2};
	quad.baseVertex = 1;
	asset = ReadMeshAsset(MakeMeshBytes(quad));
	ASSERT_TRUE(asset);
	mesh = DecodeMesh(*asset, asset->vertexData);
	ASSERT_TRUE(mesh);
	EXPECT_EQ(mesh->subMeshes[0].indices, (std::vector<uint32_t> {1, 2, 3}));
}

TEST(UnityMesh, RefusesWrongData)
{
	auto quad = MakeQuad();
	quad.compression = 3;
	auto asset = ReadMeshAsset(MakeMeshBytes(quad));
	ASSERT_TRUE(asset);
	EXPECT_FALSE(DecodeMesh(*asset, asset->vertexData));

	quad = MakeQuad();
	quad.indices = {0, 1, 9};
	asset = ReadMeshAsset(MakeMeshBytes(quad));
	ASSERT_TRUE(asset);
	EXPECT_FALSE(DecodeMesh(*asset, asset->vertexData));

	// Vertex data that is too short for the streams.
	quad = MakeQuad();
	asset = ReadMeshAsset(MakeMeshBytes(quad));
	ASSERT_TRUE(asset);
	auto shortData = asset->vertexData;
	shortData.resize(40);
	EXPECT_FALSE(DecodeMesh(*asset, shortData));
}

TEST(UnityMesh, DecodesAnEmptyMesh)
{
	TestMesh empty;
	empty.name = "Empty";
	empty.indices.clear();
	empty.vertexCount = 0;
	auto asset = ReadMeshAsset(MakeMeshBytes(empty));
	ASSERT_TRUE(asset) << asset.GetError().message;
	auto mesh = DecodeMesh(*asset, asset->vertexData);
	ASSERT_TRUE(mesh) << mesh.GetError().message;
	EXPECT_EQ(mesh->VertexCount(), 0u);
	ASSERT_EQ(mesh->subMeshes.size(), 1u);
	EXPECT_TRUE(mesh->subMeshes[0].indices.empty());
}

TEST(UnityMeshWriter, WritesTheBytesThatTheReaderRead)
{
	for (const auto& mesh : {MakeQuad(), TestMesh {.name = "Empty", .indices = {}, .vertexCount = 0}})
	{
		const auto bytes = MakeMeshBytes(mesh);
		auto asset = ReadMeshAsset(bytes);
		ASSERT_TRUE(asset) << asset.GetError().message;
		EXPECT_EQ(WriteMeshAsset(*asset), bytes) << mesh.name;
	}
}

TEST(UnityMeshWriter, EncodesTheVerticesAgain)
{
	auto asset = ReadMeshAsset(MakeMeshBytes(MakeQuad()));
	ASSERT_TRUE(asset);
	auto mesh = DecodeMesh(*asset, asset->vertexData);
	ASSERT_TRUE(mesh);

	// With the original bytes as the base, the bytes are the same.
	auto withBase = EncodeVertices(*mesh, *asset, asset->vertexData);
	ASSERT_TRUE(withBase) << withBase.GetError().message;
	EXPECT_EQ(*withBase, asset->vertexData);

	// Without a base, the values that the neutral mesh holds decode to the same values.
	auto plain = EncodeVertices(*mesh, *asset);
	ASSERT_TRUE(plain) << plain.GetError().message;
	auto again = DecodeMesh(*asset, *plain);
	ASSERT_TRUE(again) << again.GetError().message;
	EXPECT_EQ(again->positions, mesh->positions);
	EXPECT_EQ(again->normals, mesh->normals);
	EXPECT_EQ(again->texCoords[0], mesh->texCoords[0]);
}

namespace
{
/// A mesh of two triangles in two sub-meshes, with values that half floats hold exactly.
moa::mesh::Mesh MakeTwoTriangles()
{
	moa::mesh::Mesh mesh;
	mesh.name = "New";
	mesh.positions = {{0, 0, 0}, {2, 0, 0}, {2, 1, 0}, {0, 0, 3}, {-1, 0, 3}};
	mesh.normals.assign(5, {0, 1, 0});
	mesh.texCoords[0] = {{0, 0}, {1, 0}, {1, 1}, {0.5f, 0.5f}, {0.25f, 0.75f}};
	mesh.subMeshes.push_back({.indices = {0, 1, 2}});
	mesh.subMeshes.push_back({.indices = {0, 4, 3}});
	return mesh;
}
} // namespace

TEST(UnityMeshWriter, ReplacesTheGeometryWithTheOriginalLayout)
{
	auto original = ReadMeshAsset(MakeMeshBytes(MakeQuad()));
	ASSERT_TRUE(original);
	std::vector<std::string> warnings;
	auto replaced = ReplaceGeometry(*original, MakeTwoTriangles(), {}, &warnings);
	ASSERT_TRUE(replaced) << replaced.GetError().message;
	EXPECT_EQ(replaced->name, "Quad");
	EXPECT_EQ(replaced->vertexCount, 5u);
	EXPECT_FALSE(replaced->use32BitIndices);
	EXPECT_EQ(replaced->streamData.size, 0u);
	EXPECT_EQ(replaced->channels, original->channels);

	// The bytes read back as a valid mesh with the new geometry.
	auto read = ReadMeshAsset(WriteMeshAsset(*replaced));
	ASSERT_TRUE(read) << read.GetError().message;
	ASSERT_EQ(read->subMeshes.size(), 2u);
	EXPECT_EQ(read->subMeshes[1].firstByte, 6u);
	EXPECT_EQ(read->subMeshes[1].firstVertex, 0u);
	EXPECT_EQ(read->subMeshes[1].vertexCount, 5u);
	EXPECT_FLOAT_EQ(read->subMeshes[0].center[0], 1.0f);
	EXPECT_FLOAT_EQ(read->subMeshes[0].extent[1], 0.5f);
	EXPECT_FLOAT_EQ(read->center[2], 1.5f);
	auto decoded = DecodeMesh(*read, read->vertexData);
	ASSERT_TRUE(decoded) << decoded.GetError().message;
	const auto expected = MakeTwoTriangles();
	EXPECT_EQ(decoded->positions, expected.positions);
	EXPECT_EQ(decoded->texCoords[0], expected.texCoords[0]);
	EXPECT_EQ(decoded->subMeshes[1].indices, expected.subMeshes[1].indices);
}

TEST(UnityMeshWriter, UsesThirtyTwoBitIndicesForLargeMeshes)
{
	auto original = ReadMeshAsset(MakeMeshBytes(MakeQuad()));
	ASSERT_TRUE(original);
	moa::mesh::Mesh large;
	large.positions.resize(70'000, {0, 0, 0});
	large.positions.back() = {1, 2, 3};
	large.subMeshes.push_back({.indices = {0, 1, 69'999}});
	auto replaced = ReplaceGeometry(*original, large, {});
	ASSERT_TRUE(replaced) << replaced.GetError().message;
	EXPECT_TRUE(replaced->use32BitIndices);
	auto read = ReadMeshAsset(WriteMeshAsset(*replaced));
	ASSERT_TRUE(read);
	auto decoded = DecodeMesh(*read, read->vertexData);
	ASSERT_TRUE(decoded) << decoded.GetError().message;
	EXPECT_EQ(decoded->subMeshes[0].indices.back(), 69'999u);
	EXPECT_FLOAT_EQ(read->extent[2], 1.5f);
}

TEST(UnityMeshWriter, RefusesASkinUnlessToldToDropIt)
{
	auto original = ReadMeshAsset(MakeMeshBytes(MakeQuad()));
	ASSERT_TRUE(original);
	original->bindPoseCount = 2;
	EXPECT_FALSE(ReplaceGeometry(*original, MakeTwoTriangles(), {}));
	auto replaced = ReplaceGeometry(*original, MakeTwoTriangles(), {.dropSkinAndShapes = true});
	ASSERT_TRUE(replaced) << replaced.GetError().message;
	EXPECT_EQ(replaced->raw.shapesAndSkin, std::vector<std::byte>(36));
}

TEST(UnityMeshWriter, RefusesIndicesOutsideTheVertices)
{
	auto original = ReadMeshAsset(MakeMeshBytes(MakeQuad()));
	ASSERT_TRUE(original);
	auto mesh = MakeTwoTriangles();
	mesh.subMeshes[0].indices[2] = 9;
	EXPECT_FALSE(ReplaceGeometry(*original, mesh, {}));
}
