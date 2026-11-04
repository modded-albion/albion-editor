/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <span>
#include <string>
#include <vector>

#include <moa/common/Result.h>

#include "Bundle.h"

namespace moa::unityfs
{

/// One file to put in a bundle.
struct NodeInput
{
	std::string path;
	uint32_t flags = node_flags::k_SerializedFile;
	std::span<const std::byte> data;
};

struct WriteOptions
{
	std::string engineVersion = "6000.5.7f1";
	Compression blockCompression = Compression::Lz4;
	uint32_t blockSize = 128 * 1024;
};

/// Write a UnityFS bundle (format 8) with the layout that the game uses. The block info has LZ4HC compression and
/// follows the header. A block that does not get smaller with compression stays without compression.
[[nodiscard]] Result<std::vector<std::byte>> WriteBundle(std::span<const NodeInput> nodes, const WriteOptions& options = {});

} // namespace moa::unityfs
