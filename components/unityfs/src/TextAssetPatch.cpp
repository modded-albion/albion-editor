/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/unityfs/TextAssetPatch.h"

#include <algorithm>
#include <array>
#include <map>
#include <set>

#include <moa/common/BinaryReader.h>

namespace moa::unityfs
{

namespace
{
// A name longer than this is not the name of an object that the tools change.
constexpr size_t k_MaxNameLength = 1024;

/// Read only the name at the start of an object, so that a large object does not come into memory.
[[nodiscard]] Result<std::string> ReadObjectName(Bundle& bundle, const Node& node, const SerializedFile& file,
                                                 const ObjectInfo& object)
{
	const auto start = file.GetDataOffset() + object.byteStart;
	std::array<std::byte, 4> lengthBytes {};
	if (object.byteSize < lengthBytes.size())
	{
		return MakeError("the object {} is shorter than its name length", object.pathId);
	}
	if (auto read = bundle.ReadNode(node, start, lengthBytes); !read)
	{
		return read.GetError();
	}
	BinaryReader reader(lengthBytes);
	const auto length = reader.Read<uint32_t>();
	if (length > k_MaxNameLength || length > object.byteSize - lengthBytes.size())
	{
		return std::string();
	}
	std::string name(length, '\0');
	if (auto read = bundle.ReadNode(node, start + lengthBytes.size(), std::as_writable_bytes(std::span(name))); !read)
	{
		return read.GetError();
	}
	return name;
}
} // namespace

Result<std::vector<ObjectInfo>> FindNamedObjects(Bundle& bundle, const Node& node, const SerializedFile& file, ClassId classId,
                                                 std::string_view name)
{
	std::vector<ObjectInfo> objects;
	for (const auto& object : file.GetObjects())
	{
		if (object.classId != static_cast<int32_t>(classId))
		{
			continue;
		}
		auto objectName = ReadObjectName(bundle, node, file, object);
		if (!objectName)
		{
			return objectName.GetError();
		}
		if (*objectName == name)
		{
			objects.push_back(object);
		}
	}
	return objects;
}

Result<std::vector<ObjectReplacement>> MakeTextAssetReplacements(Bundle& bundle, const Node& node, const SerializedFile& file,
                                                                 std::span<const TextAssetUpdate> updates,
                                                                 std::vector<ReplacedTextAsset>* replaced)
{
	std::map<std::string, std::vector<const ObjectInfo*>, std::less<>> found;
	std::set<int64_t> pathIds;
	for (const auto& update : updates)
	{
		if (update.pathId)
		{
			if (!pathIds.insert(*update.pathId).second)
			{
				return MakeError("the TextAsset {} has two updates", *update.pathId);
			}
			continue;
		}
		if (found.contains(update.name))
		{
			return MakeError("the TextAsset '{}' has two updates", update.name);
		}
		found[update.name] = {};
	}
	for (const auto& object : file.GetObjects())
	{
		if (object.classId != static_cast<int32_t>(ClassId::TextAsset))
		{
			continue;
		}
		auto name = ReadObjectName(bundle, node, file, object);
		if (!name)
		{
			return name.GetError();
		}
		if (const auto it = found.find(*name); it != found.end())
		{
			it->second.push_back(&object);
		}
	}

	std::vector<ObjectReplacement> replacements;
	for (const auto& update : updates)
	{
		const ObjectInfo* target = nullptr;
		if (update.pathId)
		{
			const auto objects = file.GetObjects();
			const auto it = std::ranges::find(objects, *update.pathId, &ObjectInfo::pathId);
			if (it == objects.end() || it->classId != static_cast<int32_t>(ClassId::TextAsset))
			{
				return MakeError("'{}' has no TextAsset with the path id {}", node.path, *update.pathId);
			}
			auto name = ReadObjectName(bundle, node, file, *it);
			if (!name)
			{
				return name.GetError();
			}
			if (*name != update.name)
			{
				return MakeError("the TextAsset {} is '{}', not '{}'", *update.pathId, *name, update.name);
			}
			target = &*it;
		}
		else
		{
			const auto& objects = found[update.name];
			if (objects.size() != 1)
			{
				return MakeError("'{}' has {} TextAssets with the name '{}'; the patch needs exactly one", node.path,
				                 objects.size(), update.name);
			}
			target = objects.front();
		}
		auto data = EncodeTextAsset(update.name, update.bytes);
		if (replaced != nullptr)
		{
			replaced->push_back(
			    {.name = update.name, .pathId = target->pathId, .oldSize = target->byteSize, .newSize = data.size()});
		}
		replacements.push_back({.pathId = target->pathId, .data = std::move(data)});
	}
	return replacements;
}

Result<TextAssetPatchReport> WriteTextAssetCopy(Bundle& bundle, std::string_view nodePath,
                                                std::span<const TextAssetUpdate> updates, const std::filesystem::path& output,
                                                const StreamWriteOptions& options)
{
	const auto* node = bundle.FindNode(nodePath);
	if (node == nullptr)
	{
		return MakeError("the bundle has no node '{}'", nodePath);
	}
	auto file = SerializedFile::Open(bundle, *node);
	if (!file)
	{
		return file.GetError();
	}
	TextAssetPatchReport report;
	auto replacements = MakeTextAssetReplacements(bundle, *node, *file, updates, &report.replaced);
	if (!replacements)
	{
		return replacements.GetError();
	}
	auto content = RewriteSerializedFile(bundle, *node, *file, *replacements);
	if (!content)
	{
		return content.GetError();
	}
	const std::vector<NodeChange> changes {{.path = node->path, .content = std::move(*content)}};
	auto written = WriteChangedBundle(bundle, changes, output, options);
	if (!written)
	{
		return written.GetError();
	}
	report.write = *written;
	return report;
}

} // namespace moa::unityfs
