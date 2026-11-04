/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <array>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <moa/common/Result.h>
#include <moa/mesh/Mesh.h>

namespace moa::unityfs
{
class AssetSet;
}

namespace moa::unitymesh
{

/// The vertex attribute formats of Unity (VertexAttributeFormat).
enum class VertexFormat : uint8_t
{
	Float32 = 0,
	Float16 = 1,
	UNorm8 = 2,
	SNorm8 = 3,
	UNorm16 = 4,
	SNorm16 = 5,
	UInt8 = 6,
	SInt8 = 7,
	UInt16 = 8,
	SInt16 = 9,
	UInt32 = 10,
	SInt32 = 11,
};

/// The vertex channels of a Unity mesh, in the order of the channel list.
enum class Channel : uint8_t
{
	Position = 0,
	Normal = 1,
	Tangent = 2,
	Colour = 3,
	TexCoord0 = 4, // TexCoord1 to TexCoord7 follow.
	BlendWeight = 12,
	BlendIndices = 13,
};

constexpr size_t k_ChannelCount = 14;

struct ChannelInfo
{
	uint8_t stream = 0;
	uint8_t offset = 0;
	VertexFormat format = VertexFormat::Float32;
	uint8_t dimension = 0; ///< The low 4 bits of the stored byte.
	uint8_t flags = 0;     ///< The high 4 bits of the stored byte. Unity 6 sets them for some normals.

	[[nodiscard]] bool IsUsed() const { return dimension != 0; }
	bool operator==(const ChannelInfo&) const = default;
};

enum class Topology : int32_t
{
	Triangles = 0,
	Quads = 2,
	Lines = 3,
	LineStrip = 4,
	Points = 5,
};

struct UnitySubMesh
{
	uint32_t firstByte = 0;
	uint32_t indexCount = 0;
	Topology topology = Topology::Triangles;
	uint32_t baseVertex = 0;
	uint32_t firstVertex = 0;
	uint32_t vertexCount = 0;
	std::array<float, 3> center {};
	std::array<float, 3> extent {};
};

/// The place of data in a stream file (.resS) next to the serialized file.
struct StreamingInfo
{
	uint64_t offset = 0;
	uint32_t size = 0;
	std::string path;
};

/// The parts of a Mesh object that the tools do not change. The reader keeps their bytes, so that the writer can
/// write them again exactly.
struct MeshRawParts
{
	std::vector<std::byte> shapesAndSkin;  ///< The blend shapes and the skin: from the sub-meshes to the compression.
	std::vector<std::byte> compressedMesh; ///< The compressed block, before the bounds.
	std::vector<std::byte> afterBounds;    ///< The usage flags, the cooking options, the collision meshes, the metrics.
	std::vector<std::byte> levelsOfDetail; ///< The level of detail information at the end of the object.
	uint8_t keepVertices = 0;
	uint8_t keepIndices = 0;
	size_t channelCount = k_ChannelCount; ///< The number of channels in the object (Unity 6 writes 14).
};

/// A Unity 6000.5 Mesh object, as the game stores it.
struct MeshAsset
{
	std::string name;
	std::vector<UnitySubMesh> subMeshes;
	size_t blendShapeCount = 0;
	size_t bindPoseCount = 0;
	uint8_t compression = 0; ///< 0 for none. Other values keep the data in the compressed block.
	bool readable = false;
	bool use32BitIndices = false;
	std::vector<std::byte> indexBuffer;
	uint32_t vertexCount = 0;
	std::array<ChannelInfo, k_ChannelCount> channels {};
	std::vector<std::byte> vertexData; ///< Empty when the data is in the stream file.
	std::array<float, 3> center {};
	std::array<float, 3> extent {};
	StreamingInfo streamData;
	MeshRawParts raw;
};

/// The place and the size of one vertex stream in the vertex data.
struct StreamLayout
{
	size_t offset = 0;
	size_t stride = 0;
};

constexpr size_t k_MaxStreams = 4;

/// Work out where each vertex stream starts and the size of one vertex in it, from the channels: each stream starts
/// on a 16-byte boundary, and its stride is a multiple of 4. Also give the end of the last stream.
[[nodiscard]] Result<std::array<StreamLayout, k_MaxStreams>> LayOutStreams(const MeshAsset& asset, size_t* end = nullptr);

/// Give the size in bytes of one component of a vertex format.
[[nodiscard]] size_t FormatSize(VertexFormat format);

/// Read a Mesh object. The layout must use all the bytes of the object.
[[nodiscard]] Result<MeshAsset> ReadMeshAsset(std::span<const std::byte> data);

/// Make the neutral mesh from a Mesh object and its vertex bytes (the inline data or the stream data). Static meshes
/// only: the result has no skin. Quads become two triangles; lines and points are not supported.
[[nodiscard]] Result<mesh::Mesh> DecodeMesh(const MeshAsset& asset, std::span<const std::byte> vertexData);

/// Read a range of the stream file (.resS) that `stream` names. The offset is from the start of the stream data of
/// the object; the size is at most the size of that data.
[[nodiscard]] Result<std::vector<std::byte>> ReadStreamRange(unityfs::AssetSet& assets, const StreamingInfo& stream,
                                                             uint64_t offset, uint64_t size);

/// Read a Mesh object of a serialized file, read its stream data if it has some, and decode it.
[[nodiscard]] Result<mesh::Mesh> LoadMesh(unityfs::AssetSet& assets, std::string_view nodePath, int64_t pathId);

} // namespace moa::unitymesh
