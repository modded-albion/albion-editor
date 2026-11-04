/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/unityfs/Bundle.h"

#include <algorithm>
#include <limits>

#include <lz4.h>
#include <moa/common/BinaryReader.h>

namespace moa::unityfs
{

namespace
{
constexpr std::string_view k_Signature = "UnityFS";
constexpr uint32_t k_MinFormat = 6;
constexpr uint32_t k_MaxFormat = 8;
constexpr size_t k_HeaderReadSize = 256;
constexpr size_t k_BlocksInfoHashSize = 16;

/// Decompress one LZ4 frame without a header. The output size must be exact.
Result<void> DecompressLz4(std::span<const std::byte> input, std::span<std::byte> output)
{
	if (input.size() > static_cast<size_t>(std::numeric_limits<int>::max()) ||
	    output.size() > static_cast<size_t>(std::numeric_limits<int>::max()))
	{
		return MakeError("the LZ4 block is too large");
	}
	const auto written =
	    LZ4_decompress_safe(reinterpret_cast<const char*>(input.data()), reinterpret_cast<char*>(output.data()),
	                        static_cast<int>(input.size()), static_cast<int>(output.size()));
	if (written != static_cast<int>(output.size()))
	{
		return MakeError("the LZ4 block gave {} bytes, not {}", written, output.size());
	}
	return {};
}

Result<void> Decompress(Compression compression, std::span<const std::byte> input, std::span<std::byte> output)
{
	switch (compression)
	{
	case Compression::None:
		if (input.size() != output.size())
		{
			return MakeError("the stored block has {} bytes, not {}", input.size(), output.size());
		}
		std::ranges::copy(input, output.begin());
		return {};
	case Compression::Lz4:
	case Compression::Lz4Hc:
		return DecompressLz4(input, output);
	case Compression::Lzma:
		return MakeError("LZMA blocks are not supported");
	}
	return MakeError("the compression type {} is not known", static_cast<int>(compression));
}
} // namespace

Bundle::Bundle(Bundle&&) noexcept = default;
Bundle& Bundle::operator=(Bundle&&) noexcept = default;
Bundle::~Bundle() = default;

Result<Bundle> Bundle::Open(std::unique_ptr<ByteSource> source)
{
	if (!source)
	{
		return MakeError("the bundle has no source");
	}

	Bundle bundle;
	auto& header = bundle._header;

	// Read the header. It has variable text fields, so read more than enough and parse it.
	std::vector<std::byte> headerBytes(static_cast<size_t>(std::min<uint64_t>(k_HeaderReadSize, source->Size())));
	if (auto read = source->Read(0, headerBytes); !read)
	{
		return read.GetError();
	}
	BinaryReader reader(headerBytes, Endian::Big);
	header.signature = reader.ReadCString();
	if (header.signature != k_Signature)
	{
		return MakeError("the signature is '{}', not '{}'", header.signature, k_Signature);
	}
	header.format = reader.Read<uint32_t>();
	header.playerVersion = reader.ReadCString();
	header.engineVersion = reader.ReadCString();
	header.size = reader.Read<uint64_t>();
	header.blocksInfoCompressedSize = reader.Read<uint32_t>();
	header.blocksInfoUncompressedSize = reader.Read<uint32_t>();
	header.flags = reader.Read<uint32_t>();
	if (reader.Failed())
	{
		return MakeError("the header is shorter than its fields");
	}
	if (header.format < k_MinFormat || header.format > k_MaxFormat)
	{
		return MakeError("the bundle format {} is not supported", header.format);
	}
	if (header.size > source->Size())
	{
		return MakeError("the header gives {} bytes, but the source has {}", header.size, source->Size());
	}
	if (header.format >= 7)
	{
		reader.Align(16);
	}

	// Read the block info. It is after the header, or at the end of the bundle.
	const auto blocksInfoAtEnd = (header.flags & header_flags::k_BlocksInfoAtEnd) != 0;
	uint64_t dataStart = reader.Position();
	const uint64_t blocksInfoStart = blocksInfoAtEnd ? header.size - header.blocksInfoCompressedSize : dataStart;
	if (header.blocksInfoCompressedSize > header.size || blocksInfoStart > header.size - header.blocksInfoCompressedSize)
	{
		return MakeError("the block info is not in the bundle");
	}
	std::vector<std::byte> compressedInfo(header.blocksInfoCompressedSize);
	if (auto read = source->Read(blocksInfoStart, compressedInfo); !read)
	{
		return read.GetError();
	}
	std::vector<std::byte> info(header.blocksInfoUncompressedSize);
	const auto infoCompression = static_cast<Compression>(header.flags & header_flags::k_CompressionMask);
	if (auto decompressed = Decompress(infoCompression, compressedInfo, info); !decompressed)
	{
		return MakeError("cannot read the block info: {}", decompressed.GetError().message);
	}
	if (!blocksInfoAtEnd)
	{
		dataStart += header.blocksInfoCompressedSize;
	}
	if ((header.flags & header_flags::k_BlocksInfoNeedPadding) != 0)
	{
		dataStart = (dataStart + 15) / 16 * 16;
	}

	BinaryReader infoReader(info, Endian::Big);
	const auto hash = infoReader.ReadBytes(k_BlocksInfoHashSize);
	std::ranges::copy(hash, header.blocksInfoHash.begin());
	const auto blockCount = infoReader.Read<int32_t>();
	if (blockCount < 0 || static_cast<size_t>(blockCount) > infoReader.Remaining() / 10)
	{
		return MakeError("the block count {} is not valid", blockCount);
	}
	bundle._blocks.reserve(static_cast<size_t>(blockCount));
	uint64_t compressedOffset = dataStart;
	uint64_t uncompressedOffset = 0;
	for (int32_t i = 0; i < blockCount; ++i)
	{
		StorageBlock block {
		    .uncompressedSize = infoReader.Read<uint32_t>(),
		    .compressedSize = infoReader.Read<uint32_t>(),
		    .flags = infoReader.Read<uint16_t>(),
		    .compressedOffset = compressedOffset,
		    .uncompressedOffset = uncompressedOffset,
		};
		compressedOffset += block.compressedSize;
		uncompressedOffset += block.uncompressedSize;
		bundle._blocks.push_back(block);
	}
	if (compressedOffset > header.size)
	{
		return MakeError("the blocks end at {}, after the end of the bundle at {}", compressedOffset, header.size);
	}

	const auto nodeCount = infoReader.Read<int32_t>();
	if (nodeCount < 0 || static_cast<size_t>(nodeCount) > infoReader.Remaining() / 21)
	{
		return MakeError("the node count {} is not valid", nodeCount);
	}
	bundle._nodes.reserve(static_cast<size_t>(nodeCount));
	for (int32_t i = 0; i < nodeCount; ++i)
	{
		Node node;
		node.offset = infoReader.Read<uint64_t>();
		node.size = infoReader.Read<uint64_t>();
		node.flags = infoReader.Read<uint32_t>();
		node.path = infoReader.ReadCString();
		if (node.offset > uncompressedOffset || node.size > uncompressedOffset - node.offset)
		{
			return MakeError("the node '{}' is not in the data stream", node.path);
		}
		bundle._nodes.push_back(std::move(node));
	}
	if (infoReader.Failed())
	{
		return MakeError("the block info is shorter than its fields");
	}

	bundle._source = std::move(source);
	return bundle;
}

uint64_t Bundle::GetDataSize() const
{
	return _blocks.empty() ? 0 : _blocks.back().uncompressedOffset + _blocks.back().uncompressedSize;
}

const Node* Bundle::FindNode(std::string_view path) const
{
	const auto it = std::ranges::find(_nodes, path, &Node::path);
	return it == _nodes.end() ? nullptr : &*it;
}

Result<void> Bundle::LoadBlock(size_t index)
{
	if (index == _cachedBlock)
	{
		return {};
	}
	const auto& block = _blocks[index];
	_compressedData.resize(block.compressedSize);
	if (auto read = _source->Read(block.compressedOffset, _compressedData); !read)
	{
		return read.GetError();
	}
	_cachedData.resize(block.uncompressedSize);
	if (auto decompressed = Decompress(block.GetCompression(), _compressedData, _cachedData); !decompressed)
	{
		_cachedBlock = SIZE_MAX;
		return MakeError("block {}: {}", index, decompressed.GetError().message);
	}
	_cachedBlock = index;
	return {};
}

Result<void> Bundle::ReadData(uint64_t offset, std::span<std::byte> output)
{
	const auto dataSize = GetDataSize();
	if (offset > dataSize || output.size() > dataSize - offset)
	{
		return MakeError("the range {}+{} is not in the data stream of {} bytes", offset, output.size(), dataSize);
	}

	const std::scoped_lock lock(*_cacheMutex);
	// Find the first block that ends after the offset.
	auto it = std::ranges::upper_bound(_blocks, offset, {}, [](const StorageBlock& block) { return block.uncompressedOffset; });
	auto index = static_cast<size_t>(std::distance(_blocks.begin(), it)) - 1;

	size_t written = 0;
	while (written < output.size())
	{
		if (auto loaded = LoadBlock(index); !loaded)
		{
			return loaded;
		}
		const auto& block = _blocks[index];
		const auto position = offset + written;
		const auto inBlock = static_cast<size_t>(position - block.uncompressedOffset);
		const auto count = std::min(output.size() - written, _cachedData.size() - inBlock);
		std::copy_n(_cachedData.begin() + static_cast<std::ptrdiff_t>(inBlock), count,
		            output.begin() + static_cast<std::ptrdiff_t>(written));
		written += count;
		++index;
	}
	return {};
}

Result<void> Bundle::ReadNode(const Node& node, uint64_t offset, std::span<std::byte> output)
{
	if (offset > node.size || output.size() > node.size - offset)
	{
		return MakeError("the range {}+{} is not in the node '{}' of {} bytes", offset, output.size(), node.path, node.size);
	}
	return ReadData(node.offset + offset, output);
}

Result<void> Bundle::ReadStoredBlock(size_t index, std::vector<std::byte>& output)
{
	if (index >= _blocks.size())
	{
		return MakeError("the bundle has no block {}", index);
	}
	output.resize(_blocks[index].compressedSize);
	return _source->Read(_blocks[index].compressedOffset, output);
}

Result<std::vector<std::byte>> Bundle::ReadNode(const Node& node)
{
	std::vector<std::byte> data(static_cast<size_t>(node.size));
	if (auto read = ReadNode(node, 0, data); !read)
	{
		return read.GetError();
	}
	return data;
}

} // namespace moa::unityfs
