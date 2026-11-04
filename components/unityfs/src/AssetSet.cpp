/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/unityfs/AssetSet.h"

#include <moa/common/BinaryReader.h>

namespace moa::unityfs
{

AssetSet::AssetSet(Bundle& bundle)
    : _bundle(bundle)
{
}

Result<const SerializedFile*> AssetSet::File(std::string_view nodePath)
{
	if (const auto it = _files.find(nodePath); it != _files.end())
	{
		return it->second.get();
	}
	const auto* node = _bundle.FindNode(nodePath);
	if (node == nullptr)
	{
		return MakeError("the bundle has no node '{}'", nodePath);
	}
	if (!node->IsSerializedFile())
	{
		return MakeError("the node '{}' is not a serialized file", nodePath);
	}
	auto file = SerializedFile::Open(_bundle, *node);
	if (!file)
	{
		return file.GetError();
	}
	auto [it, inserted] = _files.emplace(std::string(nodePath), std::make_unique<SerializedFile>(std::move(*file)));
	return it->second.get();
}

std::string AssetSet::NodeForExternal(const std::string& externalPath) const
{
	// An external path can be a bare name ("globalgamemanagers.assets"), a library path
	// ("library/unity default resources") or an archive path ("archive:/CAB-x/CAB-x"). Match the last part of the
	// path with the end of a node path.
	const auto slash = externalPath.find_last_of('/');
	const auto name = slash == std::string::npos ? externalPath : externalPath.substr(slash + 1);
	for (const auto& node : _bundle.GetNodes())
	{
		if (node.path == externalPath || node.path == name || node.path.ends_with("/" + name))
		{
			return node.path;
		}
	}
	return {};
}

Result<ObjectLocation> AssetSet::Resolve(std::string_view fromNodePath, const PPtr& pointer)
{
	if (pointer.IsNull())
	{
		return MakeError("the PPtr is null");
	}
	auto from = File(fromNodePath);
	if (!from)
	{
		return from.GetError();
	}
	std::string targetPath(fromNodePath);
	if (pointer.fileId != 0)
	{
		const auto externals = (*from)->GetExternals();
		if (pointer.fileId < 0 || static_cast<size_t>(pointer.fileId) > externals.size())
		{
			return MakeError("the file index {} is not in the {} external files of '{}'", pointer.fileId, externals.size(),
			                 fromNodePath);
		}
		const auto& external = externals[static_cast<size_t>(pointer.fileId - 1)];
		targetPath = NodeForExternal(external.path);
		if (targetPath.empty())
		{
			return MakeError("the external file '{}' is not in the bundle", external.path);
		}
	}
	auto target = File(targetPath);
	if (!target)
	{
		return target.GetError();
	}
	const auto* object = (*target)->FindObject(pointer.pathId);
	if (object == nullptr)
	{
		return MakeError("'{}' has no object {}", targetPath, pointer.pathId);
	}
	return ObjectLocation {.node = _bundle.FindNode(targetPath), .file = *target, .object = object};
}

Result<std::vector<std::byte>> AssetSet::Read(const ObjectLocation& location)
{
	return location.file->ReadObject(_bundle, *location.node, *location.object);
}

Result<void> AssetSet::ReadPart(const ObjectLocation& location, uint64_t offset, std::span<std::byte> output)
{
	const uint64_t size = location.object->byteSize;
	if (offset > size || output.size() > size - offset)
	{
		return MakeError("the range {}+{} is not in the {} bytes of object {}", offset, output.size(), size,
		                 location.object->pathId);
	}
	return _bundle.ReadNode(*location.node, location.file->GetDataOffset() + location.object->byteStart + offset, output);
}

Result<ObjectLocation> AssetSet::FindNamed(std::string_view nodePath, ClassId classId, std::string_view name)
{
	auto file = File(nodePath);
	if (!file)
	{
		return file.GetError();
	}
	const auto* node = _bundle.FindNode(nodePath);
	std::vector<std::byte> start(4 + name.size());
	for (const auto& object : (*file)->GetObjects())
	{
		if (object.classId != static_cast<int32_t>(classId) || object.byteSize < start.size())
		{
			continue;
		}
		if (auto read = _bundle.ReadNode(*node, (*file)->GetDataOffset() + object.byteStart, start); !read)
		{
			return read.GetError();
		}
		BinaryReader reader(start);
		if (reader.Read<uint32_t>() != name.size())
		{
			continue;
		}
		const auto text = reader.ReadBytes(name.size());
		if (std::string_view(reinterpret_cast<const char*>(text.data()), text.size()) == name)
		{
			return ObjectLocation {.node = node, .file = *file, .object = &object};
		}
	}
	return MakeError("'{}' has no object of class {} with the name '{}'", nodePath, static_cast<int32_t>(classId), name);
}

Result<const MonoScript*> AssetSet::Script(std::string_view fromNodePath, const PPtr& pointer)
{
	auto location = Resolve(fromNodePath, pointer);
	if (!location)
	{
		return location.GetError();
	}
	const auto key = std::make_pair(location->node->path, location->object->pathId);
	if (const auto it = _scripts.find(key); it != _scripts.end())
	{
		return &it->second;
	}
	if (location->object->classId != static_cast<int32_t>(ClassId::MonoScript))
	{
		return MakeError("the object {} is class {}, not a MonoScript", pointer.pathId, location->object->classId);
	}
	auto data = Read(*location);
	if (!data)
	{
		return data.GetError();
	}
	auto script = ReadMonoScript(*data);
	if (!script)
	{
		return script.GetError();
	}
	return &_scripts.emplace(key, std::move(*script)).first->second;
}

} // namespace moa::unityfs
