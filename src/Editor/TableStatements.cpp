/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "TableStatements.h"

#include <cctype>

#include <algorithm>
#include <format>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <tuple>
#include <utility>

#include <moa/gamestate/KnackTable.h>
#include <spdlog/spdlog.h>

#include "ECS/Archetypes/TableStatementArchetypes.h"
#include "ECS/Components/Regions.h"
#include "ECS/Components/TableStatements.h"
#include "ECS/Registry.h"
#include "Resources/ResourcesInterface.h"

namespace moa::editor
{

namespace
{
using ecs::components::TableStatement;
using ecs::components::TableStatementText;
namespace ids = resources::ids;

/// The tables that give names to the checks, in addition to the tables with statements.
constexpr std::string_view k_CreatureTable = "MACreatureInfo";

[[nodiscard]] std::string Lower(std::string_view text)
{
	std::string result(text);
	std::ranges::transform(result, result.begin(),
	                       [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
	return result;
}

/// Load one table through the TextAsset cache and the table cache, or return an empty handle.
[[nodiscard]] auto LoadTable(resources::ResourcesInterface& resources, resources::GameData& gameData, std::string_view name)
{
	const auto id = ids::KnackTableId(name);
	auto text = resources::LoadResourceAt(resources.GetTextAssets(), id, gameData, resources::k_ResourcesFile, name);
	if (!text)
	{
		return decltype(resources.GetKnackTables()[id]) {};
	}
	return resources::LoadResourceAt(resources.GetKnackTables(), id, *text);
}

void AddNames(std::set<std::string, std::less<>>& names, const std::vector<gamestate::KnackRow>* rows, std::string_view key)
{
	if (rows == nullptr)
	{
		return;
	}
	for (const auto& row : *rows)
	{
		if (const auto name = row.Get(key); !name.empty())
		{
			names.emplace(name);
		}
	}
}

/// The original text of a field, from the table in the cache.
[[nodiscard]] std::optional<std::string> OriginalText(resources::ResourcesInterface& resources, const TableStatement& field)
{
	const auto id = ids::KnackTableId(field.table);
	auto& tables = resources.GetKnackTables();
	if (!tables.contains(id))
	{
		return std::nullopt;
	}
	const auto table = tables[id];
	if (!table || field.row < 0 || static_cast<size_t>(field.row) >= table->size())
	{
		return std::nullopt;
	}
	return std::string((*table)[static_cast<size_t>(field.row)].Get(field.key));
}

[[nodiscard]] bool NamesRegion(std::string_view id, const gamestate::Region& region)
{
	const auto normalised = maparser::NormaliseRegionId(id);
	return normalised == maparser::NormaliseRegionId(region.districtId) || normalised == Lower(region.name);
}
} // namespace

std::vector<std::string_view> StatementTables()
{
	std::vector<std::string_view> tables;
	for (const auto& field : maparser::StatementFields())
	{
		if (std::ranges::find(tables, field.table) == tables.end())
		{
			tables.push_back(field.table);
		}
	}
	return tables;
}

size_t LoadTableStatements(resources::ResourcesInterface& resources, resources::GameData& gameData, ecs::Registry& registry)
{
	std::map<std::string_view, std::shared_ptr<std::vector<gamestate::KnackRow>>> tables;
	for (const auto name : StatementTables())
	{
		if (auto table = LoadTable(resources, gameData, name); table)
		{
			tables.emplace(name, table.handle());
		}
		else
		{
			spdlog::warn("the table '{}' did not load: the editor does not show its statements", name);
		}
	}
	const auto creatures = LoadTable(resources, gameData, k_CreatureTable);
	const auto find = [&](std::string_view name) {
		const auto it = tables.find(name);
		return it != tables.end() ? it->second.get() : nullptr;
	};

	auto names = std::make_shared<maparser::StatementNames>();
	AddNames(names->gifts, find("NGBusinessGift"), "m_name");
	AddNames(names->nightCards, find("MANightCardInfo"), "m_name");
	AddNames(names->creatures, creatures ? &*creatures : nullptr, "m_name");
	for (const auto& [entity, row] : registry.View<const ecs::components::RegionRow>().each())
	{
		names->regions.insert(Lower(row.value.districtId));
		names->regions.insert(Lower(row.value.name));
	}
	registry.Context().insert_or_assign(ecs::components::TableStatementNames {.names = std::move(names)});

	size_t created = 0;
	for (const auto& [name, table] : tables)
	{
		created += ecs::archetypes::CreateTableStatements(registry, name, *table);
	}
	return created;
}

void ForgetTableStatements(resources::ResourcesInterface& resources)
{
	for (const auto name : StatementTables())
	{
		resources.GetKnackTables().erase(ids::KnackTableId(name));
		resources.GetTextAssets().erase(ids::KnackTableId(name));
	}
	resources.GetKnackTables().erase(ids::KnackTableId(k_CreatureTable));
	resources.GetTextAssets().erase(ids::KnackTableId(k_CreatureTable));
}

bool IsTableStatementEdited(resources::ResourcesInterface& resources, const TableStatement& field,
                            const TableStatementText& text)
{
	const auto original = OriginalText(resources, field);
	return original && *original != text.text;
}

Result<std::vector<resources::ScriptTextUpdate>> CollectTableStatementEdits(resources::ResourcesInterface& resources,
                                                                            const ecs::Registry& registry)
{
	std::map<std::string, std::vector<gamestate::KnackTextEdit>> edits;
	for (const auto& [entity, field, text] : registry.View<const TableStatement, const TableStatementText>().each())
	{
		if (IsTableStatementEdited(resources, field, text))
		{
			edits[field.table].push_back({.row = static_cast<size_t>(field.row), .key = field.key, .value = text.text});
		}
	}
	std::vector<resources::ScriptTextUpdate> updates;
	for (auto& [table, tableEdits] : edits)
	{
		const auto id = ids::KnackTableId(table);
		if (!resources.GetTextAssets().contains(id) || !resources.GetTextAssets()[id])
		{
			return MakeError("the original text of the table '{}' is not in the cache", table);
		}
		const auto& asset = *resources.GetTextAssets()[id];
		const std::string_view original(reinterpret_cast<const char*>(asset.bytes.data()), asset.bytes.size());
		auto written = gamestate::WriteKnackTable(original, tableEdits);
		if (!written)
		{
			return MakeError("the table '{}' does not write: {}", table, written.GetError().message);
		}
		updates.push_back({.name = table, .pathId = std::nullopt, .text = std::move(*written)});
	}
	return updates;
}

std::vector<RegionLink> FindRegionLinks(const ecs::Registry& registry, const gamestate::Region& region)
{
	std::vector<RegionLink> links;
	for (const auto& [entity, field, text] : registry.View<const TableStatement, const TableStatementText>().each())
	{
		for (auto& argument : maparser::FindRegionArguments(text.script, text.text))
		{
			if (NamesRegion(argument.id.In(text.text), region))
			{
				links.push_back({.entity = entity, .argument = std::move(argument)});
			}
		}
	}
	std::ranges::sort(links, {}, [&](const RegionLink& link) {
		const auto& field = registry.Get<TableStatement>(link.entity);
		return std::tuple(!link.argument.unlocks, field.table, field.row, link.argument.line);
	});
	return links;
}

Result<std::unique_ptr<ecs::commands::ChangeTableStatement>>
MakeSetLinkRegion(const ecs::Registry& registry, const RegionLink& link, std::string_view regionId)
{
	if (regionId.empty() || regionId.find_first_of(",()[]{}|;\"\r\n") != std::string_view::npos)
	{
		return MakeError("the region id '{}' cannot go in a statement", regionId);
	}
	const auto* field = registry.TryGet<TableStatement>(link.entity);
	if (field == nullptr)
	{
		return MakeError("the link has no table field");
	}
	const maparser::TextEdit edit {.span = link.argument.id, .text = std::string(regionId)};
	return ecs::commands::MakeEditTableStatement(
	    registry, link.entity, std::span(&edit, 1),
	    std::format("Set the region of {} in {} {}.{}", link.argument.function, field->table, field->rowName, field->key), 0);
}

} // namespace moa::editor
