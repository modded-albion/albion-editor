/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <array>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

#include <moa/common/Result.h>

#include "Bundle.h"

namespace moa::unityfs
{

/// The Unity class identifiers that the tools read.
enum class ClassId : int32_t
{
	GameObject = 1,
	Transform = 4,
	Material = 21,
	MeshRenderer = 23,
	Texture2D = 28,
	MeshFilter = 33,
	Mesh = 43,
	TextAsset = 49,
	MonoBehaviour = 114,
	MonoScript = 115,
	ResourceManager = 147,
	SkinnedMeshRenderer = 137,
	TerrainData = 156,
	LODGroup = 205,
	Terrain = 218,
	RectTransform = 224,
};

/// A reference from one object to another. File 0 is the same file; file N is external file N - 1.
struct PPtr
{
	int32_t fileId = 0;
	int64_t pathId = 0;

	[[nodiscard]] bool IsNull() const { return pathId == 0; }
	bool operator==(const PPtr&) const = default;
};

struct SerializedType
{
	int32_t classId = 0;
	bool stripped = false;
	int16_t scriptTypeIndex = -1;
	std::array<uint8_t, 16> scriptId {};
	std::array<uint8_t, 16> typeHash {};
};

struct ObjectInfo
{
	int64_t pathId = 0;
	uint64_t byteStart = 0; ///< The position of the object data, from the start of the data section.
	uint32_t byteSize = 0;
	int32_t typeIndex = 0;
	int32_t classId = 0;
	uint64_t tableOffset = 0; ///< The position of the entry of the object in the object table, from the start of the file.
};

struct ExternalFile
{
	std::array<uint8_t, 16> guid {};
	int32_t type = 0;
	std::string path; ///< For example "archive:/CAB-.../CAB-..." or "globalgamemanagers.assets".
};

/// The header and metadata of a Unity serialized file (formats 22 and 23). It does not keep the object data: read
/// that with `ReadObject`, so that a large file stays on disk.
class SerializedFile
{
public:
	/// The number of bytes to read before `Parse` knows the size of the metadata.
	static constexpr size_t k_HeaderSize = 48;

	/// Return the size of the header and metadata, from the first `k_HeaderSize` bytes.
	[[nodiscard]] static Result<size_t> MetadataEnd(std::span<const std::byte> header);

	/// Parse the header and metadata. The span must hold at least `MetadataEnd` bytes.
	[[nodiscard]] static Result<SerializedFile> Parse(std::span<const std::byte> data);

	/// Read the header and metadata of one node of a bundle.
	[[nodiscard]] static Result<SerializedFile> Open(Bundle& bundle, const Node& node);

	[[nodiscard]] uint32_t GetFormat() const { return _format; }
	[[nodiscard]] const std::string& GetUnityVersion() const { return _unityVersion; }
	[[nodiscard]] int32_t GetPlatform() const { return _platform; }
	[[nodiscard]] bool HasTypeTrees() const { return _typeTrees; }
	[[nodiscard]] uint64_t GetDataOffset() const { return _dataOffset; }
	[[nodiscard]] std::span<const SerializedType> GetTypes() const { return _types; }
	[[nodiscard]] std::span<const ObjectInfo> GetObjects() const { return _objects; }
	[[nodiscard]] std::span<const PPtr> GetScripts() const { return _scripts; }
	[[nodiscard]] std::span<const ExternalFile> GetExternals() const { return _externals; }

	/// Return the object with this path identifier, or null.
	[[nodiscard]] const ObjectInfo* FindObject(int64_t pathId) const;

	/// Read the data of one object from the bundle node that holds this file.
	[[nodiscard]] Result<std::vector<std::byte>> ReadObject(Bundle& bundle, const Node& node, const ObjectInfo& object) const;

private:
	uint32_t _format = 0;
	std::string _unityVersion;
	int32_t _platform = 0;
	bool _typeTrees = false;
	uint64_t _dataOffset = 0;
	uint64_t _fileSize = 0;
	std::vector<SerializedType> _types;
	std::vector<ObjectInfo> _objects;
	std::vector<PPtr> _scripts;
	std::vector<ExternalFile> _externals;
	std::unordered_map<int64_t, size_t> _objectIndex;
};

} // namespace moa::unityfs
