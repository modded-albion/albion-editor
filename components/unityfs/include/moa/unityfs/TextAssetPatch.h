/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <moa/common/Result.h>

#include "Bundle.h"
#include "BundleStreamWriter.h"
#include "SerializedFile.h"
#include "SerializedFileWriter.h"

namespace moa::unityfs
{

/// New bytes for the TextAsset with this name. A file can have more than one TextAsset with one name (for example
/// the flow scripts of different folders); the path id then tells which one changes.
struct TextAssetUpdate
{
	std::string name;
	std::vector<std::byte> bytes;
	/// The object to change. With no value, the name must belong to exactly one TextAsset of the file.
	std::optional<int64_t> pathId = std::nullopt;
};

/// One TextAsset that a patch replaced.
struct ReplacedTextAsset
{
	std::string name;
	int64_t pathId = 0;
	uint64_t oldSize = 0; ///< The size of the object data before.
	uint64_t newSize = 0; ///< The size of the object data after.
};

struct TextAssetPatchReport
{
	std::vector<ReplacedTextAsset> replaced;
	StreamWriteReport write;
};

/// Return the objects of one class in a serialized file whose name is `name`. The function reads only the name at
/// the start of each object, so it works for each class that starts with a name (for example TextAsset and
/// Texture2D).
[[nodiscard]] Result<std::vector<ObjectInfo>> FindNamedObjects(Bundle& bundle, const Node& node, const SerializedFile& file,
                                                               ClassId classId, std::string_view name);

/// Find the TextAsset of each update in one serialized file, and make the new object data. An update with a path id
/// changes that object, which must be a TextAsset with the name of the update. An update with no path id changes the
/// one TextAsset with its name. Otherwise the function returns an error and changes nothing.
[[nodiscard]] Result<std::vector<ObjectReplacement>> MakeTextAssetReplacements(Bundle& bundle, const Node& node,
                                                                               const SerializedFile& file,
                                                                               std::span<const TextAssetUpdate> updates,
                                                                               std::vector<ReplacedTextAsset>* replaced);

/// Write a copy of the bundle in which the TextAssets of one serialized file node have new bytes. The copy has the
/// layout of the game, and all other nodes and objects keep their bytes. The caller checks the output path.
[[nodiscard]] Result<TextAssetPatchReport> WriteTextAssetCopy(Bundle& bundle, std::string_view nodePath,
                                                              std::span<const TextAssetUpdate> updates,
                                                              const std::filesystem::path& output,
                                                              const StreamWriteOptions& options = {});

} // namespace moa::unityfs
