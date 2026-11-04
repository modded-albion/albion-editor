/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <moa/common/Result.h>

#include "Bundle.h"
#include "Objects.h"
#include "SerializedFile.h"

namespace moa::unityfs
{

/// One object, and the serialized file that holds it.
struct ObjectLocation
{
	const Node* node = nullptr;
	const SerializedFile* file = nullptr;
	const ObjectInfo* object = nullptr;
};

/// The serialized files of one bundle. It opens each file when a reader first needs it, and it follows PPtrs from
/// one file to another through the external file list.
class AssetSet
{
public:
	explicit AssetSet(Bundle& bundle);

	/// Return the serialized file of the node with this path, and open it if it is not open.
	[[nodiscard]] Result<const SerializedFile*> File(std::string_view nodePath);

	/// Find the object that a PPtr in the file `fromNodePath` points to.
	[[nodiscard]] Result<ObjectLocation> Resolve(std::string_view fromNodePath, const PPtr& pointer);

	/// Read the data of an object.
	[[nodiscard]] Result<std::vector<std::byte>> Read(const ObjectLocation& location);

	/// Read a part of the data of an object: `output.size()` bytes from `offset`. For a large object, a reader can read
	/// only the part that it needs.
	Result<void> ReadPart(const ObjectLocation& location, uint64_t offset, std::span<std::byte> output);

	/// Return the MonoScript of a MonoBehaviour script PPtr. The set keeps each script after the first read.
	[[nodiscard]] Result<const MonoScript*> Script(std::string_view fromNodePath, const PPtr& pointer);

	/// Find the first object of a class with this name, in the file of the node. Most asset classes (TextAsset, Mesh,
	/// Texture2D, Material) start with their name, so the set reads only the start of each object.
	[[nodiscard]] Result<ObjectLocation> FindNamed(std::string_view nodePath, ClassId classId, std::string_view name);

	[[nodiscard]] Bundle& GetBundle() { return _bundle; }

private:
	/// Return the node path that an external file path names, or an empty text if the bundle has no such node.
	[[nodiscard]] std::string NodeForExternal(const std::string& externalPath) const;

	Bundle& _bundle;
	std::map<std::string, std::unique_ptr<SerializedFile>, std::less<>> _files;
	std::map<std::pair<std::string, int64_t>, MonoScript> _scripts;
};

} // namespace moa::unityfs
