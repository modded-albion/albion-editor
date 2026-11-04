/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include <moa/common/Result.h>

#include "Resources/GameDataExportInterface.h"

namespace moa::resources
{
class ResourcesInterface;
} // namespace moa::resources

namespace moa::ecs
{
class Registry;
} // namespace moa::ecs

namespace moa::editor
{

/// Make the heights of the land for a copy of the game data, when the edits of the user changed the samples of the
/// TerrainData. Return no value when the land has the samples of the game data.
[[nodiscard]] std::optional<resources::LandUpdate> CollectLandEdit(resources::ResourcesInterface& resources,
                                                                   const ecs::Registry& registry);

/// Make the edited start map and districts as JSON on this thread, then start to write a changed copy of the game
/// data with them on the thread of the export service. Return the path of the copy.
[[nodiscard]] Result<std::filesystem::path> StartGameDataCopy(resources::ResourcesInterface& resources,
                                                              const ecs::Registry& registry,
                                                              resources::GameDataExportInterface& exporter,
                                                              const std::filesystem::path& dataFile);

/// The folder of the map overrides of the user, where the mod loader finds them:
/// `%LOCALAPPDATA%/MastersOfAlbionReforged/maps` (on other systems, `~/.local/share/MastersOfAlbionReforged/maps`).
/// Return no value if the folder of the user is not known.
[[nodiscard]] std::optional<std::filesystem::path> DefaultMapsFolder();

/// Make the edited start map, districts, scripts and land on this thread, then start to write a map override with the
/// items that differ from the game data, on the thread of the export service. With `modZip`, the override and the
/// packs go into a mod zip in place of the folder. Return the folder of the override, or the zip.
[[nodiscard]] Result<std::filesystem::path>
StartMapOverrideExport(resources::ResourcesInterface& resources, const ecs::Registry& registry,
                       resources::GameDataExportInterface& exporter, const std::filesystem::path& dataFile,
                       const std::filesystem::path& mapsFolder, const std::string& name,
                       std::optional<resources::ModZipRequest> modZip = std::nullopt);

/// The development folder of the custom object packs: `packs` next to the folder of the map overrides. Return no
/// value if the folder of the user is not known.
[[nodiscard]] std::optional<std::filesystem::path> DefaultPacksFolder();

/// The pack folders (folders with a `pack.json`) in a folder, sorted by name, for a mod zip.
[[nodiscard]] std::vector<resources::ModZipPack> ListPackFolders(const std::filesystem::path& packsFolder);

/// Make the text of the status line for a copy or an override that is being written or that is done.
[[nodiscard]] std::string DescribeGameDataCopy(const resources::GameDataExportStatus& status);

} // namespace moa::editor
