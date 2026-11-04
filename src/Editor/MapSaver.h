/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include <moa/common/Result.h>
#include <moa/gamestate/DistrictsWriter.h>
#include <moa/gamestate/GameState.h>
#include <moa/gamestate/GameStateWriter.h>
#include <moa/gamestate/QuestSave.h>
#include <moa/gamestate/RegionTable.h>

#include "ECS/Components/MapPaths.h"
#include "Resources/GameDataExportInterface.h"
#include "Resources/ResourcesInterface.h"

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

/// The folder for the start maps that the editor saves, relative to the working folder. The editor never writes into a
/// game folder.
constexpr auto k_DefaultMapFolder = "exports/maps";

/// Make the path record to save for a path, at a position in `m_paths`. A path keeps its original record if its points
/// and its road set did not change. For a changed path, the length and the step are 0, so that the game computes them
/// again; a path that was fully built gets a built distance longer than the new path, so that it stays fully built.
[[nodiscard]] gamestate::Path SavedPath(const ecs::components::MapPath& path, const gamestate::Path& original, int32_t index);

/// Make the path record to save for a path that the user added, at a position in `m_paths`. The path is fully built:
/// its built distance is longer than the path. The length and the step are 0, so that the game computes them.
[[nodiscard]] gamestate::Path NewPathRecord(const ecs::components::MapPath& path, int32_t index);

/// Make the edited map objects for the writer from the map objects in the registry. Each object starts from its
/// record in the original GameState (or the record that it is a copy of), and the fields that the editor shows take
/// the values of the components. If the registry has paths, the paths that are not deleted go in their original
/// order.
[[nodiscard]] gamestate::EditedGameState CollectEdits(const ecs::Registry& registry, const gamestate::GameState& original);

/// Make the new statuses of the quests in the registry. A quest with no known status keeps its original text, so it
/// gives no edit.
[[nodiscard]] std::vector<gamestate::QuestStatusEdit> CollectQuestEdits(const ecs::Registry& registry);

/// Make the `MAHandPowerInfo` text with the hand powers of the registry. Only the changed values differ from the
/// original text. The hand powers are data of the game for all maps, not data of the start map.
[[nodiscard]] Result<std::string> MakeHandPowersJson(resources::ResourcesInterface& resources, const ecs::Registry& registry);

/// Make the rows of the region table for the writer from the region rows in the registry: the original rows in their
/// order, then the rows that the user added.
[[nodiscard]] std::vector<gamestate::EditedRegion> CollectRegionEdits(const ecs::Registry& registry);

/// Make the `ReactDistrictTable` text with the region rows of the registry. Only the changed values differ from the
/// original text. The region table is data of the game for all maps, not data of the start map.
[[nodiscard]] Result<std::string> MakeRegionTableJson(resources::ResourcesInterface& resources, const ecs::Registry& registry);

/// Return the new text of each flow script whose text in the registry differs from the original text in the cache.
[[nodiscard]] std::vector<resources::ScriptTextUpdate> CollectScriptEdits(resources::FlowScriptCache& originals,
                                                                          const ecs::Registry& registry);

/// Make the start map with the edits of the registry (objects, paths and quests) as GameState JSON. Only the changed values
/// differ from the original text.
[[nodiscard]] Result<std::string> MakeStartMapJson(resources::ResourcesInterface& resources, const ecs::Registry& registry);

/// Write the start map with the edits of the registry as GameState JSON, to `seedmoa-<date>-<time>.json` in the
/// folder. Return the path of the file.
[[nodiscard]] Result<std::filesystem::path> SaveStartMap(resources::ResourcesInterface& resources,
                                                         const ecs::Registry& registry, const std::filesystem::path& folder);

/// Make the edited districts for the writer from the district entities in the registry. An edge keeps its original
/// normal unless an end of it changed.
[[nodiscard]] gamestate::EditedDistricts CollectDistrictEdits(const ecs::Registry& registry,
                                                              const gamestate::DistrictMap& original);

/// Make the districts with the edits of the registry as JSON. Only the changed values differ from the original text.
[[nodiscard]] Result<std::string> MakeDistrictsJson(resources::ResourcesInterface& resources, const ecs::Registry& registry);

/// Write the districts with the edits of the registry as JSON, to `MOADistricts-<date>-<time>.json` in the folder.
/// Return the path of the file.
[[nodiscard]] Result<std::filesystem::path> SaveDistricts(resources::ResourcesInterface& resources,
                                                          const ecs::Registry& registry, const std::filesystem::path& folder);

} // namespace moa::editor
