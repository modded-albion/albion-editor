/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/unityfs/SerializedFileWriter.h"

#include <cstdint>

#include <algorithm>
#include <array>
#include <bit>
#include <optional>
#include <unordered_map>

#include "moa/unityfs/SerializedFile.h"

namespace moa::unityfs
{

namespace
{
constexpr uint32_t k_Format = 23;
constexpr int32_t k_PlatformWindows64 = 19;
constexpr size_t k_DataAlignment = 16;
constexpr size_t k_ObjectAlignment = 16; // The game data aligns every object to 16 bytes.

/// Add values to a byte buffer in little-endian or big-endian order.
class Writer
{
public:
	template <typename T>
	void Add(T value, bool big = false)
	{
		auto bits = std::bit_cast<std::array<std::byte, sizeof(T)>>(value);
		if (big == (std::endian::native == std::endian::little))
		{
			std::ranges::reverse(bits);
		}
		bytes.insert(bytes.end(), bits.begin(), bits.end());
	}
	void CString(const std::string& text)
	{
		for (const auto c : text)
		{
			bytes.push_back(static_cast<std::byte>(c));
		}
		bytes.push_back(std::byte {0});
	}
	void Raw(std::span<const std::byte> data) { bytes.insert(bytes.end(), data.begin(), data.end()); }
	void Zeros(size_t count) { bytes.resize(bytes.size() + count); }
	void AlignTo(size_t alignment, size_t base = 0)
	{
		const auto position = base + bytes.size();
		Zeros((position + alignment - 1) / alignment * alignment - position);
	}

	std::vector<std::byte> bytes;
};

} // namespace

std::vector<std::byte> EncodeTextAsset(std::string_view name, std::span<const std::byte> bytes)
{
	Writer data;
	data.Add(static_cast<uint32_t>(name.size()));
	data.Raw(std::as_bytes(std::span(name)));
	data.AlignTo(4);
	data.Add(static_cast<uint32_t>(bytes.size()));
	data.Raw(bytes);
	data.AlignTo(4); // The game pads the text to 4 bytes, as it pads the name.
	return std::move(data.bytes);
}

Result<std::vector<std::byte>> WriteTextAssetFile(std::span<const TextAssetInput> assets, const std::string& unityVersion)
{
	std::vector<std::vector<std::byte>> objects;
	objects.reserve(assets.size());
	for (const auto& asset : assets)
	{
		objects.push_back(EncodeTextAsset(asset.name, asset.bytes));
	}

	// The metadata follows the 48 bytes of the header. The object table aligns to 4 bytes from the start of the file.
	Writer metadata;
	metadata.CString(unityVersion);
	metadata.Add(k_PlatformWindows64);
	metadata.Add(uint8_t {0}); // No type trees.
	metadata.Add(int32_t {1});
	metadata.Add(static_cast<int32_t>(ClassId::TextAsset));
	metadata.Add(uint8_t {0});
	metadata.Add(int16_t {-1});
	metadata.Zeros(16);
	metadata.Add(static_cast<int32_t>(objects.size()));
	uint64_t start = 0;
	for (size_t i = 0; i < objects.size(); ++i)
	{
		metadata.AlignTo(4, SerializedFile::k_HeaderSize);
		metadata.Add(static_cast<int64_t>(i + 1));
		metadata.Add(start);
		metadata.Add(static_cast<uint32_t>(objects[i].size()));
		metadata.Add(int32_t {0});
		start = (start + objects[i].size() + k_ObjectAlignment - 1) / k_ObjectAlignment * k_ObjectAlignment;
	}
	metadata.Add(int32_t {0}); // Scripts.
	metadata.Add(int32_t {0}); // External files.

	const uint64_t dataOffset =
	    (SerializedFile::k_HeaderSize + metadata.bytes.size() + k_DataAlignment - 1) / k_DataAlignment * k_DataAlignment;
	Writer data;
	for (size_t i = 0; i < objects.size(); ++i)
	{
		data.AlignTo(k_ObjectAlignment);
		data.Raw(objects[i]);
	}
	const uint64_t fileSize = dataOffset + data.bytes.size();

	Writer file;
	file.Add(uint32_t {0}, true);
	file.Add(uint32_t {0}, true);
	file.Add(k_Format, true);
	file.Add(uint32_t {0}, true);
	file.Add(uint8_t {0}); // Little-endian metadata and objects.
	file.Zeros(3);
	file.Add(static_cast<uint32_t>(metadata.bytes.size()), true);
	file.Add(fileSize, true);
	file.Add(dataOffset, true);
	file.Add(uint64_t {0}, true);
	file.Raw(metadata.bytes);
	file.Zeros(dataOffset - file.bytes.size());
	file.Raw(data.bytes);
	return std::move(file.bytes);
}

uint64_t ContentSize(const NodeContent& content)
{
	uint64_t size = 0;
	for (const auto& part : content)
	{
		size += part.size;
	}
	return size;
}

Result<std::vector<std::byte>> MaterializeContent(Bundle& bundle, const Node& original, const NodeContent& content)
{
	std::vector<std::byte> result(static_cast<size_t>(ContentSize(content)));
	size_t position = 0;
	for (const auto& part : content)
	{
		const auto target = std::span(result).subspan(position, static_cast<size_t>(part.size));
		if (part.sourceOffset)
		{
			if (auto read = bundle.ReadNode(original, *part.sourceOffset, target); !read)
			{
				return read.GetError();
			}
		}
		else if (part.bytes)
		{
			std::ranges::copy(*part.bytes, target.begin());
		}
		position += target.size();
	}
	return result;
}

Result<NodeContent> RewriteSerializedFile(Bundle& bundle, const Node& node, const SerializedFile& file,
                                          std::span<const ObjectReplacement> replacements)
{
	if (file.GetFormat() < 22)
	{
		return MakeError("the writer needs format 22 or later; '{}' has {}", node.path, file.GetFormat());
	}
	std::unordered_map<int64_t, const ObjectReplacement*> replacing;
	for (const auto& replacement : replacements)
	{
		if (file.FindObject(replacement.pathId) == nullptr)
		{
			return MakeError("'{}' has no object {}", node.path, replacement.pathId);
		}
		if (replacement.data.size() > 0xffffffffu)
		{
			return MakeError("the new data of object {} is too large", replacement.pathId);
		}
		replacing[replacement.pathId] = &replacement;
	}

	// Read the header and the metadata. The writer changes the object table and the file size in a copy of them.
	std::vector<std::byte> header(SerializedFile::k_HeaderSize);
	if (auto read = bundle.ReadNode(node, 0, header); !read)
	{
		return read.GetError();
	}
	auto metadataEnd = SerializedFile::MetadataEnd(header);
	if (!metadataEnd)
	{
		return metadataEnd.GetError();
	}
	if (static_cast<uint8_t>(header[16]) != 0)
	{
		return MakeError("'{}' has big-endian metadata; the writer supports little-endian only", node.path);
	}
	std::vector<std::byte> metadata(*metadataEnd);
	if (auto read = bundle.ReadNode(node, 0, metadata); !read)
	{
		return read.GetError();
	}
	const auto dataOffset = file.GetDataOffset();
	if (dataOffset < metadata.size() || dataOffset > node.size)
	{
		return MakeError("the data of '{}' does not follow its metadata", node.path);
	}

	auto put = [&metadata]<typename T>(uint64_t offset, T value, bool big) {
		auto bits = std::bit_cast<std::array<std::byte, sizeof(T)>>(value);
		if (big == (std::endian::native == std::endian::little))
		{
			std::ranges::reverse(bits);
		}
		std::ranges::copy(bits, metadata.begin() + static_cast<std::ptrdiff_t>(offset));
	};

	// Lay out the objects in the order of their data.
	std::vector<const ObjectInfo*> order;
	order.reserve(file.GetObjects().size());
	for (const auto& object : file.GetObjects())
	{
		order.push_back(&object);
	}
	std::ranges::sort(order, {}, &ObjectInfo::byteStart);

	NodeContent content;
	content.push_back(ContentPart::Bytes({})); // The metadata; the writer sets it at the end.
	if (dataOffset > metadata.size())
	{
		content.push_back(ContentPart::Copy(metadata.size(), dataOffset - metadata.size()));
	}

	auto align = [](uint64_t value) { return (value + k_ObjectAlignment - 1) / k_ObjectAlignment * k_ObjectAlignment; };
	uint64_t cursor = 0; // The end of the data of the last object, from the start of the data.
	bool changedBefore = false;
	std::optional<ContentPart> run; // A copy of original objects that keep their layout.
	uint64_t runShift = 0;
	auto closeRun = [&] {
		if (run)
		{
			content.push_back(*run);
			run.reset();
		}
	};
	auto addPadding = [&](uint64_t start) {
		if (start > cursor)
		{
			content.push_back(ContentPart::Bytes(std::vector<std::byte>(static_cast<size_t>(start - cursor))));
		}
	};
	for (const auto* object : order)
	{
		const auto start = align(cursor);
		if (!changedBefore && start != object->byteStart)
		{
			return MakeError("the objects of '{}' do not follow the layout of the game (object {} starts at {}, not {})",
			                 node.path, object->pathId, object->byteStart, start);
		}
		const auto found = replacing.find(object->pathId);
		const auto size = found != replacing.end() ? static_cast<uint64_t>(found->second->data.size()) : object->byteSize;
		put(object->tableOffset + 8, start, false);
		put(object->tableOffset + 16, static_cast<uint32_t>(size), false);

		if (found != replacing.end())
		{
			closeRun();
			addPadding(start);
			content.push_back(ContentPart::Bytes(found->second->data));
			changedBefore = true;
		}
		else if (run && start - object->byteStart == runShift)
		{
			// The object keeps its place relative to the run, so the copy grows to its end, padding included.
			run->size = dataOffset + object->byteStart + object->byteSize - *run->sourceOffset;
		}
		else
		{
			closeRun();
			addPadding(start);
			run = ContentPart::Copy(dataOffset + object->byteStart, object->byteSize);
			runShift = start - object->byteStart;
		}
		cursor = start + size;
	}
	closeRun();

	if (dataOffset + cursor < node.size && !changedBefore)
	{
		// Keep any bytes after the last object of an unchanged file.
		content.push_back(ContentPart::Copy(dataOffset + cursor, node.size - dataOffset - cursor));
		cursor = node.size - dataOffset;
	}
	put(uint64_t {24}, dataOffset + cursor, true);
	content.front() = ContentPart::Bytes(std::move(metadata));
	return content;
}

} // namespace moa::unityfs
