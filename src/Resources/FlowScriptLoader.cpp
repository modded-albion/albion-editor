/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include <utility>

#include "Loaders.h"

namespace moa::resources
{

namespace
{
/// The folders of the flow scripts in the paths of the `ResourceManager`. The game runs the scripts of the first
/// folder; the others are older or test forms that the game data also has.
constexpr std::array<std::string_view, 4> k_FlowFolders {"flows/", "pdmflows/", "devflows/", "deprecatedflows/"};

[[nodiscard]] size_t FolderRank(std::string_view path)
{
	for (size_t i = 0; i < k_FlowFolders.size(); ++i)
	{
		if (path.starts_with(k_FlowFolders[i]))
		{
			return i;
		}
	}
	return k_FlowFolders.size();
}

/// Read a TextAsset of `resources.assets` by its path id.
[[nodiscard]] Result<unityfs::TextAsset> ReadTextAssetAt(GameData& gameData, int64_t pathId)
{
	auto location = gameData.assets->Resolve(k_ResourcesFile, unityfs::PPtr {.fileId = 0, .pathId = pathId});
	if (!location)
	{
		return location.GetError();
	}
	if (location->object->classId != static_cast<int32_t>(unityfs::ClassId::TextAsset))
	{
		return MakeError("the object {} is not a TextAsset", pathId);
	}
	auto data = gameData.assets->Read(*location);
	if (!data)
	{
		return data.GetError();
	}
	return unityfs::ReadTextAsset(*data);
}
} // namespace

FlowScriptIndexLoader::result_type FlowScriptIndexLoader::operator()(GameData& gameData) const
{
	auto& assets = *gameData.assets;
	auto managers = assets.File(k_GlobalManagersFile);
	const auto* node = assets.GetBundle().FindNode(k_GlobalManagersFile);
	if (!managers || node == nullptr)
	{
		spdlog::error("the game data has no '{}', so the flow scripts are not found", k_GlobalManagersFile);
		return nullptr;
	}
	auto index = std::make_shared<FlowScriptIndex>();
	for (const auto& object : (*managers)->GetObjects())
	{
		if (object.classId != static_cast<int32_t>(unityfs::ClassId::ResourceManager))
		{
			continue;
		}
		auto data = (*managers)->ReadObject(assets.GetBundle(), *node, object);
		auto entries =
		    data ? unityfs::ReadResourceContainer(*data) : Result<std::vector<unityfs::ResourceEntry>>(data.GetError());
		if (!entries)
		{
			spdlog::error("the ResourceManager does not read: {}", entries.GetError().message);
			return nullptr;
		}
		for (const auto& entry : *entries)
		{
			if (FolderRank(entry.path) == k_FlowFolders.size())
			{
				continue;
			}
			auto location = assets.Resolve(k_GlobalManagersFile, entry.object);
			if (!location || location->node->path != k_ResourcesFile ||
			    location->object->classId != static_cast<int32_t>(unityfs::ClassId::TextAsset))
			{
				continue;
			}
			auto text = ReadTextAssetAt(gameData, location->object->pathId);
			if (!text)
			{
				spdlog::warn("the flow script '{}' does not read: {}", entry.path, text.GetError().message);
				continue;
			}
			index->push_back({.path = entry.path, .name = std::move(text->name), .pathId = location->object->pathId});
		}
	}
	std::ranges::sort(*index, [](const FlowScriptEntry& a, const FlowScriptEntry& b) {
		return std::pair(FolderRank(a.path), a.path) < std::pair(FolderRank(b.path), b.path);
	});
	return index;
}

FlowScriptLoader::result_type FlowScriptLoader::operator()(GameData& gameData, const FlowScriptEntry& entry) const
{
	auto text = ReadTextAssetAt(gameData, entry.pathId);
	if (!text)
	{
		spdlog::error("the flow script '{}' does not read: {}", entry.path, text.GetError().message);
		return nullptr;
	}
	if (text->name != entry.name)
	{
		spdlog::error("the flow script '{}' is the TextAsset '{}', not '{}'", entry.path, text->name, entry.name);
		return nullptr;
	}
	return std::make_shared<FlowScript>(FlowScript {
	    .entry = entry,
	    .text = std::string(reinterpret_cast<const char*>(text->bytes.data()), text->bytes.size()),
	});
}

ScriptFunctionsLoader::result_type ScriptFunctionsLoader::operator()(std::string_view json) const
{
	auto table = maparser::ParseFunctionTable(json);
	if (!table)
	{
		spdlog::error("the table of script functions does not read: {}", table.GetError().message);
		return nullptr;
	}
	return std::make_shared<maparser::FunctionTable>(std::move(*table));
}

} // namespace moa::resources
