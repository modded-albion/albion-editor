/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <moa/common/Result.h>

#include "Bundle.h"
#include "NodeContent.h"
#include "SerializedFile.h"

namespace moa::unityfs
{

/// One TextAsset to put in a serialized file.
struct TextAssetInput
{
	std::string name;
	std::span<const std::byte> bytes;
};

/// Make the object data of one TextAsset as Unity writes it: the name, the length and the bytes, each padded to 4
/// bytes.
[[nodiscard]] std::vector<std::byte> EncodeTextAsset(std::string_view name, std::span<const std::byte> bytes);

/// Write a serialized file (format 23, no type trees, little-endian) that holds only TextAssets, with path
/// identifiers 1, 2, 3 and so on. The tools use it to make small test bundles; it is not a general writer.
[[nodiscard]] Result<std::vector<std::byte>> WriteTextAssetFile(std::span<const TextAssetInput> assets,
                                                                const std::string& unityVersion = "6000.5.7f1");

/// New data for one object of a serialized file.
struct ObjectReplacement
{
	int64_t pathId = 0;
	std::vector<std::byte> data;
};

/// Make the new content of a serialized file node in which some objects have new data. The writer keeps the layout
/// of the game: each object starts on a 16-byte boundary from the start of the data, with zero padding, and the file
/// ends at the end of the last object. It changes the start and the size of the objects in the object table and the
/// file size in the header; the rest of the metadata stays the same. A run of objects that do not change is one copy.
/// With no replacement, the content is the same bytes as the original node.
[[nodiscard]] Result<NodeContent> RewriteSerializedFile(Bundle& bundle, const Node& node, const SerializedFile& file,
                                                        std::span<const ObjectReplacement> replacements);

} // namespace moa::unityfs
