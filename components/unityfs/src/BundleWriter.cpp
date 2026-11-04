/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/unityfs/BundleWriter.h"

#include <algorithm>
#include <array>
#include <bit>
#include <limits>
#include <string_view>

#include <lz4.h>
#include <lz4hc.h>

namespace moa::unityfs
{

namespace
{
constexpr std::string_view k_Signature = "UnityFS";
constexpr std::string_view k_PlayerVersion = "5.x.x";
constexpr uint32_t k_Format = 8;
constexpr size_t k_BlocksInfoHashSize = 16;

/// Add values to a byte buffer in big-endian order, as the bundle header and block info need.
class BigEndianWriter
{
public:
	explicit BigEndianWriter(std::vector<std::byte>& output)
	    : _output(output)
	{
	}

	template <typename T>
	void Write(T value)
	{
		auto bits = std::bit_cast<std::array<std::byte, sizeof(T)>>(value);
		if constexpr (std::endian::native == std::endian::little)
		{
			std::ranges::reverse(bits);
		}
		_output.insert(_output.end(), bits.begin(), bits.end());
	}

	void WriteCString(std::string_view text)
	{
		for (const auto c : text)
		{
			_output.push_back(static_cast<std::byte>(c));
		}
		_output.push_back(std::byte {0});
	}

	void WriteBytes(std::span<const std::byte> bytes) { _output.insert(_output.end(), bytes.begin(), bytes.end()); }

	void Align(size_t alignment) { _output.resize((_output.size() + alignment - 1) / alignment * alignment); }

private:
	std::vector<std::byte>& _output;
};

struct WrittenBlock
{
	uint32_t uncompressedSize;
	std::vector<std::byte> data;
	Compression compression;
};

[[nodiscard]] WrittenBlock CompressBlock(std::span<const std::byte> input, Compression compression)
{
	if (compression == Compression::Lz4 || compression == Compression::Lz4Hc)
	{
		const auto inputSize = static_cast<int>(input.size());
		std::vector<std::byte> output(static_cast<size_t>(LZ4_compressBound(inputSize)));
		const auto* source = reinterpret_cast<const char*>(input.data());
		auto* destination = reinterpret_cast<char*>(output.data());
		const auto capacity = static_cast<int>(output.size());
		const auto written = compression == Compression::Lz4Hc
		                         ? LZ4_compress_HC(source, destination, inputSize, capacity, LZ4HC_CLEVEL_MAX)
		                         : LZ4_compress_default(source, destination, inputSize, capacity);
		if (written > 0 && static_cast<size_t>(written) < input.size())
		{
			output.resize(static_cast<size_t>(written));
			return {static_cast<uint32_t>(input.size()), std::move(output), compression};
		}
	}
	return {static_cast<uint32_t>(input.size()), {input.begin(), input.end()}, Compression::None};
}
} // namespace

Result<std::vector<std::byte>> WriteBundle(std::span<const NodeInput> nodes, const WriteOptions& options)
{
	if (options.blockCompression == Compression::Lzma)
	{
		return MakeError("LZMA blocks are not supported");
	}
	if (options.blockSize == 0 || options.blockSize > static_cast<uint32_t>(std::numeric_limits<int>::max() / 2))
	{
		return MakeError("the block size {} is not valid", options.blockSize);
	}

	// Join the nodes into one data stream, and cut the stream into blocks.
	std::vector<std::byte> stream;
	for (const auto& node : nodes)
	{
		stream.insert(stream.end(), node.data.begin(), node.data.end());
	}
	std::vector<WrittenBlock> blocks;
	for (size_t offset = 0; offset < stream.size(); offset += options.blockSize)
	{
		const auto count = std::min<size_t>(options.blockSize, stream.size() - offset);
		blocks.push_back(CompressBlock(std::span(stream).subspan(offset, count), options.blockCompression));
	}

	std::vector<std::byte> info;
	BigEndianWriter infoWriter(info);
	info.resize(k_BlocksInfoHashSize);
	infoWriter.Write(static_cast<int32_t>(blocks.size()));
	for (const auto& block : blocks)
	{
		infoWriter.Write(block.uncompressedSize);
		infoWriter.Write(static_cast<uint32_t>(block.data.size()));
		infoWriter.Write(static_cast<uint16_t>(block.compression));
	}
	infoWriter.Write(static_cast<int32_t>(nodes.size()));
	uint64_t nodeOffset = 0;
	for (const auto& node : nodes)
	{
		infoWriter.Write(nodeOffset);
		infoWriter.Write(static_cast<uint64_t>(node.data.size()));
		infoWriter.Write(node.flags);
		infoWriter.WriteCString(node.path);
		nodeOffset += node.data.size();
	}
	const auto compressedInfo = CompressBlock(info, Compression::Lz4Hc);

	const uint32_t flags = static_cast<uint32_t>(compressedInfo.compression) | header_flags::k_HasDirectoryInfo |
	                       header_flags::k_BlocksInfoNeedPadding;

	std::vector<std::byte> output;
	BigEndianWriter writer(output);
	writer.WriteCString(k_Signature);
	writer.Write(k_Format);
	writer.WriteCString(k_PlayerVersion);
	writer.WriteCString(options.engineVersion);
	const auto sizePosition = output.size();
	writer.Write(uint64_t {0}); // The total size. The writer sets it at the end.
	writer.Write(static_cast<uint32_t>(compressedInfo.data.size()));
	writer.Write(static_cast<uint32_t>(info.size()));
	writer.Write(flags);
	writer.Align(16);
	writer.WriteBytes(compressedInfo.data);
	writer.Align(16);
	for (const auto& block : blocks)
	{
		writer.WriteBytes(block.data);
	}

	std::vector<std::byte> sizeBytes;
	BigEndianWriter(sizeBytes).Write(static_cast<uint64_t>(output.size()));
	std::ranges::copy(sizeBytes, output.begin() + static_cast<std::ptrdiff_t>(sizePosition));
	return output;
}

} // namespace moa::unityfs
