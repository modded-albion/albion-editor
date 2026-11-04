/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/unitymesh/UnityMeshWriter.h"

#include <cmath>
#include <cstdint>
#include <cstring>

#include <algorithm>
#include <array>
#include <bit>
#include <format>
#include <limits>

#include <moa/common/BinaryReader.h>

namespace moa::unitymesh
{

namespace
{
/// Add little-endian values to a byte buffer, as a Unity object holds them.
class ObjectWriter
{
public:
	template <typename T>
	void Add(T value)
	{
		const auto bits = std::bit_cast<std::array<std::byte, sizeof(T)>>(value);
		bytes.insert(bytes.end(), bits.begin(), bits.end());
	}
	void Raw(std::span<const std::byte> data) { bytes.insert(bytes.end(), data.begin(), data.end()); }
	void Align() { bytes.resize((bytes.size() + 3) / 4 * 4); }
	void AlignedString(const std::string& text)
	{
		Add(static_cast<uint32_t>(text.size()));
		Raw(std::as_bytes(std::span(text)));
		Align();
	}
	void ByteArray(std::span<const std::byte> data)
	{
		Add(static_cast<uint32_t>(data.size()));
		Raw(data);
		Align();
	}

	std::vector<std::byte> bytes;
};

[[nodiscard]] uint16_t FloatToHalf(float value)
{
	const auto bits = std::bit_cast<uint32_t>(value);
	const uint32_t sign = (bits >> 16) & 0x8000u;
	const int32_t exponent = static_cast<int32_t>((bits >> 23) & 0xffu);
	uint32_t mantissa = bits & 0x7fffffu;
	if (exponent == 0xff)
	{
		// Infinity stays infinity; a NaN keeps a mantissa that is not zero.
		return static_cast<uint16_t>(sign | 0x7c00u | (mantissa != 0 ? 0x200u | (mantissa >> 13) : 0u));
	}
	int32_t halfExponent = exponent - 127 + 15;
	if (halfExponent >= 0x1f)
	{
		return static_cast<uint16_t>(sign | 0x7c00u);
	}
	if (halfExponent <= 0)
	{
		// A subnormal half, or zero.
		if (halfExponent < -10)
		{
			return static_cast<uint16_t>(sign);
		}
		mantissa |= 0x800000u;
		const auto shift = static_cast<uint32_t>(14 - halfExponent);
		uint32_t half = mantissa >> shift;
		const uint32_t rest = mantissa & ((1u << shift) - 1u);
		const uint32_t halfway = 1u << (shift - 1);
		if (rest > halfway || (rest == halfway && (half & 1u) != 0))
		{
			++half;
		}
		return static_cast<uint16_t>(sign | half);
	}
	// Round to the nearest even value. A carry from the mantissa goes into the exponent correctly.
	uint32_t half = sign | static_cast<uint32_t>(halfExponent) << 10 | (mantissa >> 13);
	const uint32_t rest = mantissa & 0x1fffu;
	if (rest > 0x1000u || (rest == 0x1000u && (half & 1u) != 0))
	{
		++half;
	}
	return static_cast<uint16_t>(half);
}

template <typename T>
[[nodiscard]] T RoundClamp(float value, float low, float high)
{
	if (std::isnan(value))
	{
		return T {};
	}
	return static_cast<T>(std::lround(std::clamp(value, low, high)));
}

/// Write one component of a vertex attribute: the inverse of the reader's conversion.
void WriteComponent(VertexFormat format, float value, std::byte* target)
{
	auto put = [target](auto stored) { std::memcpy(target, &stored, sizeof(stored)); };
	switch (format)
	{
	case VertexFormat::Float32:
		put(value);
		return;
	case VertexFormat::Float16:
		put(FloatToHalf(value));
		return;
	case VertexFormat::UNorm8:
		put(RoundClamp<uint8_t>(value * 255.0f, 0.0f, 255.0f));
		return;
	case VertexFormat::SNorm8:
		put(RoundClamp<int8_t>(value * 127.0f, -127.0f, 127.0f));
		return;
	case VertexFormat::UNorm16:
		put(RoundClamp<uint16_t>(value * 65535.0f, 0.0f, 65535.0f));
		return;
	case VertexFormat::SNorm16:
		put(RoundClamp<int16_t>(value * 32767.0f, -32767.0f, 32767.0f));
		return;
	case VertexFormat::UInt8:
		put(RoundClamp<uint8_t>(value, 0.0f, 255.0f));
		return;
	case VertexFormat::SInt8:
		put(RoundClamp<int8_t>(value, -128.0f, 127.0f));
		return;
	case VertexFormat::UInt16:
		put(RoundClamp<uint16_t>(value, 0.0f, 65535.0f));
		return;
	case VertexFormat::SInt16:
		put(RoundClamp<int16_t>(value, -32768.0f, 32767.0f));
		return;
	case VertexFormat::UInt32:
		put(static_cast<uint32_t>(std::max(0.0f, std::round(value))));
		return;
	case VertexFormat::SInt32:
		put(static_cast<int32_t>(std::round(value)));
		return;
	}
}

/// Write the components of one attribute for every vertex. The neutral attribute gives the first components; the
/// other components keep the bytes that are already in `data`.
template <size_t N>
void WriteAttribute(const std::vector<std::array<float, N>>& values, const ChannelInfo& channel, const StreamLayout& stream,
                    std::span<std::byte> data)
{
	const auto componentSize = FormatSize(channel.format);
	const auto components = std::min<size_t>(channel.dimension, N);
	for (size_t vertex = 0; vertex < values.size(); ++vertex)
	{
		auto* base = data.data() + stream.offset + vertex * stream.stride + channel.offset;
		for (size_t component = 0; component < components; ++component)
		{
			WriteComponent(channel.format, values[vertex][component], base + component * componentSize);
		}
	}
}

/// Write a default value in every component of an attribute that the neutral mesh does not have.
void FillAttribute(size_t vertexCount, const ChannelInfo& channel, const StreamLayout& stream, std::span<std::byte> data,
                   std::span<const float> value)
{
	const auto componentSize = FormatSize(channel.format);
	for (size_t vertex = 0; vertex < vertexCount; ++vertex)
	{
		auto* base = data.data() + stream.offset + vertex * stream.stride + channel.offset;
		for (size_t component = 0; component < channel.dimension; ++component)
		{
			WriteComponent(channel.format, component < value.size() ? value[component] : 0.0f,
			               base + component * componentSize);
		}
	}
}

struct Bounds
{
	std::array<float, 3> low {std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
	                          std::numeric_limits<float>::max()};
	std::array<float, 3> high {std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest(),
	                           std::numeric_limits<float>::lowest()};
	bool empty = true;

	void Add(const std::array<float, 3>& point)
	{
		for (size_t axis = 0; axis < 3; ++axis)
		{
			low[axis] = std::min(low[axis], point[axis]);
			high[axis] = std::max(high[axis], point[axis]);
		}
		empty = false;
	}
	void Write(std::array<float, 3>& center, std::array<float, 3>& extent) const
	{
		for (size_t axis = 0; axis < 3; ++axis)
		{
			center[axis] = empty ? 0.0f : (low[axis] + high[axis]) * 0.5f;
			extent[axis] = empty ? 0.0f : (high[axis] - low[axis]) * 0.5f;
		}
	}
};

/// Make smooth vertex normals from the triangles, weighted by the area of each triangle.
[[nodiscard]] std::vector<std::array<float, 3>> MakeNormals(const mesh::Mesh& mesh)
{
	std::vector<std::array<float, 3>> normals(mesh.VertexCount(), {0.0f, 0.0f, 0.0f});
	for (const auto& subMesh : mesh.subMeshes)
	{
		for (size_t i = 0; i + 2 < subMesh.indices.size(); i += 3)
		{
			const auto& a = mesh.positions[subMesh.indices[i]];
			const auto& b = mesh.positions[subMesh.indices[i + 1]];
			const auto& c = mesh.positions[subMesh.indices[i + 2]];
			const std::array<float, 3> ab {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
			const std::array<float, 3> ac {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
			// The game space is left-handed with clockwise front faces, so ab x ac points out of the front face.
			const std::array<float, 3> cross {ab[1] * ac[2] - ab[2] * ac[1], ab[2] * ac[0] - ab[0] * ac[2],
			                                  ab[0] * ac[1] - ab[1] * ac[0]};
			for (size_t corner = 0; corner < 3; ++corner)
			{
				auto& normal = normals[subMesh.indices[i + corner]];
				for (size_t axis = 0; axis < 3; ++axis)
				{
					normal[axis] += cross[axis];
				}
			}
		}
	}
	for (auto& normal : normals)
	{
		const auto length = std::sqrt(normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2]);
		normal = length > 0.0f ? std::array<float, 3> {normal[0] / length, normal[1] / length, normal[2] / length}
		                       : std::array<float, 3> {0.0f, 1.0f, 0.0f};
	}
	return normals;
}

/// Remove the baked collision meshes from the bytes after the bounds, and keep the flags, the options and the metrics.
[[nodiscard]] Result<std::vector<std::byte>> ClearCollisionMeshes(std::span<const std::byte> afterBounds)
{
	BinaryReader reader(afterBounds);
	const auto flags = reader.ReadBytes(8); // The usage flags and the cooking options.
	for (int i = 0; i < 2; ++i)
	{
		const auto count = reader.Read<uint32_t>();
		reader.Skip(count);
		reader.Align(4);
	}
	const auto metrics = reader.ReadBytes(8);
	if (reader.Failed() || reader.Remaining() != 0)
	{
		return MakeError("the part after the bounds has {} bytes, which is not the known layout", afterBounds.size());
	}
	ObjectWriter writer;
	writer.Raw(flags);
	writer.Add(uint32_t {0});
	writer.Add(uint32_t {0});
	writer.Raw(metrics);
	return std::move(writer.bytes);
}

constexpr size_t k_EmptyShapesAndSkinSize = 36;

/// Make the level of detail part that every mesh of the game has: no selection curve, one level, and for each
/// sub-mesh one empty range, which means the whole sub-mesh.
[[nodiscard]] std::vector<std::byte> SingleLevelOfDetail(size_t subMeshCount)
{
	ObjectWriter writer;
	writer.Add(0.0f);
	writer.Add(0.0f);
	writer.Add(int32_t {1});
	writer.Add(static_cast<int32_t>(subMeshCount));
	for (size_t i = 0; i < subMeshCount; ++i)
	{
		writer.Add(int32_t {1});
		writer.Add(uint32_t {0});
		writer.Add(uint32_t {0});
	}
	return std::move(writer.bytes);
}
} // namespace

std::vector<std::byte> WriteMeshAsset(const MeshAsset& asset)
{
	ObjectWriter writer;
	writer.AlignedString(asset.name);
	writer.Add(static_cast<uint32_t>(asset.subMeshes.size()));
	for (const auto& subMesh : asset.subMeshes)
	{
		writer.Add(subMesh.firstByte);
		writer.Add(subMesh.indexCount);
		writer.Add(static_cast<int32_t>(subMesh.topology));
		writer.Add(subMesh.baseVertex);
		writer.Add(subMesh.firstVertex);
		writer.Add(subMesh.vertexCount);
		for (const auto value : subMesh.center)
		{
			writer.Add(value);
		}
		for (const auto value : subMesh.extent)
		{
			writer.Add(value);
		}
	}
	if (asset.raw.shapesAndSkin.empty())
	{
		writer.bytes.resize(writer.bytes.size() + k_EmptyShapesAndSkinSize);
	}
	else
	{
		writer.Raw(asset.raw.shapesAndSkin);
	}
	writer.Add(asset.compression);
	writer.Add(static_cast<uint8_t>(asset.readable ? 1 : 0));
	writer.Add(asset.raw.keepVertices);
	writer.Add(asset.raw.keepIndices);
	writer.Align();
	writer.Add(static_cast<int32_t>(asset.use32BitIndices ? 1 : 0));
	writer.ByteArray(asset.indexBuffer);

	writer.Add(asset.vertexCount);
	writer.Add(static_cast<uint32_t>(asset.raw.channelCount));
	for (size_t i = 0; i < asset.raw.channelCount; ++i)
	{
		const auto& channel = asset.channels[i];
		writer.Add(channel.stream);
		writer.Add(channel.offset);
		writer.Add(static_cast<uint8_t>(channel.format));
		writer.Add(static_cast<uint8_t>((channel.flags << 4) | (channel.dimension & 0x0f)));
	}
	writer.ByteArray(asset.vertexData);

	writer.Raw(asset.raw.compressedMesh);
	for (const auto value : asset.center)
	{
		writer.Add(value);
	}
	for (const auto value : asset.extent)
	{
		writer.Add(value);
	}
	writer.Raw(asset.raw.afterBounds);
	writer.Add(asset.streamData.offset);
	writer.Add(asset.streamData.size);
	writer.AlignedString(asset.streamData.path);
	writer.Raw(asset.raw.levelsOfDetail);
	return std::move(writer.bytes);
}

Result<std::vector<std::byte>> EncodeVertices(const mesh::Mesh& mesh, const MeshAsset& layout, std::span<const std::byte> base)
{
	MeshAsset sized = layout;
	sized.vertexCount = static_cast<uint32_t>(mesh.VertexCount());
	size_t end = 0;
	auto streams = LayOutStreams(sized, &end);
	if (!streams)
	{
		return streams.GetError();
	}
	const bool useBase = !base.empty();
	if (useBase && (base.size() < end || layout.vertexCount != sized.vertexCount))
	{
		return MakeError("the base vertex data of '{}' does not have the same vertex count and layout", layout.name);
	}
	std::vector<std::byte> data = useBase ? std::vector<std::byte>(base.begin(), base.end()) : std::vector<std::byte>(end);

	auto channel = [&](Channel which) -> const ChannelInfo& { return layout.channels[static_cast<size_t>(which)]; };
	auto stream = [&](const ChannelInfo& info) -> const StreamLayout& { return (*streams)[info.stream]; };
	const auto count = mesh.VertexCount();
	auto writeOrFill = [&]<size_t N>(const std::vector<std::array<float, N>>& values, Channel which,
	                                 std::span<const float> fallback) {
		const auto& info = channel(which);
		if (!info.IsUsed())
		{
			return;
		}
		if (!values.empty())
		{
			WriteAttribute(values, info, stream(info), data);
		}
		else if (!useBase)
		{
			FillAttribute(count, info, stream(info), data, fallback);
		}
	};

	constexpr std::array<float, 4> k_DefaultTangent {1.0f, 0.0f, 0.0f, 1.0f};
	constexpr std::array<float, 4> k_White {1.0f, 1.0f, 1.0f, 1.0f};
	writeOrFill(mesh.positions, Channel::Position, {});
	writeOrFill(mesh.normals.empty() && !useBase && channel(Channel::Normal).IsUsed() ? MakeNormals(mesh) : mesh.normals,
	            Channel::Normal, {});
	writeOrFill(mesh.tangents, Channel::Tangent, k_DefaultTangent);
	writeOrFill(mesh.colours, Channel::Colour, k_White);
	for (size_t set = 0; set < mesh::k_MaxTexCoordSets; ++set)
	{
		writeOrFill(mesh.texCoords[set], static_cast<Channel>(static_cast<size_t>(Channel::TexCoord0) + set), {});
	}
	return data;
}

Result<MeshAsset> ReplaceGeometry(const MeshAsset& original, const mesh::Mesh& replacement, const ReplaceOptions& options,
                                  std::vector<std::string>* warnings)
{
	auto warn = [warnings](std::string text) {
		if (warnings != nullptr)
		{
			warnings->push_back(std::move(text));
		}
	};
	if (original.compression != 0)
	{
		return MakeError("the mesh '{}' uses mesh compression {}; the writer does not make compressed meshes", original.name,
		                 original.compression);
	}
	if ((original.blendShapeCount != 0 || original.bindPoseCount != 0) && !options.dropSkinAndShapes)
	{
		return MakeError("the mesh '{}' has {} blend shapes and {} bind poses; they refer to the old vertices", original.name,
		                 original.blendShapeCount, original.bindPoseCount);
	}
	if (replacement.positions.empty())
	{
		return MakeError("the new mesh has no vertices");
	}
	if (!original.channels[static_cast<size_t>(Channel::Position)].IsUsed())
	{
		return MakeError("the mesh '{}' has no position channel to keep", original.name);
	}
	for (size_t i = 0; i < replacement.subMeshes.size(); ++i)
	{
		for (const auto index : replacement.subMeshes[i].indices)
		{
			if (index >= replacement.VertexCount())
			{
				return MakeError("sub-mesh {} of the new mesh uses the vertex {} of {}", i, index, replacement.VertexCount());
			}
		}
	}

	MeshAsset result = original;
	result.vertexCount = static_cast<uint32_t>(replacement.VertexCount());
	result.blendShapeCount = 0;
	result.bindPoseCount = 0;
	if (original.blendShapeCount != 0 || original.bindPoseCount != 0)
	{
		result.raw.shapesAndSkin.assign(k_EmptyShapesAndSkinSize, std::byte {0});
		warn(std::format("removed {} blend shapes and {} bind poses", original.blendShapeCount, original.bindPoseCount));
	}

	// Tell the user about attributes that the layout cannot keep, and about defaults that the encoder makes.
	auto used = [&](Channel which) { return original.channels[static_cast<size_t>(which)].IsUsed(); };
	if (!replacement.normals.empty() && !used(Channel::Normal))
	{
		warn("the layout has no normals; the normals of the new mesh are not written");
	}
	if (replacement.normals.empty() && used(Channel::Normal))
	{
		warn("the new mesh has no normals; the writer makes smooth normals");
	}
	if (replacement.tangents.empty() && used(Channel::Tangent))
	{
		warn("the new mesh has no tangents; the writer uses (1, 0, 0, 1)");
	}
	if (!replacement.colours.empty() && !used(Channel::Colour))
	{
		warn("the layout has no vertex colours; the colours of the new mesh are not written");
	}
	for (size_t set = 0; set < mesh::k_MaxTexCoordSets; ++set)
	{
		const auto which = static_cast<Channel>(static_cast<size_t>(Channel::TexCoord0) + set);
		if (!replacement.texCoords[set].empty() && !used(which))
		{
			warn(std::format("the layout has no texture coordinate set {}; the set is not written", set));
		}
		if (replacement.texCoords[set].empty() && used(which))
		{
			warn(std::format("the new mesh has no texture coordinate set {}; the writer uses zero", set));
		}
	}

	auto vertices = EncodeVertices(replacement, result);
	if (!vertices)
	{
		return vertices.GetError();
	}
	result.vertexData = std::move(*vertices);
	result.streamData = {};

	// The index buffer: 16-bit indices when every vertex fits, unless the original used 32-bit indices.
	result.use32BitIndices = original.use32BitIndices || replacement.VertexCount() > 0xffff;
	const size_t indexSize = result.use32BitIndices ? 4 : 2;
	result.indexBuffer.clear();
	result.subMeshes.clear();
	Bounds all;
	for (const auto& position : replacement.positions)
	{
		all.Add(position);
	}
	for (const auto& subMesh : replacement.subMeshes)
	{
		UnitySubMesh out;
		out.firstByte = static_cast<uint32_t>(result.indexBuffer.size());
		out.indexCount = static_cast<uint32_t>(subMesh.indices.size());
		out.topology = Topology::Triangles;
		Bounds bounds;
		uint32_t lowest = std::numeric_limits<uint32_t>::max();
		uint32_t highest = 0;
		for (const auto index : subMesh.indices)
		{
			lowest = std::min(lowest, index);
			highest = std::max(highest, index);
			bounds.Add(replacement.positions[index]);
			const auto bytes = std::bit_cast<std::array<std::byte, 4>>(index);
			result.indexBuffer.insert(result.indexBuffer.end(), bytes.begin(),
			                          bytes.begin() + static_cast<std::ptrdiff_t>(indexSize));
		}
		out.firstVertex = subMesh.indices.empty() ? 0 : lowest;
		out.vertexCount = subMesh.indices.empty() ? 0 : highest - lowest + 1;
		bounds.Write(out.center, out.extent);
		result.subMeshes.push_back(out);
	}
	all.Write(result.center, result.extent);
	result.raw.levelsOfDetail = SingleLevelOfDetail(result.subMeshes.size());

	auto afterBounds = ClearCollisionMeshes(original.raw.afterBounds);
	if (!afterBounds)
	{
		return afterBounds.GetError();
	}
	if (afterBounds->size() != original.raw.afterBounds.size())
	{
		warn("removed the baked collision meshes; Unity bakes them again if a collider needs them");
	}
	result.raw.afterBounds = std::move(*afterBounds);
	return result;
}

} // namespace moa::unitymesh
