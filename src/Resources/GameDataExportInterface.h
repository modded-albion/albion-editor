/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstdint>

#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include <moa/common/Result.h>
#include <moa/modzip/ModInfo.h>

#include "CustomPack.h"

namespace moa::resources
{

/// What to put in a changed copy of the game data.
/// The new text of one flow script or one game table. The path id tells which TextAsset changes, because some flow
/// scripts of different folders have one name. A game table has a name that no other TextAsset has.
struct ScriptTextUpdate
{
	std::string name;
	/// The TextAsset to change, or no value to find it by its name.
	std::optional<int64_t> pathId;
	std::string text;
};

/// The new heights of the land: the samples of one TerrainData object.
struct LandUpdate
{
	std::string node;   ///< The serialized file of the TerrainData.
	int64_t pathId = 0; ///< The TerrainData object.
	std::vector<int16_t> heights;
	/// The world position (x, z) of the first sample, and the distance between two samples on x and z. The export
	/// uses them to find the scene objects on the changed land.
	std::array<float, 2> origin {};
	std::array<float, 2> spacing {};
};

struct GameDataExportRequest
{
	std::filesystem::path dataFile; ///< The game data to copy. It does not change.
	std::filesystem::path output;   ///< The copy. It must be in the export folder for game data.
	std::string startMapJson;       ///< The new text of the TextAsset `seedmoa`.
	std::string districtsJson;      ///< The new text of the TextAsset `MOADistricts`.
	/// The new text of the TextAsset `MAHandPowerInfo`, or no value to keep it.
	std::optional<std::string> handPowersJson;
	/// The new text of the TextAsset `ReactDistrictTable`, or no value to keep it.
	std::optional<std::string> regionTableJson;
	std::vector<ScriptTextUpdate> scripts; ///< The flow scripts that changed.
	std::optional<LandUpdate> land;        ///< The heights of the land, if they changed.
	bool keepBlockGrid = false;            ///< Keep the block grid of the original after the changed node.
};

/// A pack folder (a folder with a `pack.json`, for example in `%LOCALAPPDATA%/MastersOfAlbionReforged/packs`) to put
/// into a mod zip.
struct ModZipPack
{
	std::string name;             ///< The name of the folder in the zip: `packs/<name>/`.
	std::filesystem::path folder; ///< The folder on the disk.
};

/// Write the map override into a mod zip, in place of a folder of the overrides. The player puts the zip into the
/// folder `mods` of the game.
struct ModZipRequest
{
	std::filesystem::path outputFolder; ///< The zip goes to `<outputFolder>/<id>.zip`. It must not be a game folder.
	/// The id, the name, the version, the author and the description. The export sets the game build, the contents, the
	/// tool and the date.
	modzip::ModInfo info;
	bool includeMap = true; ///< Put the map override into `map/`.
	std::vector<ModZipPack> packs;
#if defined(MOA_CUSTOM_CONTENT)
	/// The custom items of the editor. The export bakes them into the pack `packs/<k_CustomPackFolder>/`.
	std::optional<CustomPackSource> customPack;
#endif
};

/// What to put in a map override: the same edits as a copy of the game data, written as plain files into the folder
/// of the overrides. The mod loader gives them to the game.
struct MapOverrideRequest
{
	std::filesystem::path dataFile;   ///< The game data that the editor read. It does not change.
	std::filesystem::path mapsFolder; ///< The folder of the overrides.
	std::string name;                 ///< The name of the override: a folder in `mapsFolder`.
	std::string startMapJson;
	std::string districtsJson;
	std::optional<std::string> handPowersJson;
	std::optional<std::string> regionTableJson;
	std::vector<ScriptTextUpdate> scripts;
	std::optional<LandUpdate> land;
	/// Write a mod zip with the override and the packs, in place of the folder `mapsFolder/name`.
	std::optional<ModZipRequest> modZip;
};

enum class GameDataExportState : uint8_t
{
	Idle,
	Running,
	Done,
	Failed,
};

struct GameDataExportStatus
{
	GameDataExportState state = GameDataExportState::Idle;
	double progress = 0.0;        ///< From 0 to 1 while the copy is written.
	double seconds = 0.0;         ///< The time since the start.
	std::filesystem::path output; ///< The copy, or the folder of the override.
	std::string message;          ///< The result or the error.
};

/// Write changed copies of the game data, or map overrides, with the edited start map, districts and hand powers. The work runs
/// on a thread, so the editor continues to draw frames. Only one copy is written at a time.
class GameDataExportInterface
{
public:
	virtual ~GameDataExportInterface() = default;

	/// Start to write a copy. Return an error if a copy is already being written, if the output is not allowed, or if
	/// the platform cannot write the copy (the browser).
	[[nodiscard]] virtual Result<void> Start(GameDataExportRequest request) = 0;

	/// Start to write a map override with the edits. Only the items that differ from the game data go into it. Return
	/// an error if a copy or an override is being written, the name is not correct, or the platform cannot write it.
	[[nodiscard]] virtual Result<void> StartMapOverride(MapOverrideRequest request) = 0;

	[[nodiscard]] virtual GameDataExportStatus GetStatus() const = 0;
};

/// The path of the zip of a mod zip request: `<outputFolder>/<id>.zip`.
[[nodiscard]] std::filesystem::path ModZipPath(const ModZipRequest& request);

/// Return a free name for a copy in the export folder for game data: `data-<date>-<time>.unity3d`.
[[nodiscard]] std::filesystem::path NewGameDataExportPath();

} // namespace moa::resources
