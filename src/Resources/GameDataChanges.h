/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#if !defined(__EMSCRIPTEN__)

#include <cstddef>
#include <cstdint>

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include <moa/common/Result.h>
#include <moa/terrain/LandMaps.h>
#include <moa/terrain/SceneTrees.h>
#include <moa/terrain/TerrainData.h>
#include <moa/terrain/TerrainWrite.h>
#include <moa/unityfs/Bundle.h>
#include <moa/unityfs/SerializedFile.h>

#include "GameDataExportInterface.h"

// The changes of the game data that an edit of the map makes. The copy of the game data and the map override both use
// them: the copy writes them into the bundle, and the override writes them as plain files.
namespace moa::resources::changes
{

/// The serialized file of the TextAssets, the coast map and the camera floor.
constexpr auto k_TextAssetNode = "resources.assets";
/// The serialized file with the `ResourceManager`: the paths that `Resources.Load` takes.
constexpr auto k_GlobalManagersNode = "globalgamemanagers";
constexpr auto k_StartMapName = "seedmoa";
constexpr auto k_DistrictsName = "MOADistricts";
constexpr auto k_HandPowersName = "MAHandPowerInfo";
constexpr auto k_RegionTableName = "ReactDistrictTable";
constexpr auto k_CoastMapName = "coastmap";
constexpr auto k_CameraFloorName = "CameraBaseHeightMap";
constexpr auto k_SceneNode = "level1";
constexpr auto k_TreeHolderPrefix = "TreeHolder";

/// One object, by its path id, and its data.
struct NamedObject
{
	int64_t pathId = 0;
	std::vector<std::byte> data;
};

/// Find the one object of a class with a name, and read its data.
[[nodiscard]] Result<NamedObject> ReadNamedObject(unityfs::Bundle& bundle, const unityfs::Node& node,
                                                  const unityfs::SerializedFile& file, unityfs::ClassId classId,
                                                  std::string_view name);

/// The TerrainData object before and after the new heights.
struct LandObject
{
	const unityfs::Node* node = nullptr;
	std::vector<std::byte> before; ///< The data of the object in the game data.
	std::vector<std::byte> after;  ///< The data with the new heights, the new patch data and the moved trees.
	terrain::TerrainData terrain;  ///< The object before the edit.
	terrain::TerrainWriteReport report;

	/// The samples of the land before and after the edit.
	[[nodiscard]] terrain::LandSamples Samples(const LandUpdate& land) const
	{
		return {.before = terrain.heights,
		        .after = land.heights,
		        .resolution = terrain.resolution,
		        .heightScale = terrain.scale[1]};
	}
};

/// Read the TerrainData object of the update, and make its data with the new heights.
[[nodiscard]] Result<LandObject> MakeLandObject(unityfs::Bundle& bundle, const LandUpdate& land);

/// A change of one object with the same size.
struct ObjectBytesChange
{
	int64_t pathId = 0;
	std::vector<std::byte> before;
	std::vector<std::byte> after;
	size_t changedCells = 0;
};

/// Calculate the new coast map (the bytes of the TextAsset) for the edited land. Return no value when no cell
/// changes.
[[nodiscard]] Result<std::optional<ObjectBytesChange>> MakeCoastMapChange(unityfs::Bundle& bundle, const unityfs::Node& node,
                                                                          const unityfs::SerializedFile& file,
                                                                          const terrain::LandSamples& land);

/// The new camera floor: the whole object, and the image data (all mip levels) before and after.
struct CameraFloorChange
{
	int64_t pathId = 0;
	std::vector<std::byte> object; ///< The data of the object with the new image data.
	std::vector<std::byte> imageBefore;
	std::vector<std::byte> imageAfter;
	size_t changedCells = 0;
};

/// Calculate the new camera floor for the edited land. Return no value when no pixel changes.
[[nodiscard]] Result<std::optional<CameraFloorChange>> MakeCameraFloorChange(unityfs::Bundle& bundle, const unityfs::Node& node,
                                                                             const unityfs::SerializedFile& file,
                                                                             const terrain::LandSamples& land);

/// The TreeHolder transforms of the scene that stand on changed land.
struct SceneTreeMoves
{
	const unityfs::Node* node = nullptr;
	std::optional<unityfs::SerializedFile> file;
	std::vector<std::byte> nodeBytes;                                   ///< The data of the whole scene file.
	std::unordered_map<int64_t, std::pair<uint64_t, uint64_t>> objects; ///< The start and size of each Transform, by path id.
	std::unordered_map<int64_t, std::string> names; ///< The name of the GameObject of each Transform, by path id.
	terrain::TransformMoves moves;
};

/// Find each TreeHolder of the scene on changed land, and its new local height.
[[nodiscard]] Result<SceneTreeMoves> MakeSceneTreeMoves(unityfs::Bundle& bundle, const LandUpdate& update,
                                                        const terrain::LandSamples& land);

/// The resource paths of the objects of `resources.assets`, by path id, from the `ResourceManager`. An object can have
/// more than one path.
[[nodiscard]] Result<std::map<int64_t, std::vector<std::string>>> ResourcePaths(unityfs::Bundle& bundle);

} // namespace moa::resources::changes

#endif
