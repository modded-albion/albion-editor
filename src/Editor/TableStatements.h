/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>

#include <memory>
#include <string_view>
#include <vector>

#include <entt/entity/entity.hpp>
#include <moa/common/Result.h>
#include <moa/gamestate/RegionTable.h>
#include <moa/maparser/TableStatement.h>

#include "ECS/Commands/TableStatementCommands.h"
#include "Resources/GameDataExportInterface.h"
#include "Resources/ResourceTypes.h"

namespace moa::resources
{
class ResourcesInterface;
} // namespace moa::resources

namespace moa::ecs
{
class Registry;
namespace components
{
struct TableStatement;
struct TableStatementText;
} // namespace components
} // namespace moa::ecs

/// The fields of the game tables that hold statements: the load, the check of an edit, the export, and the links from
/// the regions.
namespace moa::editor
{

/// The names of the TextAssets of the tables whose fields hold statements, in the order of the fields, one time each.
[[nodiscard]] std::vector<std::string_view> StatementTables();

/// Load the tables whose fields hold statements through the resource caches, and the creature table for the checks.
/// Put the names that the checks use in the registry context (the region names come from the region rows of the
/// registry), then make one entity for each field that holds statements. Load the function table into the context
/// before. Return the number of entities. A table that does not load gives no entities.
size_t LoadTableStatements(resources::ResourcesInterface& resources, resources::GameData& gameData, ecs::Registry& registry);

/// Remove the tables from the caches, so that new game data can replace them.
void ForgetTableStatements(resources::ResourcesInterface& resources);

/// Return true if the text of a field differs from its text in the table of the cache.
[[nodiscard]] bool IsTableStatementEdited(resources::ResourcesInterface& resources,
                                          const ecs::components::TableStatement& field,
                                          const ecs::components::TableStatementText& text);

/// Return the new text of each table that has an edited field. Only the edited fields differ from the original text.
[[nodiscard]] Result<std::vector<resources::ScriptTextUpdate>>
CollectTableStatementEdits(resources::ResourcesInterface& resources, const ecs::Registry& registry);

/// A table field that names a region in an argument of one of its calls.
struct RegionLink
{
	entt::entity entity = entt::null;
	maparser::RegionArgument argument;
};

/// Find the table fields whose calls name a region: by its id (`District14`, `d14`, `14`) or by its shown name, with no
/// attention to case.
[[nodiscard]] std::vector<RegionLink> FindRegionLinks(const ecs::Registry& registry, const gamestate::Region& region);

/// Make the command that changes the region that a link names. Only the bytes of the region id change.
[[nodiscard]] Result<std::unique_ptr<ecs::commands::ChangeTableStatement>>
MakeSetLinkRegion(const ecs::Registry& registry, const RegionLink& link, std::string_view regionId);

} // namespace moa::editor
