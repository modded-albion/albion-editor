/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/unityfs/BundleStreamWriter.h"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <fstream>
#include <limits>
#include <thread>
#include <vector>

#include <lz4.h>
#include <lz4hc.h>

namespace moa::unityfs
{

namespace
{
constexpr std::string_view k_Signature = "UnityFS";
constexpr size_t k_BlocksInfoHashSize = 16;
constexpr size_t k_EncodeBatch = 128; // Blocks that the threads compress together.

/// One part of the new data stream.
struct Segment
{
	enum class Kind : uint8_t
	{
		Copy,
		Bytes,
		Zero,
	};

	uint64_t newStart = 0;
	uint64_t size = 0;
	Kind kind = Kind::Zero;
	uint64_t originalStart = 0; ///< For a copy: the place in the original data stream.
	std::shared_ptr<const std::vector<std::byte>> bytes;
};

/// Where the data of one block of the new bundle comes from.
struct PlannedBlock
{
	uint32_t uncompressedSize = 0;
	uint32_t storedSize = 0;
	uint16_t flags = 0;
	bool copied = false;
	size_t originalIndex = 0; ///< For a copied block.
	uint64_t tempOffset = 0;  ///< For an encoded block: its place in the temporary file.
};

/// Add values to a byte buffer in big-endian order, as the bundle header and block info need.
class BigEndian
{
public:
	template <typename T>
	void Add(T value)
	{
		auto bits = std::bit_cast<std::array<std::byte, sizeof(T)>>(value);
		if constexpr (std::endian::native == std::endian::little)
		{
			std::ranges::reverse(bits);
		}
		bytes.insert(bytes.end(), bits.begin(), bits.end());
	}
	void CString(std::string_view text)
	{
		for (const auto c : text)
		{
			bytes.push_back(static_cast<std::byte>(c));
		}
		bytes.push_back(std::byte {0});
	}
	void Raw(std::span<const std::byte> data) { bytes.insert(bytes.end(), data.begin(), data.end()); }
	void Align(size_t alignment) { bytes.resize((bytes.size() + alignment - 1) / alignment * alignment); }

	std::vector<std::byte> bytes;
};

/// Compress one block with LZ4. A block that does not get smaller stays as it is.
void CompressBlock(std::span<const std::byte> input, std::vector<std::byte>& output, uint16_t& flags, bool high)
{
	const auto inputSize = static_cast<int>(input.size());
	output.resize(static_cast<size_t>(LZ4_compressBound(inputSize)));
	const auto* source = reinterpret_cast<const char*>(input.data());
	auto* target = reinterpret_cast<char*>(output.data());
	const auto capacity = static_cast<int>(output.size());
	const auto written = high ? LZ4_compress_HC(source, target, inputSize, capacity, LZ4HC_CLEVEL_MAX)
	                          : LZ4_compress_default(source, target, inputSize, capacity);
	if (written > 0 && static_cast<size_t>(written) < input.size())
	{
		output.resize(static_cast<size_t>(written));
		flags = static_cast<uint16_t>(high ? Compression::Lz4Hc : Compression::Lz4);
		return;
	}
	output.assign(input.begin(), input.end());
	flags = static_cast<uint16_t>(Compression::None);
}

/// Merge copies that follow each other in the new stream and in the original stream, so that a block that crosses
/// two unchanged nodes is still one copy.
void MergeCopies(std::vector<Segment>& segments)
{
	std::vector<Segment> merged;
	for (auto& segment : segments)
	{
		if (segment.size == 0)
		{
			continue;
		}
		if (!merged.empty() && merged.back().kind == Segment::Kind::Copy && segment.kind == Segment::Kind::Copy &&
		    merged.back().newStart + merged.back().size == segment.newStart &&
		    merged.back().originalStart + merged.back().size == segment.originalStart)
		{
			merged.back().size += segment.size;
			continue;
		}
		merged.push_back(std::move(segment));
	}
	segments = std::move(merged);
}

/// Fill a block with the bytes of the new stream from `start`.
Result<void> AssembleBlock(Bundle& original, std::span<const Segment> segments, uint64_t start, std::span<std::byte> output)
{
	auto it = std::ranges::upper_bound(segments, start, {}, &Segment::newStart);
	size_t index = static_cast<size_t>(std::distance(segments.begin(), it)) - 1;
	size_t written = 0;
	while (written < output.size())
	{
		if (index >= segments.size())
		{
			return MakeError("the new stream ends before the block at {}", start);
		}
		const auto& segment = segments[index];
		const auto position = start + written;
		const auto inSegment = position - segment.newStart;
		const auto count = static_cast<size_t>(std::min<uint64_t>(output.size() - written, segment.size - inSegment));
		auto target = output.subspan(written, count);
		switch (segment.kind)
		{
		case Segment::Kind::Copy:
			if (auto read = original.ReadData(segment.originalStart + inSegment, target); !read)
			{
				return read;
			}
			break;
		case Segment::Kind::Bytes:
			std::copy_n(segment.bytes->begin() + static_cast<std::ptrdiff_t>(inSegment), count, target.begin());
			break;
		case Segment::Kind::Zero:
			std::ranges::fill(target, std::byte {0});
			break;
		}
		written += count;
		++index;
	}
	return {};
}

/// Find the original block that holds exactly the bytes `[originalStart, originalStart + size)`, if there is one.
[[nodiscard]] std::optional<size_t> FindOriginalBlock(std::span<const StorageBlock> blocks, uint64_t originalStart,
                                                      uint64_t size)
{
	auto it = std::ranges::lower_bound(blocks, originalStart, {}, &StorageBlock::uncompressedOffset);
	if (it == blocks.end() || it->uncompressedOffset != originalStart || it->uncompressedSize != size)
	{
		return std::nullopt;
	}
	return static_cast<size_t>(std::distance(blocks.begin(), it));
}
} // namespace

Result<StreamWriteReport> WriteChangedBundle(Bundle& original, std::span<const NodeChange> changes,
                                             const std::filesystem::path& output, const StreamWriteOptions& options)
{
	const auto started = std::chrono::steady_clock::now();
	const auto& header = original.GetHeader();
	if ((header.flags & header_flags::k_BlocksInfoAtEnd) != 0 || (header.flags & header_flags::k_HasDirectoryInfo) == 0)
	{
		return MakeError("the writer supports bundles with the block info and the directory after the header");
	}
	if (options.blockSize == 0)
	{
		return MakeError("the block size is zero");
	}
	for (const auto& change : changes)
	{
		if (original.FindNode(change.path) == nullptr)
		{
			return MakeError("the bundle has no node '{}'", change.path);
		}
	}

	// Lay out the nodes of the new data stream and describe the stream as segments.
	std::vector<Node> nodes;
	std::vector<Segment> segments;
	uint64_t cursor = 0;
	const uint64_t blockSize = options.blockSize;
	for (const auto& node : original.GetNodes())
	{
		const auto change = std::ranges::find(changes, node.path, &NodeChange::path);
		uint64_t start = cursor;
		if (options.keepBlockGrid && cursor != node.offset)
		{
			// Keep (start - original offset) a multiple of the block size, so the blocks of this node can be copies.
			if (cursor > node.offset)
			{
				start = node.offset + (cursor - node.offset + blockSize - 1) / blockSize * blockSize;
			}
			else
			{
				start = node.offset - (node.offset - cursor) / blockSize * blockSize;
			}
			if (start > cursor)
			{
				segments.push_back({.newStart = cursor, .size = start - cursor, .kind = Segment::Kind::Zero});
			}
		}
		Node placed = node;
		placed.offset = start;
		if (change == changes.end())
		{
			segments.push_back(
			    {.newStart = start, .size = node.size, .kind = Segment::Kind::Copy, .originalStart = node.offset});
			placed.size = node.size;
		}
		else
		{
			uint64_t position = start;
			for (const auto& part : change->content)
			{
				if (part.sourceOffset)
				{
					if (*part.sourceOffset > node.size || part.size > node.size - *part.sourceOffset)
					{
						return MakeError("a part of the new '{}' is outside the original node", node.path);
					}
					segments.push_back({.newStart = position,
					                    .size = part.size,
					                    .kind = Segment::Kind::Copy,
					                    .originalStart = node.offset + *part.sourceOffset});
				}
				else if (part.bytes)
				{
					segments.push_back(
					    {.newStart = position, .size = part.size, .kind = Segment::Kind::Bytes, .bytes = part.bytes});
				}
				else
				{
					segments.push_back({.newStart = position, .size = part.size, .kind = Segment::Kind::Zero});
				}
				position += part.size;
			}
			placed.size = position - start;
		}
		cursor = start + placed.size;
		nodes.push_back(std::move(placed));
	}
	MergeCopies(segments);
	const uint64_t dataSize = cursor;
	const auto blockCount = static_cast<size_t>((dataSize + blockSize - 1) / blockSize);

	// Plan each block: a copy of an original block, or new bytes to encode.
	std::vector<PlannedBlock> blocks(blockCount);
	std::vector<size_t> toEncode;
	for (size_t k = 0; k < blockCount; ++k)
	{
		const auto start = k * blockSize;
		const auto size = std::min(blockSize, dataSize - start);
		auto& block = blocks[k];
		block.uncompressedSize = static_cast<uint32_t>(size);
		auto it = std::ranges::upper_bound(segments, start, {}, &Segment::newStart);
		const auto& segment = *std::prev(it);
		if (segment.kind == Segment::Kind::Copy && segment.newStart + segment.size >= start + size)
		{
			const auto found =
			    FindOriginalBlock(original.GetBlocks(), segment.originalStart + (start - segment.newStart), size);
			if (found)
			{
				const auto& source = original.GetBlocks()[*found];
				block.copied = true;
				block.originalIndex = *found;
				block.storedSize = source.compressedSize;
				block.flags = source.flags;
				continue;
			}
		}
		toEncode.push_back(k);
	}

	// Encode the other blocks to a temporary file, a batch at a time, with several threads.
	auto tempPath = output;
	tempPath += ".blocks.tmp";
	std::filesystem::create_directories(output.parent_path());
	// The remover comes before the stream, so it runs after the stream closes: Windows does not delete an open file.
	struct TempRemover
	{
		std::filesystem::path path;
		~TempRemover()
		{
			std::error_code ignored;
			std::filesystem::remove(path, ignored);
		}
	} remover {tempPath};
	std::fstream temp(tempPath, std::ios::binary | std::ios::in | std::ios::out | std::ios::trunc);
	if (!temp)
	{
		return MakeError("cannot open the temporary file {}", tempPath.string());
	}

	const auto threadCount = std::max(1u, options.threads != 0 ? options.threads : std::thread::hardware_concurrency());
	uint64_t tempOffset = 0;
	for (size_t first = 0; first < toEncode.size(); first += k_EncodeBatch)
	{
		const auto count = std::min(k_EncodeBatch, toEncode.size() - first);
		std::vector<std::vector<std::byte>> raw(count);
		for (size_t i = 0; i < count; ++i)
		{
			const auto k = toEncode[first + i];
			raw[i].resize(blocks[k].uncompressedSize);
			if (auto assembled = AssembleBlock(original, segments, k * blockSize, raw[i]); !assembled)
			{
				return assembled.GetError();
			}
		}
		std::vector<std::vector<std::byte>> packed(count);
		std::vector<uint16_t> flags(count);
		std::vector<std::thread> workers;
		for (unsigned t = 0; t < std::min<size_t>(threadCount, count); ++t)
		{
			workers.emplace_back([&, t] {
				for (size_t i = t; i < count; i += threadCount)
				{
					CompressBlock(raw[i], packed[i], flags[i], false);
				}
			});
		}
		for (auto& worker : workers)
		{
			worker.join();
		}
		for (size_t i = 0; i < count; ++i)
		{
			auto& block = blocks[toEncode[first + i]];
			block.storedSize = static_cast<uint32_t>(packed[i].size());
			block.flags = flags[i];
			block.tempOffset = tempOffset;
			temp.write(reinterpret_cast<const char*>(packed[i].data()), static_cast<std::streamsize>(packed[i].size()));
			tempOffset += packed[i].size();
		}
		if (!temp)
		{
			return MakeError("the temporary file {} did not take the data", tempPath.string());
		}
		if (options.progress)
		{
			// The encode is the first half of the work, and the write of the copy is the second half.
			options.progress(0.5 * static_cast<double>(first + count) / static_cast<double>(toEncode.size()));
		}
	}

	// The block info: the hash, the blocks, then the directory.
	BigEndian info;
	info.Raw(header.blocksInfoHash);
	info.Add(static_cast<int32_t>(blocks.size()));
	for (const auto& block : blocks)
	{
		info.Add(block.uncompressedSize);
		info.Add(block.storedSize);
		info.Add(block.flags);
	}
	info.Add(static_cast<int32_t>(nodes.size()));
	for (const auto& node : nodes)
	{
		info.Add(node.offset);
		info.Add(node.size);
		info.Add(node.flags);
		info.CString(node.path);
	}
	std::vector<std::byte> packedInfo;
	uint16_t infoFlags = 0;
	const auto infoCompression = static_cast<Compression>(header.flags & header_flags::k_CompressionMask);
	if (infoCompression == Compression::Lz4 || infoCompression == Compression::Lz4Hc)
	{
		CompressBlock(info.bytes, packedInfo, infoFlags, infoCompression == Compression::Lz4Hc);
	}
	else
	{
		packedInfo = info.bytes;
	}
	const uint32_t flags = (header.flags & ~header_flags::k_CompressionMask) | infoFlags;

	// The header, with the total size that the parts give.
	BigEndian head;
	head.CString(k_Signature);
	head.Add(header.format);
	head.CString(header.playerVersion);
	head.CString(header.engineVersion);
	const auto sizePosition = head.bytes.size();
	head.Add(uint64_t {0});
	head.Add(static_cast<uint32_t>(packedInfo.size()));
	head.Add(static_cast<uint32_t>(info.bytes.size()));
	head.Add(flags);
	if (header.format >= 7)
	{
		head.Align(16);
	}
	head.Raw(packedInfo);
	if ((flags & header_flags::k_BlocksInfoNeedPadding) != 0)
	{
		head.Align(16);
	}
	uint64_t total = head.bytes.size();
	for (const auto& block : blocks)
	{
		total += block.storedSize;
	}
	BigEndian sizeBytes;
	sizeBytes.Add(total);
	std::ranges::copy(sizeBytes.bytes, head.bytes.begin() + static_cast<std::ptrdiff_t>(sizePosition));

	std::ofstream file(output, std::ios::binary | std::ios::trunc);
	if (!file)
	{
		return MakeError("cannot open {} to write", output.string());
	}
	file.write(reinterpret_cast<const char*>(head.bytes.data()), static_cast<std::streamsize>(head.bytes.size()));
	temp.seekg(0);
	std::vector<std::byte> buffer;
	StreamWriteReport report;
	constexpr size_t k_ProgressStep = 1024; // Blocks between two progress calls.
	size_t blockIndex = 0;
	for (const auto& block : blocks)
	{
		if (options.progress && ++blockIndex % k_ProgressStep == 0)
		{
			options.progress(0.5 + 0.5 * static_cast<double>(blockIndex) / static_cast<double>(blocks.size()));
		}
		if (block.copied)
		{
			if (auto read = original.ReadStoredBlock(block.originalIndex, buffer); !read)
			{
				return read.GetError();
			}
			++report.blocksCopied;
		}
		else
		{
			buffer.resize(block.storedSize);
			temp.seekg(static_cast<std::streamoff>(block.tempOffset));
			temp.read(reinterpret_cast<char*>(buffer.data()), static_cast<std::streamsize>(buffer.size()));
			if (!temp)
			{
				return MakeError("cannot read back the temporary file {}", tempPath.string());
			}
			++report.blocksEncoded;
		}
		file.write(reinterpret_cast<const char*>(buffer.data()), static_cast<std::streamsize>(buffer.size()));
	}
	file.close();
	if (!file)
	{
		return MakeError("the file {} did not take all the data", output.string());
	}
	report.bytesWritten = total;
	report.dataSize = dataSize;
	report.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
	if (options.progress)
	{
		options.progress(1.0);
	}
	return report;
}

} // namespace moa::unityfs
