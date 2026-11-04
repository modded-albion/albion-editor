/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/terrain/TerrainData.h"

#include <cstring>

#include <algorithm>

#include <moa/common/BinaryReader.h>
#include <moa/unityfs/Objects.h>

namespace moa::terrain
{

namespace
{
constexpr int32_t k_MaxElements = 100'000'000;
constexpr size_t k_TreeInstanceSize = 36;
constexpr size_t k_TreePrototypeSize = 20;

/// Read the count of an array, and set the failed flag of the reader if the count cannot fit in the bytes that are
/// left.
[[nodiscard]] size_t ReadCount(BinaryReader& reader, size_t elementSize)
{
	const auto count = reader.Read<int32_t>();
	if (count < 0 || count > k_MaxElements ||
	    static_cast<size_t>(count) > reader.Remaining() / std::max<size_t>(elementSize, 1))
	{
		reader.Seek(reader.Size() + 1);
		return 0;
	}
	return static_cast<size_t>(count);
}

/// Move to the next multiple of 4 bytes. Unity does not pad the end of an object.
void AlignInObject(BinaryReader& reader)
{
	reader.Seek(std::min((reader.Position() + 3) / 4 * 4, reader.Size()));
}

[[nodiscard]] std::vector<unityfs::PPtr> ReadPPtrs(BinaryReader& reader)
{
	std::vector<unityfs::PPtr> pointers(ReadCount(reader, 12));
	for (auto& pointer : pointers)
	{
		pointer = unityfs::ReadPPtr(reader);
	}
	return pointers;
}

/// Skip an array of bytes and the padding after it. Return the count.
size_t SkipByteArray(BinaryReader& reader)
{
	const auto count = ReadCount(reader, 1);
	reader.Skip(count);
	AlignInObject(reader);
	return count;
}

/// Read an array of floats.
[[nodiscard]] std::vector<float> ReadFloatArray(BinaryReader& reader)
{
	std::vector<float> values(ReadCount(reader, 4));
	for (auto& value : values)
	{
		value = reader.Read<float>();
	}
	return values;
}
} // namespace

Result<TerrainData> ReadTerrainData(std::span<const std::byte> data)
{
	BinaryReader reader(data);
	TerrainData terrain;
	terrain.name = unityfs::ReadAlignedString(reader);

	// The splat database.
	terrain.terrainLayers = ReadPPtrs(reader);
	terrain.alphaTextures = ReadPPtrs(reader);
	terrain.alphamapResolution = reader.Read<int32_t>();
	terrain.baseMapResolution = reader.Read<int32_t>();

	// The detail database. Each patch has two arrays of bytes: the layer of each detail and the number of objects.
	const auto patches = ReadCount(reader, 8);
	for (size_t i = 0; i < patches && !reader.Failed(); ++i)
	{
		SkipByteArray(reader);
		SkipByteArray(reader);
	}
	if (const auto prototypes = reader.Read<int32_t>(); prototypes != 0)
	{
		return MakeError("the TerrainData has {} detail prototypes; that layout is not known", prototypes);
	}
	terrain.detailPatchCount = reader.Read<int32_t>();
	terrain.detailPatchSamples = reader.Read<int32_t>();
	reader.Skip(4 * 4 + 3 * 4); // The tint of the waving grass, and its strength, amount and speed.
	reader.Skip(4);             // The scatter mode of the details.

	terrain.trees.resize(ReadCount(reader, k_TreeInstanceSize));
	terrain.layout.trees = reader.Position();
	for (auto& tree : terrain.trees)
	{
		for (auto& value : tree.position)
		{
			value = reader.Read<float>();
		}
		tree.widthScale = reader.Read<float>();
		tree.heightScale = reader.Read<float>();
		tree.rotation = reader.Read<float>();
		tree.colour = reader.Read<uint32_t>();
		tree.lightmapColour = reader.Read<uint32_t>();
		tree.prototype = reader.Read<int32_t>();
	}
	terrain.treePrototypes.resize(ReadCount(reader, k_TreePrototypeSize));
	for (auto& prototype : terrain.treePrototypes)
	{
		prototype.prefab = unityfs::ReadPPtr(reader);
		prototype.bendFactor = reader.Read<float>();
		prototype.navMeshLod = reader.Read<int32_t>();
	}
	static_cast<void>(ReadPPtrs(reader)); // The texture atlases that Unity loads before the details.
	reader.Skip(3 * 12);                  // The shaders of the details: billboards, lit meshes, grass meshes.

	// The heightmap.
	const auto heightCount = ReadCount(reader, 2);
	terrain.heights.resize(heightCount);
	terrain.layout.heights = reader.Position();
	if (const auto bytes = reader.ReadBytes(heightCount * 2); bytes.size() == heightCount * 2)
	{
		std::memcpy(terrain.heights.data(), bytes.data(), bytes.size());
	}
	AlignInObject(reader);
	if (SkipByteArray(reader) != 0 || SkipByteArray(reader) != 0)
	{
		return MakeError("the TerrainData has holes; that layout is not checked");
	}
	reader.Skip(1); // Unity compresses the texture of the holes.
	AlignInObject(reader);
	terrain.layout.patchErrors = reader.Position() + 4;
	terrain.patchErrors = ReadFloatArray(reader);
	terrain.layout.patchBounds = reader.Position() + 4;
	terrain.patchBounds = ReadFloatArray(reader);
	terrain.resolution = reader.Read<int32_t>();
	terrain.levels = reader.Read<int32_t>();
	for (auto& value : terrain.scale)
	{
		value = reader.Read<float>();
	}
	static_cast<void>(ReadPPtrs(reader)); // The shaders that Unity loads before the land.

	if (reader.Failed())
	{
		return MakeError("the TerrainData data is shorter than the layout");
	}
	if (reader.Remaining() != 0)
	{
		return MakeError("the TerrainData layout leaves {} of {} bytes", reader.Remaining(), reader.Size());
	}
	if (terrain.resolution <= 1 ||
	    static_cast<size_t>(terrain.resolution) * static_cast<size_t>(terrain.resolution) != heightCount)
	{
		return MakeError("the TerrainData has {} heights for the resolution {}", heightCount, terrain.resolution);
	}
	return terrain;
}

Result<TerrainComponent> ReadTerrainComponent(std::span<const std::byte> data)
{
	BinaryReader reader(data);
	TerrainComponent component;
	component.gameObject = unityfs::ReadPPtr(reader);
	component.enabled = reader.Read<uint8_t>() != 0;
	AlignInObject(reader);
	component.terrainData = unityfs::ReadPPtr(reader);
	if (reader.Failed())
	{
		return MakeError("the Terrain data is shorter than its first fields");
	}
	return component;
}

} // namespace moa::terrain
