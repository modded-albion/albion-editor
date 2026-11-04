/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#define LOCATOR_IMPLEMENTATIONS

#include <algorithm>
#include <chrono>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <moa/common/ExportPath.h>
#include <moa/mapoverride/MapOverride.h>
#include <moa/modzip/Zip.h>
#include <spdlog/spdlog.h>

#include "GameDataExport.h"

#if !defined(__EMSCRIPTEN__)
#include <moa/unityfs/ByteSource.h>
#include <moa/unityfs/Objects.h>

#include "GameDataChanges.h"
#endif

namespace moa::resources
{

#if !defined(__EMSCRIPTEN__)
namespace
{
using namespace changes;

/// The program name in the manifest.
constexpr auto k_ToolName = "moa_editor";

/// Read the build guid of the game data from `boot.config`, next to the data file.
[[nodiscard]] Result<std::string> ReadBuildGuid(const std::filesystem::path& dataFile)
{
	const auto path = dataFile.parent_path() / "boot.config";
	std::ifstream stream(path, std::ios::binary);
	if (!stream)
	{
		return MakeError("{} does not open; the override needs the build guid of the game data", path.string());
	}
	const std::string text((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
	auto guid = mapoverride::ReadBootConfigBuildGuid(text);
	if (!guid)
	{
		return MakeError("{} has no build-guid", path.string());
	}
	return std::move(*guid);
}

[[nodiscard]] std::string ToText(std::span<const std::byte> bytes)
{
	return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}

/// The resource paths of an object, or an error if the game cannot load it by a path.
[[nodiscard]] Result<std::vector<std::string>> PathsOf(const std::map<int64_t, std::vector<std::string>>& paths, int64_t pathId,
                                                       std::string_view name)
{
	const auto found = paths.find(pathId);
	if (found == paths.end() || found->second.empty())
	{
		return MakeError("the game cannot load '{}' (path id {}) by a resource path", name, pathId);
	}
	return found->second;
}

/// Read the original text of a TextAsset, by its unique name or by its path id.
[[nodiscard]] Result<NamedObject> ReadTextObject(unityfs::Bundle& bundle, const unityfs::Node& node,
                                                 const unityfs::SerializedFile& file, std::string_view name,
                                                 std::optional<int64_t> pathId)
{
	if (!pathId)
	{
		return ReadNamedObject(bundle, node, file, unityfs::ClassId::TextAsset, name);
	}
	const auto objects = file.GetObjects();
	const auto object = std::ranges::find(objects, *pathId, &unityfs::ObjectInfo::pathId);
	if (object == objects.end() || object->classId != static_cast<int32_t>(unityfs::ClassId::TextAsset))
	{
		return MakeError("'{}' has no TextAsset with the path id {}", node.path, *pathId);
	}
	auto data = file.ReadObject(bundle, node, *object);
	if (!data)
	{
		return data.GetError();
	}
	return NamedObject {.pathId = *pathId, .data = std::move(*data)};
}

/// Make the change of one TextAsset: its original text, its new text and its resource paths.
[[nodiscard]] Result<mapoverride::TextChange> MakeTextChange(unityfs::Bundle& bundle, const unityfs::Node& node,
                                                             const unityfs::SerializedFile& file,
                                                             const std::map<int64_t, std::vector<std::string>>& paths,
                                                             std::string_view name, std::optional<int64_t> pathId,
                                                             std::string text)
{
	auto object = ReadTextObject(bundle, node, file, name, pathId);
	if (!object)
	{
		return object.GetError();
	}
	auto asset = unityfs::ReadTextAsset(object->data);
	if (!asset)
	{
		return asset.GetError();
	}
	if (asset->name != name)
	{
		return MakeError("the TextAsset {} is '{}', not '{}'", object->pathId, asset->name, name);
	}
	auto resourcePaths = PathsOf(paths, object->pathId, name);
	if (!resourcePaths)
	{
		return resourcePaths.GetError();
	}
	return mapoverride::TextChange {.name = std::string(name),
	                                .paths = std::move(*resourcePaths),
	                                .original = ToText(asset->bytes),
	                                .text = std::move(text)};
}

/// Add the changes of the land to the content: the changed rectangle of heights, the coast map, the camera floor, the
/// TreeHolder objects and the trees of the land data.
[[nodiscard]] Result<void> AddLandChanges(unityfs::Bundle& bundle, const unityfs::Node& node,
                                          const unityfs::SerializedFile& file,
                                          const std::map<int64_t, std::vector<std::string>>& paths, const LandUpdate& update,
                                          mapoverride::MapOverrideContent& content)
{
	auto land = MakeLandObject(bundle, update);
	if (!land)
	{
		return land.GetError();
	}
	const auto samples = land->Samples(update);
	const auto changed = terrain::ChangedSamples(samples);
	if (changed.Empty())
	{
		return {};
	}
	mapoverride::HeightsChange heights {
	    .resolution = samples.resolution,
	    .rect = {.column = changed.column, .row = changed.row, .width = changed.width, .height = changed.height}};
	for (int32_t row = changed.row; row < changed.EndRow(); ++row)
	{
		const auto start =
		    static_cast<size_t>(row) * static_cast<size_t>(samples.resolution) + static_cast<size_t>(changed.column);
		heights.before.insert(heights.before.end(), samples.before.begin() + static_cast<std::ptrdiff_t>(start),
		                      samples.before.begin() + static_cast<std::ptrdiff_t>(start + static_cast<size_t>(changed.width)));
		heights.after.insert(heights.after.end(), samples.after.begin() + static_cast<std::ptrdiff_t>(start),
		                     samples.after.begin() + static_cast<std::ptrdiff_t>(start + static_cast<size_t>(changed.width)));
	}
	content.heights = std::move(heights);

	// A map that the export cannot change stays as it is, because the game works without the change.
	if (auto coast = MakeCoastMapChange(bundle, node, file, samples); !coast)
	{
		spdlog::warn("the coast map does not change: {}", coast.GetError().message);
	}
	else if (*coast)
	{
		auto coastPaths = PathsOf(paths, (*coast)->pathId, k_CoastMapName);
		if (!coastPaths)
		{
			return coastPaths.GetError();
		}
		content.coastMap = mapoverride::BytesChange {.name = k_CoastMapName,
		                                             .paths = std::move(*coastPaths),
		                                             .original = std::move((*coast)->before),
		                                             .changed = std::move((*coast)->after)};
	}
	if (auto floor = MakeCameraFloorChange(bundle, node, file, samples); !floor)
	{
		spdlog::warn("the camera floor does not change: {}", floor.GetError().message);
	}
	else if (*floor)
	{
		auto floorPaths = PathsOf(paths, (*floor)->pathId, k_CameraFloorName);
		if (!floorPaths)
		{
			return floorPaths.GetError();
		}
		content.cameraFloor = mapoverride::BytesChange {.name = k_CameraFloorName,
		                                                .paths = std::move(*floorPaths),
		                                                .original = std::move((*floor)->imageBefore),
		                                                .changed = std::move((*floor)->imageAfter)};
	}
	if (auto trees = MakeSceneTreeMoves(bundle, update, samples); !trees)
	{
		spdlog::warn("the TreeHolder objects do not change: {}", trees.GetError().message);
	}
	else
	{
		for (const auto& move : trees->moves.moves)
		{
			content.holders.push_back({.name = trees->names.at(move.pathId), .before = move.before, .after = move.after});
		}
		// The game finds a TreeHolder by its name, so two objects with one name cannot move.
		std::ranges::sort(content.holders, {}, &mapoverride::HolderMove::name);
		if (std::ranges::adjacent_find(content.holders, {}, &mapoverride::HolderMove::name) != content.holders.end())
		{
			return MakeError("two TreeHolder objects on the changed land have one name");
		}
	}
	auto after = terrain::ReadTerrainData(land->after);
	if (!after)
	{
		return after.GetError();
	}
	const auto& before = land->terrain.trees;
	if (after->trees.size() != before.size())
	{
		return MakeError("the new land has {} trees, not {}", after->trees.size(), before.size());
	}
	for (size_t index = 0; index < before.size(); ++index)
	{
		if (after->trees[index].position[1] != before[index].position[1])
		{
			content.terrainTrees.push_back({.index = static_cast<uint32_t>(index),
			                                .before = before[index].position[1],
			                                .after = after->trees[index].position[1]});
		}
	}
	return {};
}

/// The largest file of a pack that goes into a mod zip, and the largest size of all the files of the zip. The research
/// mod refuses a zip above the limits of `ZipLimits`.
constexpr uintmax_t k_MaxZipFileBytes = modzip::ZipLimits {}.maxEntryBytes;
constexpr uintmax_t k_MaxZipTotalBytes = modzip::ZipLimits {}.maxTotalBytes;

[[nodiscard]] std::vector<std::byte> TextBytes(std::string_view text)
{
	const auto bytes = std::as_bytes(std::span(text.data(), text.size()));
	return {bytes.begin(), bytes.end()};
}

/// Add the files of a pack folder to the files of a zip, as `packs/<name>/<path>`.
[[nodiscard]] Result<void> AddPackFiles(const ModZipPack& pack, std::vector<modzip::ZipFile>& files, uintmax_t& total)
{
	if (!modzip::IsValidFolderName(pack.name))
	{
		return MakeError("'{}' is not a name of a pack folder", pack.name);
	}
	std::error_code error;
	if (!std::filesystem::is_regular_file(pack.folder / "pack.json", error))
	{
		return MakeError("the pack folder {} has no pack.json", pack.folder.string());
	}
	std::vector<std::filesystem::path> paths;
	for (auto it = std::filesystem::recursive_directory_iterator(pack.folder, error);
	     !error && it != std::filesystem::recursive_directory_iterator(); it.increment(error))
	{
		if (it->is_symlink(error))
		{
			return MakeError("{} is a link; a mod zip has only plain files", it->path().string());
		}
		if (it->is_regular_file(error))
		{
			paths.push_back(it->path());
		}
	}
	if (error)
	{
		return MakeError("the pack folder {} cannot be read: {}", pack.folder.string(), error.message());
	}
	std::ranges::sort(paths);
	for (const auto& path : paths)
	{
		const auto relative = std::filesystem::relative(path, pack.folder, error).generic_u8string();
		const auto name =
		    std::format("{}/{}/{}", modzip::k_PacksFolder, pack.name, std::string(relative.begin(), relative.end()));
		const auto size = std::filesystem::file_size(path, error);
		if (error || size > k_MaxZipFileBytes)
		{
			return MakeError("{} cannot go into the zip: it has more than {} bytes or cannot be read", path.string(),
			                 k_MaxZipFileBytes);
		}
		total += size;
		if (total > k_MaxZipTotalBytes)
		{
			return MakeError("the files of the mod have more than {} bytes", k_MaxZipTotalBytes);
		}
		std::vector<std::byte> bytes(static_cast<size_t>(size));
		std::ifstream stream(path, std::ios::binary);
		if (!stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())))
		{
			return MakeError("{} cannot be read", path.string());
		}
		files.push_back({.name = name, .bytes = std::move(bytes)});
	}
	return {};
}

/// Write the override files and the packs into a mod zip. Return the message for the status.
[[nodiscard]] Result<std::string> WriteModZip(const ModZipRequest& request, std::span<const mapoverride::OverrideFile> map,
                                              const std::string& buildGuid, const std::string& made)
{
	auto info = request.info;
	info.buildGuids = {buildGuid};
	info.map = request.includeMap;
	info.packs.clear();
	for (const auto& pack : request.packs)
	{
		info.packs.push_back(pack.name);
	}
#if defined(MOA_CUSTOM_CONTENT)
	std::vector<CustomPackFile> customFiles;
	if (request.customPack)
	{
		if (std::ranges::find(info.packs, k_CustomPackFolder) != info.packs.end())
		{
			return MakeError("a pack folder has the name '{}' of the pack of the custom items", k_CustomPackFolder);
		}
		auto baked = BakeCustomPack(*request.customPack);
		if (!baked)
		{
			return MakeError("the custom items: {}", baked.GetError().message);
		}
		customFiles = std::move(*baked);
		info.packs.emplace_back(k_CustomPackFolder);
	}
#endif
	std::ranges::sort(info.packs);
	info.tool = k_ToolName;
	info.made = made;
	const auto text = modzip::ModInfoJson(info);
	if (auto checked = modzip::ParseModInfo(text); !checked)
	{
		return MakeError("mod.json is not correct: {}", checked.GetError().message);
	}
	std::vector<modzip::ZipFile> files {{.name = std::string(modzip::k_ModFile), .bytes = TextBytes(text)}};
	if (request.includeMap)
	{
		for (const auto& file : map)
		{
			files.push_back({.name = std::format("{}/{}", modzip::k_MapFolder, file.path), .bytes = file.bytes});
		}
	}
	uintmax_t total = 0;
	for (const auto& pack : request.packs)
	{
		if (auto added = AddPackFiles(pack, files, total); !added)
		{
			return added.GetError();
		}
	}
#if defined(MOA_CUSTOM_CONTENT)
	for (auto& file : customFiles)
	{
		total += file.bytes.size();
		files.push_back({.name = std::format("{}/{}/{}", modzip::k_PacksFolder, k_CustomPackFolder, file.path),
		                 .bytes = std::move(file.bytes)});
	}
	if (total > k_MaxZipTotalBytes)
	{
		return MakeError("the files of the mod have more than {} bytes", k_MaxZipTotalBytes);
	}
#endif
	std::vector<modzip::ZipEntry> entries;
	for (const auto& file : files)
	{
		entries.push_back({.name = file.name, .size = file.bytes.size(), .compressedSize = file.bytes.size()});
	}
	if (auto contents = modzip::CheckModContents(info, entries); !contents)
	{
		return contents.GetError();
	}
	auto zip = modzip::WriteZip(files);
	if (!zip)
	{
		return zip.GetError();
	}
	const auto output = ModZipPath(request);
	if (PathIsInGameFolder(output))
	{
		return MakeError("{} is in a game folder; put a mod zip into the game with install.py", output.string());
	}
	std::error_code error;
	std::filesystem::create_directories(request.outputFolder, error);
	auto temporary = output;
	temporary += ".part";
	{
		std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
		if (!stream.write(reinterpret_cast<const char*>(zip->data()), static_cast<std::streamsize>(zip->size())))
		{
			return MakeError("{} cannot be written", temporary.string());
		}
	}
	std::filesystem::rename(temporary, output, error);
	if (error)
	{
		std::filesystem::remove(temporary, error);
		return MakeError("{} cannot be written: {}", output.string(), error.message());
	}
	return std::format("wrote the mod {} {} with {} files ({} bytes) for the build {}", info.id, info.version, files.size(),
	                   zip->size(), buildGuid);
}
} // namespace
#endif

void GameDataExport::RunMapOverride(MapOverrideRequest request)
{
#if defined(__EMSCRIPTEN__)
	static_cast<void>(request);
#else
	const auto fail = [this](const Error& error) {
		spdlog::error("the map override failed: {}", error.message);
		Finish(GameDataExportState::Failed, error.message);
	};
	auto source = unityfs::OpenFileSource(request.dataFile);
	auto bundle = source ? unityfs::Bundle::Open(std::move(*source)) : Result<unityfs::Bundle>(source.GetError());
	if (!bundle)
	{
		return fail(MakeError("the game data does not open: {}", bundle.GetError().message));
	}
	auto guid = ReadBuildGuid(request.dataFile);
	if (!guid)
	{
		return fail(guid.GetError());
	}
	const auto now = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
	mapoverride::MapOverrideContent content {
	    .buildGuid = std::move(*guid), .tool = k_ToolName, .made = std::format("{:%Y-%m-%dT%H:%M:%SZ}", now)};
	auto paths = ResourcePaths(*bundle);
	if (!paths)
	{
		return fail(paths.GetError());
	}
	_progress = 0.1;
	const auto* node = bundle->FindNode(k_TextAssetNode);
	if (node == nullptr)
	{
		return fail(MakeError("the bundle has no node '{}'", k_TextAssetNode));
	}
	auto file = unityfs::SerializedFile::Open(*bundle, *node);
	if (!file)
	{
		return fail(file.GetError());
	}
	struct Text
	{
		std::string name;
		std::optional<int64_t> pathId;
		std::string text;
	};
	std::vector<Text> texts {{k_StartMapName, std::nullopt, std::move(request.startMapJson)},
	                         {k_DistrictsName, std::nullopt, std::move(request.districtsJson)}};
	if (request.handPowersJson)
	{
		texts.push_back({k_HandPowersName, std::nullopt, std::move(*request.handPowersJson)});
	}
	if (request.regionTableJson)
	{
		texts.push_back({k_RegionTableName, std::nullopt, std::move(*request.regionTableJson)});
	}
	for (auto& script : request.scripts)
	{
		texts.push_back({script.name, script.pathId, std::move(script.text)});
	}
	for (auto& text : texts)
	{
		auto change = MakeTextChange(*bundle, *node, *file, *paths, text.name, text.pathId, std::move(text.text));
		if (!change)
		{
			return fail(change.GetError());
		}
		content.texts.push_back(std::move(*change));
	}
	_progress = 0.3;
	if (request.land)
	{
		if (auto land = AddLandChanges(*bundle, *node, *file, *paths, *request.land, content); !land)
		{
			return fail(land.GetError());
		}
	}
	_progress = 0.8;
	auto files = mapoverride::BuildMapOverride(content);
	if (!files)
	{
		return fail(files.GetError());
	}
	if (request.modZip)
	{
		auto zip = WriteModZip(*request.modZip, *files, content.buildGuid, content.made);
		if (!zip)
		{
			return fail(zip.GetError());
		}
		spdlog::info("the mod zip {}: {}", ModZipPath(*request.modZip).string(), *zip);
		Finish(GameDataExportState::Done, *zip);
		return;
	}
	auto written = mapoverride::WriteMapOverride(request.mapsFolder, request.name, *files);
	if (!written)
	{
		return fail(written.GetError());
	}
	const auto message = std::format("wrote {} changed items for the build {}", files->size() - 1, content.buildGuid);
	spdlog::info("the map override {}: {}", written->string(), message);
	Finish(GameDataExportState::Done, message);
#endif
}

} // namespace moa::resources
