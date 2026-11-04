/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <filesystem>
#include <functional>
#include <span>
#include <string>

#include <moa/common/Result.h>

#include "Bundle.h"
#include "NodeContent.h"

namespace moa::unityfs
{

/// The new content of one node of a bundle.
struct NodeChange
{
	std::string path;
	NodeContent content;
};

struct StreamWriteOptions
{
	/// Put each node that follows a changed node at a place that keeps the 128 KiB block grid of the original, with
	/// zero bytes between the nodes. Then the writer copies all the blocks after the change. The game data has no
	/// space between nodes, so it is not known that the game accepts this.
	bool keepBlockGrid = false;
	uint32_t blockSize = 128 * 1024;
	unsigned threads = 0; ///< The threads that compress blocks; 0 uses the number of processors.
	/// If set, the writer calls it from the calling thread with the part of the work that is done, from 0 to 1.
	std::function<void(double)> progress;
};

struct StreamWriteReport
{
	uint64_t bytesWritten = 0;
	uint64_t dataSize = 0;
	size_t blocksCopied = 0;
	size_t blocksEncoded = 0;
	double seconds = 0.0;
};

/// Write a copy of a bundle in which some nodes have new content, with the layout of the game: the header, the block
/// info with LZ4HC compression, then LZ4 blocks of 128 KiB. A block that does not get smaller stays without
/// compression. The writer copies each original block whose bytes and place do not change, and encodes the other
/// blocks again. It never holds the whole bundle in memory: it writes the encoded blocks to a temporary file next to
/// the output first. The caller makes sure that the output is not the file that the bundle reads.
[[nodiscard]] Result<StreamWriteReport> WriteChangedBundle(Bundle& original, std::span<const NodeChange> changes,
                                                           const std::filesystem::path& output,
                                                           const StreamWriteOptions& options = {});

} // namespace moa::unityfs
