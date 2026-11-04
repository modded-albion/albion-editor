/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/unityfs/SerializedFile.h"

#include <algorithm>

#include <moa/common/BinaryReader.h>

namespace moa::unityfs
{

namespace
{
constexpr uint32_t k_MinFormat = 22;
constexpr uint32_t k_MaxFormat = 23;
// A sane limit for counts in the metadata. A larger count means bad data.
constexpr int32_t k_MaxCount = 50'000'000;

template <size_t N>
void ReadArray(BinaryReader& reader, std::array<uint8_t, N>& out)
{
	const auto bytes = reader.ReadBytes(N);
	if (bytes.size() == N)
	{
		std::ranges::transform(bytes, out.begin(), [](std::byte value) { return static_cast<uint8_t>(value); });
	}
}

[[nodiscard]] bool CountIsValid(int32_t count, size_t remaining, size_t minimumItemSize)
{
	return count >= 0 && count <= k_MaxCount && static_cast<size_t>(count) <= remaining / minimumItemSize;
}
} // namespace

Result<size_t> SerializedFile::MetadataEnd(std::span<const std::byte> header)
{
	BinaryReader reader(header, Endian::Big);
	reader.Skip(8);
	const auto format = reader.Read<uint32_t>();
	reader.Skip(4 + 4); // The old data offset, the endianness and three reserved bytes.
	const auto metadataSize = reader.Read<uint32_t>();
	if (reader.Failed())
	{
		return MakeError("the serialized file header is shorter than {} bytes", k_HeaderSize);
	}
	if (format < k_MinFormat || format > k_MaxFormat)
	{
		return MakeError("the serialized file format {} is not supported", format);
	}
	return k_HeaderSize + static_cast<size_t>(metadataSize);
}

Result<SerializedFile> SerializedFile::Parse(std::span<const std::byte> data)
{
	auto end = MetadataEnd(data);
	if (!end)
	{
		return end.GetError();
	}
	if (data.size() < *end)
	{
		return MakeError("the metadata needs {} bytes, but only {} are there", *end, data.size());
	}

	SerializedFile file;
	BinaryReader header(data, Endian::Big);
	header.Skip(8);
	file._format = header.Read<uint32_t>();
	header.Skip(4);
	const auto endian = header.Read<uint8_t>();
	header.Skip(3 + 4);
	file._fileSize = header.Read<uint64_t>();
	file._dataOffset = header.Read<uint64_t>();

	BinaryReader reader(data.first(*end), endian == 0 ? Endian::Little : Endian::Big);
	reader.Seek(k_HeaderSize);
	file._unityVersion = reader.ReadCString();
	file._platform = reader.Read<int32_t>();
	file._typeTrees = reader.Read<uint8_t>() != 0;
	if (file._typeTrees)
	{
		return MakeError("files with type trees are not supported yet");
	}

	const auto typeCount = reader.Read<int32_t>();
	if (!CountIsValid(typeCount, reader.Remaining(), 23))
	{
		return MakeError("the type count {} is not valid", typeCount);
	}
	file._types.resize(static_cast<size_t>(typeCount));
	for (auto& type : file._types)
	{
		type.classId = reader.Read<int32_t>();
		type.stripped = reader.Read<uint8_t>() != 0;
		type.scriptTypeIndex = reader.Read<int16_t>();
		if (type.classId == static_cast<int32_t>(ClassId::MonoBehaviour))
		{
			ReadArray(reader, type.scriptId);
		}
		ReadArray(reader, type.typeHash);
	}

	const auto objectCount = reader.Read<int32_t>();
	if (!CountIsValid(objectCount, reader.Remaining(), 24))
	{
		return MakeError("the object count {} is not valid", objectCount);
	}
	file._objects.resize(static_cast<size_t>(objectCount));
	file._objectIndex.reserve(static_cast<size_t>(objectCount));
	const auto dataSize = file._fileSize > file._dataOffset ? file._fileSize - file._dataOffset : 0;
	for (size_t i = 0; i < file._objects.size(); ++i)
	{
		auto& object = file._objects[i];
		reader.Align(4);
		object.tableOffset = reader.Position();
		object.pathId = reader.Read<int64_t>();
		object.byteStart = reader.Read<uint64_t>();
		object.byteSize = reader.Read<uint32_t>();
		object.typeIndex = reader.Read<int32_t>();
		if (object.typeIndex < 0 || static_cast<size_t>(object.typeIndex) >= file._types.size())
		{
			return MakeError("the object {} has the type index {}, outside the {} types", object.pathId, object.typeIndex,
			                 file._types.size());
		}
		if (object.byteStart > dataSize || object.byteSize > dataSize - object.byteStart)
		{
			return MakeError("the object {} is not in the data section", object.pathId);
		}
		object.classId = file._types[static_cast<size_t>(object.typeIndex)].classId;
		file._objectIndex.emplace(object.pathId, i);
	}

	const auto scriptCount = reader.Read<int32_t>();
	if (!CountIsValid(scriptCount, reader.Remaining(), 12))
	{
		return MakeError("the script count {} is not valid", scriptCount);
	}
	file._scripts.resize(static_cast<size_t>(scriptCount));
	for (auto& script : file._scripts)
	{
		script.fileId = reader.Read<int32_t>();
		reader.Align(4);
		script.pathId = reader.Read<int64_t>();
	}

	const auto externalCount = reader.Read<int32_t>();
	if (!CountIsValid(externalCount, reader.Remaining(), 22))
	{
		return MakeError("the external file count {} is not valid", externalCount);
	}
	file._externals.resize(static_cast<size_t>(externalCount));
	for (auto& external : file._externals)
	{
		static_cast<void>(reader.ReadCString()); // An empty text that Unity keeps for old files.
		ReadArray(reader, external.guid);
		external.type = reader.Read<int32_t>();
		external.path = reader.ReadCString();
	}

	if (reader.Failed())
	{
		return MakeError("the metadata is shorter than its fields");
	}
	return file;
}

Result<SerializedFile> SerializedFile::Open(Bundle& bundle, const Node& node)
{
	std::vector<std::byte> header(std::min<size_t>(k_HeaderSize, static_cast<size_t>(node.size)));
	if (auto read = bundle.ReadNode(node, 0, header); !read)
	{
		return read.GetError();
	}
	auto end = MetadataEnd(header);
	if (!end)
	{
		return MakeError("{}: {}", node.path, end.GetError().message);
	}
	if (*end > node.size)
	{
		return MakeError("{}: the metadata is larger than the file", node.path);
	}
	std::vector<std::byte> metadata(*end);
	if (auto read = bundle.ReadNode(node, 0, metadata); !read)
	{
		return read.GetError();
	}
	auto file = Parse(metadata);
	if (!file)
	{
		return MakeError("{}: {}", node.path, file.GetError().message);
	}
	return file;
}

const ObjectInfo* SerializedFile::FindObject(int64_t pathId) const
{
	const auto it = _objectIndex.find(pathId);
	return it == _objectIndex.end() ? nullptr : &_objects[it->second];
}

Result<std::vector<std::byte>> SerializedFile::ReadObject(Bundle& bundle, const Node& node, const ObjectInfo& object) const
{
	std::vector<std::byte> data(object.byteSize);
	if (auto read = bundle.ReadNode(node, _dataOffset + object.byteStart, data); !read)
	{
		return read.GetError();
	}
	return data;
}

} // namespace moa::unityfs
