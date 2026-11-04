/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/unitymesh/UnityMesh.h"

#include <cmath>
#include <cstring>

#include <algorithm>
#include <bit>

#include <moa/common/BinaryReader.h>
#include <moa/unityfs/AssetSet.h>
#include <moa/unityfs/Objects.h>

namespace moa::unitymesh
{

namespace
{
constexpr int32_t k_MaxElements = 50'000'000;
constexpr size_t k_StreamAlignment = 16;

/// Move to the next multiple of 4 bytes, but not past the end: Unity does not pad the end of an object.
void AlignInObject(BinaryReader& reader)
{
	reader.Seek(std::min((reader.Position() + 3) / 4 * 4, reader.Size()));
}

/// Read a count, and make the reader fail if the count cannot fit in the bytes that are left.
[[nodiscard]] size_t ReadCount(BinaryReader& reader, size_t itemSize)
{
	const auto count = reader.Read<int32_t>();
	if (count < 0 || count > k_MaxElements || static_cast<size_t>(count) > reader.Remaining() / std::max<size_t>(itemSize, 1))
	{
		reader.Seek(reader.Size() + 1);
		return 0;
	}
	return static_cast<size_t>(count);
}

[[nodiscard]] std::vector<std::byte> ReadByteArray(BinaryReader& reader)
{
	const auto count = ReadCount(reader, 1);
	const auto bytes = reader.ReadBytes(count);
	AlignInObject(reader);
	return {bytes.begin(), bytes.end()};
}

void SkipPackedFloats(BinaryReader& reader)
{
	reader.Skip(4 + 4 + 4); // The item count, the range and the start.
	static_cast<void>(ReadByteArray(reader));
	reader.Skip(1); // The bit size.
	AlignInObject(reader);
}

void SkipPackedInts(BinaryReader& reader)
{
	reader.Skip(4); // The item count.
	static_cast<void>(ReadByteArray(reader));
	reader.Skip(1); // The bit size.
	AlignInObject(reader);
}

template <size_t N>
void ReadFloats(BinaryReader& reader, std::array<float, N>& out)
{
	for (auto& value : out)
	{
		value = reader.Read<float>();
	}
}

[[nodiscard]] float HalfToFloat(uint16_t half)
{
	const uint32_t sign = (half & 0x8000u) << 16;
	const uint32_t exponent = (half >> 10) & 0x1fu;
	uint32_t mantissa = half & 0x3ffu;
	uint32_t bits = 0;
	if (exponent == 0)
	{
		if (mantissa == 0)
		{
			bits = sign;
		}
		else
		{
			// A subnormal half: make it a normal float.
			int shift = 0;
			while ((mantissa & 0x400u) == 0)
			{
				mantissa <<= 1;
				++shift;
			}
			mantissa &= 0x3ffu;
			bits = sign | static_cast<uint32_t>(127 - 15 - shift + 1) << 23 | mantissa << 13;
		}
	}
	else if (exponent == 0x1f)
	{
		bits = sign | 0x7f800000u | mantissa << 13;
	}
	else
	{
		bits = sign | (exponent + 127 - 15) << 23 | mantissa << 13;
	}
	return std::bit_cast<float>(bits);
}

/// Read one component of a vertex attribute as a float. Normalized formats give values from 0 or -1 to 1.
[[nodiscard]] float ReadComponent(VertexFormat format, const std::byte* source)
{
	auto read = [source]<typename T>(T) {
		T value;
		std::memcpy(&value, source, sizeof(T));
		return value;
	};
	switch (format)
	{
	case VertexFormat::Float32:
		return read(float {});
	case VertexFormat::Float16:
		return HalfToFloat(read(uint16_t {}));
	case VertexFormat::UNorm8:
		return static_cast<float>(read(uint8_t {})) / 255.0f;
	case VertexFormat::SNorm8:
		return std::max(static_cast<float>(read(int8_t {})) / 127.0f, -1.0f);
	case VertexFormat::UNorm16:
		return static_cast<float>(read(uint16_t {})) / 65535.0f;
	case VertexFormat::SNorm16:
		return std::max(static_cast<float>(read(int16_t {})) / 32767.0f, -1.0f);
	case VertexFormat::UInt8:
		return static_cast<float>(read(uint8_t {}));
	case VertexFormat::SInt8:
		return static_cast<float>(read(int8_t {}));
	case VertexFormat::UInt16:
		return static_cast<float>(read(uint16_t {}));
	case VertexFormat::SInt16:
		return static_cast<float>(read(int16_t {}));
	case VertexFormat::UInt32:
		return static_cast<float>(read(uint32_t {}));
	case VertexFormat::SInt32:
		return static_cast<float>(read(int32_t {}));
	}
	return 0.0f;
}

template <size_t N>
[[nodiscard]] std::vector<std::array<float, N>> ReadAttribute(const MeshAsset& asset, const ChannelInfo& channel,
                                                              const StreamLayout& stream, std::span<const std::byte> data,
                                                              float missing)
{
	std::vector<std::array<float, N>> values(asset.vertexCount);
	const auto componentSize = FormatSize(channel.format);
	const auto components = std::min<size_t>(channel.dimension, N);
	for (size_t vertex = 0; vertex < asset.vertexCount; ++vertex)
	{
		const auto* base = data.data() + stream.offset + vertex * stream.stride + channel.offset;
		auto& value = values[vertex];
		value.fill(0.0f);
		value[N - 1] = missing;
		for (size_t component = 0; component < components; ++component)
		{
			value[component] = ReadComponent(channel.format, base + component * componentSize);
		}
	}
	return values;
}
} // namespace

size_t FormatSize(VertexFormat format)
{
	switch (format)
	{
	case VertexFormat::Float32:
	case VertexFormat::UInt32:
	case VertexFormat::SInt32:
		return 4;
	case VertexFormat::Float16:
	case VertexFormat::UNorm16:
	case VertexFormat::SNorm16:
	case VertexFormat::UInt16:
	case VertexFormat::SInt16:
		return 2;
	case VertexFormat::UNorm8:
	case VertexFormat::SNorm8:
	case VertexFormat::UInt8:
	case VertexFormat::SInt8:
		return 1;
	}
	return 0;
}

Result<std::array<StreamLayout, k_MaxStreams>> LayOutStreams(const MeshAsset& asset, size_t* end)
{
	std::array<StreamLayout, k_MaxStreams> streams {};
	for (const auto& channel : asset.channels)
	{
		if (!channel.IsUsed())
		{
			continue;
		}
		if (channel.stream >= k_MaxStreams)
		{
			return MakeError("the mesh '{}' uses the vertex stream {}", asset.name, channel.stream);
		}
		auto& stream = streams[channel.stream];
		stream.stride = std::max(stream.stride, channel.offset + FormatSize(channel.format) * channel.dimension);
	}
	size_t offset = 0;
	size_t last = 0;
	for (auto& stream : streams)
	{
		if (stream.stride == 0)
		{
			continue;
		}
		stream.stride = (stream.stride + 3) / 4 * 4;
		offset = (offset + k_StreamAlignment - 1) / k_StreamAlignment * k_StreamAlignment;
		stream.offset = offset;
		offset += stream.stride * asset.vertexCount;
		last = offset;
	}
	if (end != nullptr)
	{
		*end = last;
	}
	return streams;
}

Result<MeshAsset> ReadMeshAsset(std::span<const std::byte> data)
{
	BinaryReader reader(data);
	MeshAsset mesh;
	mesh.name = unityfs::ReadAlignedString(reader);

	mesh.subMeshes.resize(ReadCount(reader, 48));
	for (auto& subMesh : mesh.subMeshes)
	{
		subMesh.firstByte = reader.Read<uint32_t>();
		subMesh.indexCount = reader.Read<uint32_t>();
		subMesh.topology = static_cast<Topology>(reader.Read<int32_t>());
		subMesh.baseVertex = reader.Read<uint32_t>();
		subMesh.firstVertex = reader.Read<uint32_t>();
		subMesh.vertexCount = reader.Read<uint32_t>();
		ReadFloats(reader, subMesh.center);
		ReadFloats(reader, subMesh.extent);
	}

	auto copy = [&data](size_t from, size_t to) {
		return std::vector<std::byte>(data.begin() + static_cast<std::ptrdiff_t>(std::min(from, data.size())),
		                              data.begin() + static_cast<std::ptrdiff_t>(std::min(to, data.size())));
	};

	// Blend shapes: the vertices, the shapes, the channels and the full weights.
	const auto shapesStart = reader.Position();
	reader.Skip(40 * ReadCount(reader, 40));
	reader.Skip(12 * ReadCount(reader, 12));
	mesh.blendShapeCount = ReadCount(reader, 16);
	for (size_t i = 0; i < mesh.blendShapeCount; ++i)
	{
		static_cast<void>(unityfs::ReadAlignedString(reader));
		reader.Skip(4 + 4 + 4); // The name hash, the first frame and the frame count.
	}
	reader.Skip(4 * ReadCount(reader, 4));

	// The skin: bind poses, bone name hashes, the root bone hash, bone bounds and the weights of variable count.
	mesh.bindPoseCount = ReadCount(reader, 64);
	reader.Skip(64 * mesh.bindPoseCount);
	reader.Skip(4 * ReadCount(reader, 4));
	reader.Skip(4);
	reader.Skip(24 * ReadCount(reader, 24));
	reader.Skip(4 * ReadCount(reader, 4));

	mesh.raw.shapesAndSkin = copy(shapesStart, reader.Position());

	mesh.compression = reader.Read<uint8_t>();
	mesh.readable = reader.Read<uint8_t>() != 0;
	mesh.raw.keepVertices = reader.Read<uint8_t>();
	mesh.raw.keepIndices = reader.Read<uint8_t>();
	AlignInObject(reader);
	mesh.use32BitIndices = reader.Read<int32_t>() == 1;
	mesh.indexBuffer = ReadByteArray(reader);

	mesh.vertexCount = reader.Read<uint32_t>();
	const auto channelCount = ReadCount(reader, 4);
	mesh.raw.channelCount = channelCount;
	if (channelCount > k_ChannelCount)
	{
		return MakeError("the mesh '{}' has {} vertex channels", mesh.name, channelCount);
	}
	for (size_t i = 0; i < channelCount; ++i)
	{
		auto& channel = mesh.channels[i];
		channel.stream = reader.Read<uint8_t>();
		channel.offset = reader.Read<uint8_t>();
		channel.format = static_cast<VertexFormat>(reader.Read<uint8_t>());
		const auto dimension = reader.Read<uint8_t>();
		channel.dimension = dimension & 0x0f;
		channel.flags = dimension >> 4;
	}
	mesh.vertexData = ReadByteArray(reader);

	// The compressed block: vertices, texture coordinates, normals, tangents, weights, normal signs, tangent signs,
	// colours, bone indices, triangles, then the texture coordinate information.
	const auto compressedStart = reader.Position();
	for (int i = 0; i < 4; ++i)
	{
		SkipPackedFloats(reader);
	}
	for (int i = 0; i < 3; ++i)
	{
		SkipPackedInts(reader);
	}
	SkipPackedFloats(reader);
	SkipPackedInts(reader);
	SkipPackedInts(reader);
	reader.Skip(4);
	mesh.raw.compressedMesh = copy(compressedStart, reader.Position());

	ReadFloats(reader, mesh.center);
	ReadFloats(reader, mesh.extent);
	const auto afterBoundsStart = reader.Position();
	reader.Skip(4 + 4);                       // The usage flags and the cooking options.
	static_cast<void>(ReadByteArray(reader)); // The baked convex collision mesh.
	static_cast<void>(ReadByteArray(reader)); // The baked triangle collision mesh.
	reader.Skip(8);                           // Two mesh metrics.
	mesh.raw.afterBounds = copy(afterBoundsStart, reader.Position());
	mesh.streamData.offset = reader.Read<uint64_t>();
	mesh.streamData.size = reader.Read<uint32_t>();
	mesh.streamData.path = unityfs::ReadAlignedString(reader);

	// The level of detail information of Unity 6: the selection curve, the level count, and the ranges of each
	// sub-mesh.
	const auto levelsStart = reader.Position();
	reader.Skip(8 + 4);
	const auto lodSubMeshes = ReadCount(reader, 4);
	for (size_t i = 0; i < lodSubMeshes; ++i)
	{
		reader.Skip(8 * ReadCount(reader, 8));
	}
	mesh.raw.levelsOfDetail = copy(levelsStart, reader.Position());

	if (reader.Failed())
	{
		return MakeError("the Mesh data is shorter than the layout");
	}
	if (reader.Remaining() != 0)
	{
		return MakeError("the Mesh layout leaves {} of {} bytes", reader.Remaining(), reader.Size());
	}
	return mesh;
}

Result<mesh::Mesh> DecodeMesh(const MeshAsset& asset, std::span<const std::byte> vertexData)
{
	if (asset.compression != 0)
	{
		return MakeError("the mesh '{}' uses mesh compression {}, which is not supported", asset.name, asset.compression);
	}
	if (asset.vertexCount == 0)
	{
		// The game has some empty meshes. They decode to a mesh with no vertices.
		mesh::Mesh empty;
		empty.name = asset.name;
		empty.subMeshes.resize(asset.subMeshes.size());
		return empty;
	}
	const auto& positionChannel = asset.channels[static_cast<size_t>(Channel::Position)];
	if (!positionChannel.IsUsed())
	{
		return MakeError("the mesh '{}' has no positions", asset.name);
	}
	size_t end = 0;
	auto streams = LayOutStreams(asset, &end);
	if (!streams)
	{
		return streams.GetError();
	}
	if (end > vertexData.size() || (vertexData.size() - end) >= 16)
	{
		return MakeError("the vertex streams of '{}' need {} bytes, but the data has {}", asset.name, end, vertexData.size());
	}

	mesh::Mesh result;
	result.name = asset.name;
	auto channel = [&](Channel which) -> const ChannelInfo& { return asset.channels[static_cast<size_t>(which)]; };
	auto stream = [&](const ChannelInfo& info) -> const StreamLayout& { return (*streams)[info.stream]; };

	result.positions = ReadAttribute<3>(asset, positionChannel, stream(positionChannel), vertexData, 0.0f);
	if (const auto& normal = channel(Channel::Normal); normal.IsUsed())
	{
		result.normals = ReadAttribute<3>(asset, normal, stream(normal), vertexData, 0.0f);
	}
	if (const auto& tangent = channel(Channel::Tangent); tangent.IsUsed())
	{
		result.tangents = ReadAttribute<4>(asset, tangent, stream(tangent), vertexData, 1.0f);
	}
	if (const auto& colour = channel(Channel::Colour); colour.IsUsed())
	{
		result.colours = ReadAttribute<4>(asset, colour, stream(colour), vertexData, 1.0f);
	}
	for (size_t set = 0; set < mesh::k_MaxTexCoordSets; ++set)
	{
		const auto& texCoord = asset.channels[static_cast<size_t>(Channel::TexCoord0) + set];
		if (texCoord.IsUsed())
		{
			result.texCoords[set] = ReadAttribute<2>(asset, texCoord, stream(texCoord), vertexData, 0.0f);
		}
	}

	const size_t indexSize = asset.use32BitIndices ? 4 : 2;
	for (const auto& subMesh : asset.subMeshes)
	{
		const auto first = static_cast<size_t>(subMesh.firstByte);
		const auto count = static_cast<size_t>(subMesh.indexCount);
		if (first > asset.indexBuffer.size() || count > (asset.indexBuffer.size() - first) / indexSize)
		{
			return MakeError("a sub-mesh of '{}' is outside the index buffer", asset.name);
		}
		std::vector<uint32_t> indices(count);
		for (size_t i = 0; i < count; ++i)
		{
			uint32_t index = 0;
			std::memcpy(&index, asset.indexBuffer.data() + first + i * indexSize, indexSize);
			indices[i] = index + subMesh.baseVertex;
			if (indices[i] >= asset.vertexCount)
			{
				return MakeError("a sub-mesh of '{}' uses the vertex {} of {}", asset.name, indices[i], asset.vertexCount);
			}
		}

		mesh::SubMesh out;
		if (subMesh.topology == Topology::Triangles)
		{
			if (count % 3 != 0)
			{
				return MakeError("a sub-mesh of '{}' has {} triangle indices", asset.name, count);
			}
			out.indices = std::move(indices);
		}
		else if (subMesh.topology == Topology::Quads)
		{
			for (size_t i = 0; i + 3 < count; i += 4)
			{
				out.indices.insert(out.indices.end(),
				                   {indices[i], indices[i + 1], indices[i + 2], indices[i], indices[i + 2], indices[i + 3]});
			}
		}
		else
		{
			return MakeError("a sub-mesh of '{}' has the topology {}, which is not supported", asset.name,
			                 static_cast<int32_t>(subMesh.topology));
		}
		result.subMeshes.push_back(std::move(out));
	}
	return result;
}

Result<std::vector<std::byte>> ReadStreamRange(unityfs::AssetSet& assets, const StreamingInfo& stream, uint64_t offset,
                                               uint64_t size)
{
	if (offset > stream.size || size > stream.size - offset)
	{
		return MakeError("the range {}+{} is not in the {} bytes of stream data", offset, size, stream.size);
	}
	// The data is in a stream file of the bundle, for example "sharedassets1.assets.resS".
	const auto slash = stream.path.find_last_of('/');
	const auto name = slash == std::string::npos ? stream.path : stream.path.substr(slash + 1);
	const auto* streamNode = assets.GetBundle().FindNode(name);
	if (streamNode == nullptr)
	{
		return MakeError("the stream file '{}' is not in the bundle", stream.path);
	}
	std::vector<std::byte> data(static_cast<size_t>(size));
	if (auto read = assets.GetBundle().ReadNode(*streamNode, stream.offset + offset, data); !read)
	{
		return read.GetError();
	}
	return data;
}

Result<mesh::Mesh> LoadMesh(unityfs::AssetSet& assets, std::string_view nodePath, int64_t pathId)
{
	auto location = assets.Resolve(nodePath, unityfs::PPtr {.fileId = 0, .pathId = pathId});
	if (!location)
	{
		return location.GetError();
	}
	if (location->object->classId != static_cast<int32_t>(unityfs::ClassId::Mesh))
	{
		return MakeError("the object {} is class {}, not a Mesh", pathId, location->object->classId);
	}
	auto data = assets.Read(*location);
	if (!data)
	{
		return data.GetError();
	}
	auto asset = ReadMeshAsset(*data);
	if (!asset)
	{
		return MakeError("mesh {}: {}", pathId, asset.GetError().message);
	}
	if (asset->streamData.size == 0)
	{
		return DecodeMesh(*asset, asset->vertexData);
	}

	auto streamData = ReadStreamRange(assets, asset->streamData, 0, asset->streamData.size);
	if (!streamData)
	{
		return MakeError("mesh '{}': {}", asset->name, streamData.GetError().message);
	}
	return DecodeMesh(*asset, *streamData);
}

} // namespace moa::unitymesh
