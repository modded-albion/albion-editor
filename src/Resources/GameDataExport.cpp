/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#define LOCATOR_IMPLEMENTATIONS

#include "GameDataExport.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <format>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include <moa/common/ExportPath.h>
#include <moa/mapoverride/MapOverride.h>
#include <spdlog/spdlog.h>

#if !defined(__EMSCRIPTEN__)
#include <moa/terrain/LandMaps.h>
#include <moa/terrain/SceneTrees.h>
#include <moa/terrain/TerrainData.h>
#include <moa/terrain/TerrainWrite.h>
#include <moa/unityfs/Bundle.h>
#include <moa/unityfs/ByteSource.h>
#include <moa/unityfs/Objects.h>
#include <moa/unityfs/SerializedFile.h>
#include <moa/unityfs/SerializedFileWriter.h>
#include <moa/unityfs/TextAssetPatch.h>
#include <moa/unitymesh/UnityTexture.h>

#include "GameDataChanges.h"
#endif

namespace moa::resources
{

#if !defined(__EMSCRIPTEN__)
namespace
{
using namespace changes;

[[nodiscard]] std::vector<std::byte> ToBytes(const std::string& text)
{
	const auto bytes = std::as_bytes(std::span(text));
	return {bytes.begin(), bytes.end()};
}

/// Make the new content of the serialized file node with the changed TextAssets and the other changed objects.
[[nodiscard]] Result<unityfs::NodeChange> MakeTextAssetChange(unityfs::Bundle& bundle,
                                                              std::span<const unityfs::TextAssetUpdate> updates,
                                                              std::span<const unityfs::ObjectReplacement> others)
{
	const auto* node = bundle.FindNode(k_TextAssetNode);
	if (node == nullptr)
	{
		return MakeError("the bundle has no node '{}'", k_TextAssetNode);
	}
	auto file = unityfs::SerializedFile::Open(bundle, *node);
	if (!file)
	{
		return file.GetError();
	}
	auto replacements = unityfs::MakeTextAssetReplacements(bundle, *node, *file, updates, nullptr);
	if (!replacements)
	{
		return replacements.GetError();
	}
	replacements->insert(replacements->end(), others.begin(), others.end());
	auto content = unityfs::RewriteSerializedFile(bundle, *node, *file, *replacements);
	if (!content)
	{
		return content.GetError();
	}
	return unityfs::NodeChange {.path = node->path, .content = std::move(*content)};
}

/// Make the new content of the serialized file node of the TerrainData, with the new heights.
[[nodiscard]] Result<unityfs::NodeChange> MakeLandNodeChange(unityfs::Bundle& bundle, const LandUpdate& land,
                                                             std::vector<std::byte> object)
{
	const auto* node = bundle.FindNode(land.node);
	if (node == nullptr)
	{
		return MakeError("the bundle has no node '{}'", land.node);
	}
	auto file = unityfs::SerializedFile::Open(bundle, *node);
	if (!file)
	{
		return file.GetError();
	}
	const std::vector<unityfs::ObjectReplacement> replacements {{.pathId = land.pathId, .data = std::move(object)}};
	auto content = unityfs::RewriteSerializedFile(bundle, *node, *file, replacements);
	if (!content)
	{
		return content.GetError();
	}
	return unityfs::NodeChange {.path = node->path, .content = std::move(*content)};
}

/// Make the new content of the scene node, with each TreeHolder on changed land moved up or down by the change of
/// the land under it. Return no value when no tree moves.
[[nodiscard]] Result<std::optional<unityfs::NodeChange>> MakeSceneTreeChange(unityfs::Bundle& bundle, const LandUpdate& update,
                                                                             const terrain::LandSamples& land)
{
	auto trees = MakeSceneTreeMoves(bundle, update, land);
	if (!trees)
	{
		return trees.GetError();
	}
	if (trees->moves.moves.empty())
	{
		return std::optional<unityfs::NodeChange> {};
	}
	std::vector<unityfs::ObjectReplacement> replacements;
	for (const auto& move : trees->moves.moves)
	{
		const auto [start, size] = trees->objects.at(move.pathId);
		const auto data = std::span<const std::byte>(trees->nodeBytes).subspan(trees->file->GetDataOffset() + start, size);
		auto written = terrain::SetTransformHeight(data, move.after);
		if (!written)
		{
			return written.GetError();
		}
		replacements.push_back({.pathId = move.pathId, .data = std::move(*written)});
	}
	auto content = unityfs::RewriteSerializedFile(bundle, *trees->node, *trees->file, replacements);
	if (!content)
	{
		return content.GetError();
	}
	return std::optional<unityfs::NodeChange> {unityfs::NodeChange {.path = trees->node->path, .content = std::move(*content)}};
}

/// The changes of the maps that the game made from the land: the coast map and the camera floor.
struct DerivedMaps
{
	std::vector<unityfs::TextAssetUpdate> texts;
	std::vector<unityfs::ObjectReplacement> objects;
};

/// Make the changes of the coast map and the camera floor. A map that the export cannot change keeps its bytes,
/// because the game works without the change.
[[nodiscard]] DerivedMaps MakeDerivedMaps(unityfs::Bundle& bundle, const terrain::LandSamples& land)
{
	DerivedMaps maps;
	const auto* node = bundle.FindNode(k_TextAssetNode);
	if (node == nullptr)
	{
		return maps;
	}
	auto file = unityfs::SerializedFile::Open(bundle, *node);
	if (!file)
	{
		spdlog::warn("the coast map and the camera floor do not change: {}", file.GetError().message);
		return maps;
	}
	if (auto coast = MakeCoastMapChange(bundle, *node, *file, land); !coast)
	{
		spdlog::warn("the coast map does not change: {}", coast.GetError().message);
	}
	else if (*coast)
	{
		maps.texts.push_back({.name = k_CoastMapName, .bytes = std::move((*coast)->after), .pathId = (*coast)->pathId});
	}
	if (auto floor = MakeCameraFloorChange(bundle, *node, *file, land); !floor)
	{
		spdlog::warn("the camera floor does not change: {}", floor.GetError().message);
	}
	else if (*floor)
	{
		maps.objects.push_back({.pathId = (*floor)->pathId, .data = std::move((*floor)->object)});
	}
	return maps;
}
} // namespace
#endif

std::filesystem::path ModZipPath(const ModZipRequest& request)
{
	return request.outputFolder / (request.info.id + ".zip");
}

std::filesystem::path NewGameDataExportPath()
{
	const std::filesystem::path folder(k_GameDataExportFolder);
	const auto now = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
	auto path = folder / std::format("data-{:%Y%m%d-%H%M%S}.unity3d", now);
	std::error_code error;
	for (int copy = 2; std::filesystem::exists(path, error); ++copy)
	{
		path = folder / std::format("data-{:%Y%m%d-%H%M%S}-{}.unity3d", now, copy);
	}
	return path;
}

GameDataExport::~GameDataExport()
{
	if (_thread.joinable())
	{
		_thread.join();
	}
}

Result<void> GameDataExport::Start(GameDataExportRequest request)
{
#if defined(__EMSCRIPTEN__)
	static_cast<void>(request);
	return MakeError("the browser cannot write a copy of the 7 GB game data; use the desktop editor");
#else
	const std::scoped_lock lock(_mutex);
	if (_status.state == GameDataExportState::Running)
	{
		return MakeError("a copy of the game data is being written; wait until it is done");
	}
	const std::array<std::filesystem::path, 1> inputs {request.dataFile};
	if (auto check = CheckExportTarget(request.output, k_GameDataExportFolder, inputs); !check)
	{
		return check.GetError();
	}
	Begin(request.output, "writing the copy");
	_thread = std::thread([this, request = std::move(request)]() mutable { Run(std::move(request)); });
	return {};
#endif
}

void GameDataExport::Begin(std::filesystem::path output, std::string message)
{
	if (_thread.joinable())
	{
		_thread.join(); // The last job is done; its thread has returned or returns now.
	}
	_status = {.state = GameDataExportState::Running,
	           .progress = 0.0,
	           .seconds = 0.0,
	           .output = std::move(output),
	           .message = std::move(message)};
	_progress = 0.0;
	_started = std::chrono::steady_clock::now();
}

Result<void> GameDataExport::StartMapOverride(MapOverrideRequest request)
{
#if defined(__EMSCRIPTEN__)
	static_cast<void>(request);
	return MakeError("the browser cannot write a map override; use the desktop editor");
#else
	const std::scoped_lock lock(_mutex);
	if (_status.state == GameDataExportState::Running)
	{
		return MakeError("a copy of the game data or a map override is being written; wait until it is done");
	}
	if (!mapoverride::IsValidMapName(request.name))
	{
		return MakeError("'{}' is not a name for a map override: use 1 to {} letters, digits, '-', '_' and '.'", request.name,
		                 mapoverride::k_MaxNameLength);
	}
	if (request.modZip)
	{
		if (!modzip::IsValidModId(request.modZip->info.id))
		{
			return MakeError("'{}' is not a mod id: use 1 to {} of a-z, 0-9, '-' and '_'", request.modZip->info.id,
			                 modzip::k_MaxModIdLength);
		}
		if (!modzip::IsValidModVersion(request.modZip->info.version))
		{
			return MakeError("'{}' is not a mod version: use 1 to 4 numbers with '.' between them, for example 1.2.0",
			                 request.modZip->info.version);
		}
		const auto output = ModZipPath(*request.modZip);
		if (PathIsInGameFolder(output))
		{
			return MakeError("{} is in a game folder; put a mod zip into the game with install.py", output.string());
		}
		Begin(output, "writing the mod zip");
	}
	else
	{
		if (PathIsInGameFolder(request.mapsFolder))
		{
			return MakeError("{} is in a game folder; the tools never write there", request.mapsFolder.string());
		}
		Begin(request.mapsFolder / request.name, "writing the map override");
	}
	_thread = std::thread([this, request = std::move(request)]() mutable { RunMapOverride(std::move(request)); });
	return {};
#endif
}

GameDataExportStatus GameDataExport::GetStatus() const
{
	const std::scoped_lock lock(_mutex);
	auto status = _status;
	if (status.state == GameDataExportState::Running)
	{
		status.progress = _progress;
		status.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - _started).count();
	}
	return status;
}

void GameDataExport::Finish(GameDataExportState state, std::string message)
{
	const std::scoped_lock lock(_mutex);
	_status.state = state;
	_status.progress = state == GameDataExportState::Done ? 1.0 : _progress.load();
	_status.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - _started).count();
	_status.message = std::move(message);
}

void GameDataExport::Run(GameDataExportRequest request)
{
#if defined(__EMSCRIPTEN__)
	static_cast<void>(request);
#else
	// This thread opens its own view of the game data, so the editor and the model loader can read at the same time.
	auto source = unityfs::OpenFileSource(request.dataFile);
	auto bundle = source ? unityfs::Bundle::Open(std::move(*source)) : Result<unityfs::Bundle>(source.GetError());
	if (!bundle)
	{
		Finish(GameDataExportState::Failed, std::format("the game data does not open: {}", bundle.GetError().message));
		return;
	}
	std::vector<unityfs::TextAssetUpdate> updates {
	    {.name = k_StartMapName, .bytes = ToBytes(request.startMapJson), .pathId = std::nullopt},
	    {.name = k_DistrictsName, .bytes = ToBytes(request.districtsJson), .pathId = std::nullopt},
	};
	if (request.handPowersJson)
	{
		updates.push_back({.name = k_HandPowersName, .bytes = ToBytes(*request.handPowersJson), .pathId = std::nullopt});
	}
	if (request.regionTableJson)
	{
		updates.push_back({.name = k_RegionTableName, .bytes = ToBytes(*request.regionTableJson), .pathId = std::nullopt});
	}
	for (const auto& script : request.scripts)
	{
		updates.push_back({.name = script.name, .bytes = ToBytes(script.text), .pathId = script.pathId});
	}
	std::vector<unityfs::NodeChange> changes;
	// The land comes first: the coast map, the camera floor and the trees of the scene follow the change of the land.
	DerivedMaps derived;
	if (request.land)
	{
		auto land = MakeLandObject(*bundle, *request.land);
		if (!land)
		{
			spdlog::error("the land of the copy failed: {}", land.GetError().message);
			Finish(GameDataExportState::Failed, land.GetError().message);
			return;
		}
		const auto samples = land->Samples(*request.land);
		if (!terrain::ChangedSamples(samples).Empty())
		{
			derived = MakeDerivedMaps(*bundle, samples);
			if (auto trees = MakeSceneTreeChange(*bundle, *request.land, samples); !trees)
			{
				spdlog::warn("the TreeHolder transforms do not change: {}", trees.GetError().message);
			}
			else if (*trees)
			{
				changes.push_back(std::move(**trees));
			}
		}
		auto landChange = MakeLandNodeChange(*bundle, *request.land, std::move(land->after));
		if (!landChange)
		{
			spdlog::error("the land of the copy failed: {}", landChange.GetError().message);
			Finish(GameDataExportState::Failed, landChange.GetError().message);
			return;
		}
		changes.push_back(std::move(*landChange));
	}
	updates.insert(updates.end(), std::make_move_iterator(derived.texts.begin()), std::make_move_iterator(derived.texts.end()));
	auto textChange = MakeTextAssetChange(*bundle, updates, derived.objects);
	if (!textChange)
	{
		spdlog::error("the copy of the game data failed: {}", textChange.GetError().message);
		Finish(GameDataExportState::Failed, textChange.GetError().message);
		return;
	}
	changes.push_back(std::move(*textChange));
	unityfs::StreamWriteOptions options {.keepBlockGrid = request.keepBlockGrid};
	options.progress = [this](double done) { _progress = done; };
	auto report = unityfs::WriteChangedBundle(*bundle, changes, request.output, options);
	if (!report)
	{
		spdlog::error("the copy of the game data failed: {}", report.GetError().message);
		Finish(GameDataExportState::Failed, report.GetError().message);
		return;
	}
	const auto message = std::format("wrote {} ({:.2f} GB) in {:.1f} s", request.output.filename().string(),
	                                 static_cast<double>(report->bytesWritten) / 1.0e9, report->seconds);
	spdlog::info("{}; {} blocks copied, {} blocks encoded", message, report->blocksCopied, report->blocksEncoded);
	Finish(GameDataExportState::Done, message);
#endif
}

} // namespace moa::resources
