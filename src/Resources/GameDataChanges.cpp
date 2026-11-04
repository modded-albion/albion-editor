/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#if !defined(__EMSCRIPTEN__)

#include "GameDataChanges.h"

#include <algorithm>
#include <span>

#include <moa/unityfs/AssetSet.h>
#include <moa/unityfs/Objects.h>
#include <moa/unityfs/TextAssetPatch.h>
#include <moa/unitymesh/UnityTexture.h>
#include <spdlog/spdlog.h>

namespace moa::resources::changes
{

Result<NamedObject> ReadNamedObject(unityfs::Bundle& bundle, const unityfs::Node& node, const unityfs::SerializedFile& file,
                                    unityfs::ClassId classId, std::string_view name)
{
	auto found = unityfs::FindNamedObjects(bundle, node, file, classId, name);
	if (!found)
	{
		return found.GetError();
	}
	if (found->size() != 1)
	{
		return MakeError("'{}' has {} objects with the name '{}', not one", node.path, found->size(), name);
	}
	auto data = file.ReadObject(bundle, node, found->front());
	if (!data)
	{
		return data.GetError();
	}
	return NamedObject {.pathId = found->front().pathId, .data = std::move(*data)};
}

Result<LandObject> MakeLandObject(unityfs::Bundle& bundle, const LandUpdate& land)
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
	const auto objects = file->GetObjects();
	const auto object = std::ranges::find(objects, land.pathId, &unityfs::ObjectInfo::pathId);
	if (object == objects.end() || object->classId != static_cast<int32_t>(unityfs::ClassId::TerrainData))
	{
		return MakeError("'{}' has no TerrainData with the path id {}", land.node, land.pathId);
	}
	LandObject result {.node = node};
	result.before.resize(object->byteSize);
	if (auto read = bundle.ReadNode(*node, file->GetDataOffset() + object->byteStart, result.before); !read)
	{
		return read.GetError();
	}
	auto terrainData = terrain::ReadTerrainData(result.before);
	if (!terrainData)
	{
		return terrainData.GetError();
	}
	auto written = terrain::WriteTerrainHeights(result.before, land.heights, &result.report);
	if (!written)
	{
		return written.GetError();
	}
	spdlog::info("the new land has {} changed samples in columns {} to {} and rows {} to {}; {} trees moved",
	             result.report.changedSamples, result.report.changed.column, result.report.changed.EndColumn() - 1,
	             result.report.changed.row, result.report.changed.EndRow() - 1, result.report.movedTrees);
	result.after = std::move(*written);
	result.terrain = std::move(*terrainData);
	return result;
}

Result<std::optional<ObjectBytesChange>> MakeCoastMapChange(unityfs::Bundle& bundle, const unityfs::Node& node,
                                                            const unityfs::SerializedFile& file,
                                                            const terrain::LandSamples& land)
{
	auto object = ReadNamedObject(bundle, node, file, unityfs::ClassId::TextAsset, k_CoastMapName);
	if (!object)
	{
		return object.GetError();
	}
	auto text = unityfs::ReadTextAsset(object->data);
	if (!text)
	{
		return text.GetError();
	}
	std::vector<uint8_t> coast(text->bytes.size());
	std::ranges::transform(text->bytes, coast.begin(), [](std::byte value) { return std::to_integer<uint8_t>(value); });
	auto change = terrain::UpdateCoastMap(coast, land);
	if (!change)
	{
		return change.GetError();
	}
	spdlog::info("the new coast map has {} changed cells", change->changedCells);
	if (change->changedCells == 0)
	{
		return std::optional<ObjectBytesChange> {};
	}
	std::vector<std::byte> bytes(coast.size());
	std::ranges::transform(coast, bytes.begin(), [](uint8_t value) { return static_cast<std::byte>(value); });
	return std::optional<ObjectBytesChange> {ObjectBytesChange {.pathId = object->pathId,
	                                                            .before = std::move(text->bytes),
	                                                            .after = std::move(bytes),
	                                                            .changedCells = change->changedCells}};
}

Result<std::optional<CameraFloorChange>> MakeCameraFloorChange(unityfs::Bundle& bundle, const unityfs::Node& node,
                                                               const unityfs::SerializedFile& file,
                                                               const terrain::LandSamples& land)
{
	auto object = ReadNamedObject(bundle, node, file, unityfs::ClassId::Texture2D, k_CameraFloorName);
	if (!object)
	{
		return object.GetError();
	}
	auto& data = object->data;
	auto texture = unitymesh::ReadTextureAsset(data);
	if (!texture)
	{
		return texture.GetError();
	}
	if (texture->format != static_cast<int32_t>(unitymesh::TextureFormat::DXT1) || texture->width != texture->height ||
	    texture->imageCount != 1 || texture->imageData.size() != texture->completeImageSize ||
	    !texture->streamData.path.empty())
	{
		return MakeError("the camera floor '{}' is not one DXT1 image in its object", k_CameraFloorName);
	}
	// The image data is the last array of the object. The stream data follows it: an offset, a size and an empty path.
	constexpr size_t k_StreamDataSize = 8 + 4 + 4;
	if (data.size() < k_StreamDataSize + texture->imageData.size())
	{
		return MakeError("the camera floor '{}' is too short", k_CameraFloorName);
	}
	const size_t offset = data.size() - k_StreamDataSize - texture->imageData.size();
	auto image = std::span(data).subspan(offset, texture->imageData.size());
	if (!std::ranges::equal(image, texture->imageData))
	{
		return MakeError("the image data of the camera floor '{}' is not at the end of the object", k_CameraFloorName);
	}
	std::vector<std::byte> before(image.begin(), image.end());
	auto change = terrain::UpdateCameraFloor(image, texture->width, texture->mipCount, land);
	if (!change)
	{
		return change.GetError();
	}
	spdlog::info("the new camera floor has {} changed cells", change->changedCells);
	if (change->changedCells == 0)
	{
		return std::optional<CameraFloorChange> {};
	}
	std::vector<std::byte> after(image.begin(), image.end());
	return std::optional<CameraFloorChange> {CameraFloorChange {.pathId = object->pathId,
	                                                            .object = std::move(data),
	                                                            .imageBefore = std::move(before),
	                                                            .imageAfter = std::move(after),
	                                                            .changedCells = change->changedCells}};
}

Result<SceneTreeMoves> MakeSceneTreeMoves(unityfs::Bundle& bundle, const LandUpdate& update, const terrain::LandSamples& land)
{
	SceneTreeMoves result;
	result.node = bundle.FindNode(k_SceneNode);
	if (result.node == nullptr)
	{
		return MakeError("the bundle has no node '{}'", k_SceneNode);
	}
	auto file = unityfs::SerializedFile::Open(bundle, *result.node);
	if (!file)
	{
		return file.GetError();
	}
	auto bytes = bundle.ReadNode(*result.node);
	if (!bytes)
	{
		return bytes.GetError();
	}
	result.nodeBytes = std::move(*bytes);
	result.file.emplace(std::move(*file));
	const auto objectData = [&](const unityfs::ObjectInfo& object) {
		return std::span<const std::byte>(result.nodeBytes)
		    .subspan(result.file->GetDataOffset() + object.byteStart, object.byteSize);
	};
	std::unordered_map<int64_t, std::string> gameObjectNames;
	for (const auto& object : result.file->GetObjects())
	{
		if (object.classId != static_cast<int32_t>(unityfs::ClassId::GameObject))
		{
			continue;
		}
		if (auto gameObject = unityfs::ReadGameObject(objectData(object)); gameObject)
		{
			gameObjectNames.emplace(object.pathId, std::move(gameObject->name));
		}
	}
	std::vector<terrain::SceneTransform> transforms;
	for (const auto& object : result.file->GetObjects())
	{
		if (object.classId != static_cast<int32_t>(unityfs::ClassId::Transform))
		{
			continue;
		}
		auto transform = unityfs::ReadTransform(objectData(object));
		if (!transform)
		{
			continue;
		}
		const auto name = gameObjectNames.find(transform->gameObject.pathId);
		auto text = name != gameObjectNames.end() ? name->second : std::string();
		result.names.emplace(object.pathId, text);
		transforms.push_back({.pathId = object.pathId, .name = std::move(text), .transform = std::move(*transform)});
		result.objects.emplace(object.pathId, std::pair {object.byteStart, object.byteSize});
	}
	const auto landChange = [&](float x, float z) {
		const float column = (x - update.origin[0]) / update.spacing[0];
		const float row = (z - update.origin[1]) / update.spacing[1];
		const auto last = static_cast<float>(land.resolution - 1);
		if (column < 0.0f || row < 0.0f || column > last || row > last)
		{
			return 0.0f;
		}
		return terrain::LandChangeAt(land, column, row);
	};
	result.moves = terrain::MoveTransformsOnLand(transforms, k_TreeHolderPrefix, landChange);
	spdlog::info("{} of {} TreeHolder transforms of the scene stand on changed land; {} have a turned or scaled parent",
	             result.moves.moves.size(), result.moves.matched, result.moves.skipped);
	return result;
}

Result<std::map<int64_t, std::vector<std::string>>> ResourcePaths(unityfs::Bundle& bundle)
{
	unityfs::AssetSet assets(bundle);
	auto managers = assets.File(k_GlobalManagersNode);
	const auto* node = bundle.FindNode(k_GlobalManagersNode);
	if (!managers || node == nullptr)
	{
		return MakeError("the game data has no '{}'", k_GlobalManagersNode);
	}
	std::map<int64_t, std::vector<std::string>> paths;
	for (const auto& object : (*managers)->GetObjects())
	{
		if (object.classId != static_cast<int32_t>(unityfs::ClassId::ResourceManager))
		{
			continue;
		}
		auto data = (*managers)->ReadObject(bundle, *node, object);
		if (!data)
		{
			return data.GetError();
		}
		auto entries = unityfs::ReadResourceContainer(*data);
		if (!entries)
		{
			return entries.GetError();
		}
		for (const auto& entry : *entries)
		{
			auto location = assets.Resolve(k_GlobalManagersNode, entry.object);
			if (location && location->node->path == k_TextAssetNode)
			{
				paths[location->object->pathId].push_back(entry.path);
			}
		}
	}
	return paths;
}

} // namespace moa::resources::changes

#endif
