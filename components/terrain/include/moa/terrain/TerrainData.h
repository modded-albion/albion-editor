/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <array>
#include <span>
#include <string>
#include <vector>

#include <moa/common/Result.h>
#include <moa/unityfs/SerializedFile.h>

namespace moa::terrain
{

/// One tree of the land. The position is normalised: 0 to 1 across the land on x and z, and 0 to 1 of the height
/// scale on y.
struct TreeInstance
{
	std::array<float, 3> position {};
	float widthScale = 1.0f;
	float heightScale = 1.0f;
	float rotation = 0.0f; ///< Radians about the up axis.
	uint32_t colour = 0xffffffff;
	uint32_t lightmapColour = 0xffffffff;
	int32_t prototype = 0; ///< The index in the tree prototypes.
};

struct TreePrototype
{
	unityfs::PPtr prefab;
	float bendFactor = 0.0f;
	int32_t navMeshLod = 0;
};

/// The places of the arrays of a TerrainData object that a writer changes: the byte position of the first element of
/// each array in the object data.
struct TerrainDataLayout
{
	size_t trees = 0;
	size_t heights = 0;
	size_t patchErrors = 0;
	size_t patchBounds = 0;
};

/// A Unity TerrainData (class 156) of Unity 6000.5: the heightmap of the land, and the lists of its layers and trees.
/// The reader keeps the parts that the tools use and checks the size of the parts that it skips.
struct TerrainData
{
	std::string name;
	std::vector<unityfs::PPtr> terrainLayers;
	std::vector<unityfs::PPtr> alphaTextures; ///< The splat maps.
	int32_t alphamapResolution = 0;
	int32_t baseMapResolution = 0;
	int32_t detailPatchCount = 0;
	int32_t detailPatchSamples = 0;
	std::vector<TreeInstance> trees;
	std::vector<TreePrototype> treePrototypes;
	/// The heights, `resolution * resolution` samples, row by row. A row has one z; the column gives x. A sample is a
	/// part of the height scale: height = sample / 32766 * scale[1].
	std::vector<int16_t> heights;
	int32_t resolution = 0;
	int32_t levels = 0;
	std::array<float, 3> scale {}; ///< The distance between samples on x and z, and the height scale on y.
	/// For each patch of each level of detail, the largest difference between the land and the land of that level, as
	/// a part of the height scale. Unity calculates it from the heights.
	std::vector<float> patchErrors;
	/// For each patch of each level of detail, the lowest and the highest sample, as parts of the height scale.
	std::vector<float> patchBounds;
	TerrainDataLayout layout;
};

/// Read a TerrainData object. The read must use all the bytes of the object, so that a different layout gives an
/// error. A land with detail prototypes or holes gives an error, because no data of the game proves those layouts.
[[nodiscard]] Result<TerrainData> ReadTerrainData(std::span<const std::byte> data);

/// The first fields of a Terrain component (class 218): the object that it is on, and the land data that it shows.
struct TerrainComponent
{
	unityfs::PPtr gameObject;
	bool enabled = false;
	unityfs::PPtr terrainData;
};

/// Read the first fields of a Terrain component. The rest of the component (materials, distances) is not read.
[[nodiscard]] Result<TerrainComponent> ReadTerrainComponent(std::span<const std::byte> data);

} // namespace moa::terrain
