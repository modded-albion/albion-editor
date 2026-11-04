/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <array>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <moa/common/Result.h>

#include "ByteSource.h"

namespace moa::unityfs
{

enum class Compression : uint8_t
{
	None = 0,
	Lzma = 1,
	Lz4 = 2,
	Lz4Hc = 3,
};

/// Flags in the bundle header.
namespace header_flags
{
constexpr uint32_t k_CompressionMask = 0x3f;
constexpr uint32_t k_HasDirectoryInfo = 0x40;
constexpr uint32_t k_BlocksInfoAtEnd = 0x80;
constexpr uint32_t k_BlocksInfoNeedPadding = 0x200;
} // namespace header_flags

/// Flags of a node in the bundle directory.
namespace node_flags
{
constexpr uint32_t k_SerializedFile = 0x4;
} // namespace node_flags

struct Header
{
	std::string signature;
	uint32_t format = 0;
	std::string playerVersion;
	std::string engineVersion;
	uint64_t size = 0;
	uint32_t blocksInfoCompressedSize = 0;
	uint32_t blocksInfoUncompressedSize = 0;
	uint32_t flags = 0;
	std::array<std::byte, 16> blocksInfoHash {}; ///< The first bytes of the block info. A writer keeps them.
};

/// One block of the data stream. The bundle compresses each block alone.
struct StorageBlock
{
	uint32_t uncompressedSize = 0;
	uint32_t compressedSize = 0;
	uint16_t flags = 0;
	uint64_t compressedOffset = 0;   ///< The position of the block in the bundle.
	uint64_t uncompressedOffset = 0; ///< The position of the block in the data stream.

	[[nodiscard]] Compression GetCompression() const { return static_cast<Compression>(flags & 0x3f); }
};

/// One file in the bundle: a serialized file or the stream data of one.
struct Node
{
	uint64_t offset = 0; ///< The position of the file in the data stream.
	uint64_t size = 0;
	uint32_t flags = 0;
	std::string path;

	[[nodiscard]] bool IsSerializedFile() const { return (flags & node_flags::k_SerializedFile) != 0; }
};

/// A UnityFS bundle. It reads the directory when it opens, and it decompresses only the blocks that a read needs.
class Bundle
{
public:
	[[nodiscard]] static Result<Bundle> Open(std::unique_ptr<ByteSource> source);

	Bundle(Bundle&&) noexcept;
	Bundle& operator=(Bundle&&) noexcept;
	~Bundle();

	[[nodiscard]] const Header& GetHeader() const { return _header; }
	[[nodiscard]] std::span<const StorageBlock> GetBlocks() const { return _blocks; }
	[[nodiscard]] std::span<const Node> GetNodes() const { return _nodes; }
	[[nodiscard]] uint64_t GetDataSize() const;

	/// Return the node with this path, or null.
	[[nodiscard]] const Node* FindNode(std::string_view path) const;

	/// Read a range of the data stream.
	Result<void> ReadData(uint64_t offset, std::span<std::byte> output);

	/// Read a range of one node. The offset is from the start of the node.
	Result<void> ReadNode(const Node& node, uint64_t offset, std::span<std::byte> output);

	/// Read all of one node.
	[[nodiscard]] Result<std::vector<std::byte>> ReadNode(const Node& node);

	/// Read the stored bytes of one block, with no decompression. A writer copies them to a new bundle.
	Result<void> ReadStoredBlock(size_t index, std::vector<std::byte>& output);

private:
	Bundle() = default;

	/// Make the block with this index the cached block.
	Result<void> LoadBlock(size_t index);

	std::unique_ptr<ByteSource> _source;
	Header _header;
	std::vector<StorageBlock> _blocks;
	std::vector<Node> _nodes;

	std::unique_ptr<std::mutex> _cacheMutex = std::make_unique<std::mutex>();
	size_t _cachedBlock = SIZE_MAX;
	std::vector<std::byte> _cachedData;
	std::vector<std::byte> _compressedData;
};

} // namespace moa::unityfs
