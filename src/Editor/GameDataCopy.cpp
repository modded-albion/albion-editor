/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "GameDataCopy.h"

#include <cstdlib>

#include <algorithm>
#include <format>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include <moa/mapoverride/MapOverride.h>
#include <moa/modzip/ModInfo.h>
#include <moa/terrain/TerrainWrite.h>

#include "ECS/Components/Land.h"
#include "ECS/Registry.h"
#include "MapSaver.h"
#include "TableStatements.h"

namespace moa::editor
{

std::optional<resources::LandUpdate> CollectLandEdit(resources::ResourcesInterface& resources, const ecs::Registry& registry)
{
	const auto* edited = registry.Context().find<ecs::components::LandHeights>();
	auto& terrains = resources.GetTerrains();
	const auto id = resources::ids::k_Terrain.value();
	if (edited == nullptr || edited->revision == 0 || !terrains.contains(id) || !terrains[id])
	{
		return std::nullopt;
	}
	const auto& original = *terrains[id];
	if (original.heights.Resolution() != edited->heights.Resolution() || original.terrainDataNode.empty())
	{
		return std::nullopt;
	}
	auto heights = terrain::ToSamples(edited->heights, original.heightScale, original.baseHeight);
	// An edit that the user took back gives the samples of the game data, and the copy keeps the land as it is.
	if (heights == terrain::ToSamples(original.heights, original.heightScale, original.baseHeight))
	{
		return std::nullopt;
	}
	return resources::LandUpdate {.node = original.terrainDataNode,
	                              .pathId = original.terrainDataPathId,
	                              .heights = std::move(heights),
	                              .origin = original.heights.Origin(),
	                              .spacing = original.heights.Spacing()};
}

Result<std::filesystem::path> StartGameDataCopy(resources::ResourcesInterface& resources, const ecs::Registry& registry,
                                                resources::GameDataExportInterface& exporter,
                                                const std::filesystem::path& dataFile)
{
	auto startMap = MakeStartMapJson(resources, registry);
	if (!startMap)
	{
		return startMap.GetError();
	}
	auto districts = MakeDistrictsJson(resources, registry);
	if (!districts)
	{
		return districts.GetError();
	}
	// The hand powers are optional: without them, the copy keeps the original text.
	std::optional<std::string> handPowers;
	if (auto powers = MakeHandPowersJson(resources, registry); powers)
	{
		handPowers = std::move(*powers);
	}
	// The region table is optional too.
	std::optional<std::string> regionTable;
	if (auto regions = MakeRegionTableJson(resources, registry); regions)
	{
		regionTable = std::move(*regions);
	}
	// The game tables with edited statements are TextAssets with unique names, so they go with the flow scripts.
	auto scripts = CollectScriptEdits(resources.GetFlowScripts(), registry);
	auto tables = CollectTableStatementEdits(resources, registry);
	if (!tables)
	{
		return tables.GetError();
	}
	scripts.insert(scripts.end(), std::make_move_iterator(tables->begin()), std::make_move_iterator(tables->end()));
	auto output = resources::NewGameDataExportPath();
	resources::GameDataExportRequest request {
	    .dataFile = dataFile,
	    .output = output,
	    .startMapJson = std::move(*startMap),
	    .districtsJson = std::move(*districts),
	    .handPowersJson = std::move(handPowers),
	    .regionTableJson = std::move(regionTable),
	    .scripts = std::move(scripts),
	    .land = CollectLandEdit(resources, registry),
	    .keepBlockGrid = false,
	};
	if (auto started = exporter.Start(std::move(request)); !started)
	{
		return started.GetError();
	}
	return output;
}

std::optional<std::filesystem::path> DefaultMapsFolder()
{
#ifdef _WIN32
	wchar_t* value = nullptr;
	size_t length = 0;
	if (_wdupenv_s(&value, &length, L"LOCALAPPDATA") != 0 || value == nullptr)
	{
		return std::nullopt;
	}
	const std::unique_ptr<wchar_t, decltype(&std::free)> owner(value, &std::free);
	return mapoverride::MapsFolderIn(std::filesystem::path(owner.get()));
#else
	const char* home = std::getenv("HOME");
	if (home == nullptr)
	{
		return std::nullopt;
	}
	return mapoverride::MapsFolderIn(std::filesystem::path(home) / ".local" / "share");
#endif
}

Result<std::filesystem::path> StartMapOverrideExport(resources::ResourcesInterface& resources, const ecs::Registry& registry,
                                                     resources::GameDataExportInterface& exporter,
                                                     const std::filesystem::path& dataFile,
                                                     const std::filesystem::path& mapsFolder, const std::string& name,
                                                     std::optional<resources::ModZipRequest> modZip)
{
	auto startMap = MakeStartMapJson(resources, registry);
	if (!startMap)
	{
		return startMap.GetError();
	}
	auto districts = MakeDistrictsJson(resources, registry);
	if (!districts)
	{
		return districts.GetError();
	}
	std::optional<std::string> handPowers;
	if (auto powers = MakeHandPowersJson(resources, registry); powers)
	{
		handPowers = std::move(*powers);
	}
	std::optional<std::string> regionTable;
	if (auto regions = MakeRegionTableJson(resources, registry); regions)
	{
		regionTable = std::move(*regions);
	}
	// The game tables with edited statements go with the flow scripts, as in the copy of the game data.
	auto scripts = CollectScriptEdits(resources.GetFlowScripts(), registry);
	auto tables = CollectTableStatementEdits(resources, registry);
	if (!tables)
	{
		return tables.GetError();
	}
	scripts.insert(scripts.end(), std::make_move_iterator(tables->begin()), std::make_move_iterator(tables->end()));
	resources::MapOverrideRequest request {
	    .dataFile = dataFile,
	    .mapsFolder = mapsFolder,
	    .name = name,
	    .startMapJson = std::move(*startMap),
	    .districtsJson = std::move(*districts),
	    .handPowersJson = std::move(handPowers),
	    .regionTableJson = std::move(regionTable),
	    .scripts = std::move(scripts),
	    .land = CollectLandEdit(resources, registry),
	    .modZip = std::move(modZip),
	};
	const auto output = request.modZip ? resources::ModZipPath(*request.modZip) : mapsFolder / name;
	if (auto started = exporter.StartMapOverride(std::move(request)); !started)
	{
		return started.GetError();
	}
	return output;
}

std::optional<std::filesystem::path> DefaultPacksFolder()
{
	auto maps = DefaultMapsFolder();
	if (!maps)
	{
		return std::nullopt;
	}
	return maps->parent_path() / "packs";
}

std::vector<resources::ModZipPack> ListPackFolders(const std::filesystem::path& packsFolder)
{
	std::vector<resources::ModZipPack> packs;
	std::error_code error;
	for (const auto& entry : std::filesystem::directory_iterator(packsFolder, error))
	{
		const auto name = entry.path().filename().u8string();
		const std::string text(name.begin(), name.end());
		if (entry.is_directory(error) && modzip::IsValidFolderName(text) &&
		    std::filesystem::is_regular_file(entry.path() / "pack.json", error))
		{
			packs.push_back({.name = text, .folder = entry.path()});
		}
	}
	std::ranges::sort(packs, {}, &resources::ModZipPack::name);
	return packs;
}

std::string DescribeGameDataCopy(const resources::GameDataExportStatus& status)
{
	using State = resources::GameDataExportState;
	switch (status.state)
	{
	case State::Idle:
		return {};
	case State::Running:
		return std::format("Writing {}: {:.0f} % ({:.0f} s)", status.output.filename().generic_string(),
		                   status.progress * 100.0, status.seconds);
	case State::Done:
		return std::format("Done: {} ({})", status.output.generic_string(), status.message);
	case State::Failed:
		return std::format("Failed: {} ({})", status.output.generic_string(), status.message);
	}
	return {};
}

} // namespace moa::editor
