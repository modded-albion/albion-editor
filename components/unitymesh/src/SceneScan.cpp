/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/unitymesh/SceneScan.h"

#include <cmath>

#include <algorithm>
#include <unordered_map>
#include <unordered_set>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <moa/common/BinaryReader.h>
#include <moa/unityfs/AssetSet.h>
#include <moa/unityfs/Objects.h>

#include "moa/unitymesh/UnityMaterial.h"

namespace moa::unitymesh
{

namespace
{
using unityfs::ClassId;

constexpr size_t k_MaxLodLevels = 8;
constexpr size_t k_MaxLodRenderers = 4096;
constexpr size_t k_MaxDepth = 256;

[[nodiscard]] constexpr int32_t ToInt(ClassId id)
{
	return static_cast<int32_t>(id);
}

[[nodiscard]] glm::mat4 LocalMatrix(const unityfs::Transform& transform)
{
	const glm::quat rotation(transform.rotation[3], transform.rotation[0], transform.rotation[1], transform.rotation[2]);
	return glm::translate(glm::mat4(1.0f), {transform.position[0], transform.position[1], transform.position[2]}) *
	       glm::mat4_cast(rotation) * glm::scale(glm::mat4(1.0f), {transform.scale[0], transform.scale[1], transform.scale[2]});
}

enum class Placement : uint8_t
{
	World,
	OutsideWorld,
	Interface,
	Inactive,
	Unreadable,
};

struct GameObjectInfo
{
	std::string name;
	bool active = false;
	std::vector<unityfs::PPtr> components;
};

struct Placed
{
	Placement placement = Placement::Unreadable;
	glm::mat4 world {1.0f};
};

/// Finds the placement and the world matrix of each Transform of a scene, and keeps the result of each Transform
/// that it saw.
class Hierarchy
{
public:
	Hierarchy(const std::unordered_map<int64_t, GameObjectInfo>& gameObjects,
	          const std::unordered_map<int64_t, unityfs::Transform>& transforms,
	          const std::unordered_set<int64_t>& interfaceTransforms, const SceneScanOptions& options)
	    : _gameObjects(gameObjects)
	    , _transforms(transforms)
	    , _interface(interfaceTransforms)
	    , _worldRoots(options.worldRoots.begin(), options.worldRoots.end())
	    , _excluded(options.excludedNames.begin(), options.excludedNames.end())
	{
	}

	const Placed& Place(int64_t transformId)
	{
		if (const auto found = _placed.find(transformId); found != _placed.end())
		{
			return found->second;
		}
		// Go up to a Transform with a known placement or to the root, then place each Transform on the way down.
		std::vector<int64_t> chain {transformId};
		const Placed* above = nullptr;
		while (chain.size() < k_MaxDepth)
		{
			const auto parent = ParentOf(chain.back());
			if (!parent)
			{
				break;
			}
			if (const auto found = _placed.find(*parent); found != _placed.end())
			{
				above = &found->second;
				break;
			}
			chain.push_back(*parent);
		}
		for (auto it = chain.rbegin(); it != chain.rend(); ++it)
		{
			const auto placed = PlaceUnder(*it, above, it == chain.rbegin() && above == nullptr);
			above = &_placed.insert_or_assign(*it, placed).first->second;
		}
		return *above;
	}

private:
	[[nodiscard]] std::optional<int64_t> ParentOf(int64_t transformId) const
	{
		const auto found = _transforms.find(transformId);
		if (found == _transforms.end() || found->second.parent.IsNull() || found->second.parent.fileId != 0)
		{
			return std::nullopt;
		}
		return found->second.parent.pathId;
	}

	[[nodiscard]] Placed PlaceUnder(int64_t transformId, const Placed* parent, bool isTop) const
	{
		if (_interface.contains(transformId))
		{
			return {.placement = Placement::Interface};
		}
		const auto transform = _transforms.find(transformId);
		if (transform == _transforms.end())
		{
			return {.placement = Placement::Unreadable};
		}
		const auto gameObject = _gameObjects.find(transform->second.gameObject.pathId);
		if (gameObject == _gameObjects.end())
		{
			return {.placement = Placement::Unreadable};
		}
		if (parent != nullptr && parent->placement != Placement::World)
		{
			return {.placement = parent->placement};
		}
		if (isTop)
		{
			if (!transform->second.parent.IsNull())
			{
				return {.placement = Placement::Unreadable}; // The parent is in another file, or too deep.
			}
			if (!_worldRoots.empty() && !_worldRoots.contains(gameObject->second.name))
			{
				return {.placement = Placement::OutsideWorld};
			}
		}
		if (_excluded.contains(gameObject->second.name))
		{
			return {.placement = Placement::OutsideWorld};
		}
		if (!gameObject->second.active)
		{
			return {.placement = Placement::Inactive};
		}
		const auto local = LocalMatrix(transform->second);
		return {.placement = Placement::World, .world = parent != nullptr ? parent->world * local : local};
	}

	const std::unordered_map<int64_t, GameObjectInfo>& _gameObjects;
	const std::unordered_map<int64_t, unityfs::Transform>& _transforms;
	const std::unordered_set<int64_t>& _interface;
	std::unordered_set<std::string> _worldRoots;
	std::unordered_set<std::string> _excluded;
	std::unordered_map<int64_t, Placed> _placed;
};

void Count(SceneScanSkips& skips, Placement placement)
{
	switch (placement)
	{
	case Placement::World:
		break;
	case Placement::OutsideWorld:
		++skips.outsideWorld;
		break;
	case Placement::Interface:
		++skips.interface;
		break;
	case Placement::Inactive:
		++skips.inactive;
		break;
	case Placement::Unreadable:
		++skips.unreadable;
		break;
	}
}

[[nodiscard]] float LargestScale(const glm::mat4& world)
{
	return std::max({glm::length(glm::vec3(world[0])), glm::length(glm::vec3(world[1])), glm::length(glm::vec3(world[2]))});
}

} // namespace

Result<LodGroupAsset> ReadLodGroup(std::span<const std::byte> data)
{
	BinaryReader reader(data);
	LodGroupAsset group;
	group.gameObject = unityfs::ReadPPtr(reader);
	for (auto& value : group.localReferencePoint)
	{
		value = reader.Read<float>();
	}
	group.size = reader.Read<float>();
	group.fadeMode = reader.Read<int32_t>();
	group.animateCrossFading = reader.Read<uint8_t>() != 0;
	group.lastLodBillboard = reader.Read<uint8_t>() != 0;
	reader.Skip(2); // Padding to 4 bytes.
	const auto levelCount = reader.Read<int32_t>();
	if (levelCount < 0 || static_cast<size_t>(levelCount) > k_MaxLodLevels)
	{
		return MakeError("the LODGroup has {} levels", levelCount);
	}
	group.levels.resize(static_cast<size_t>(levelCount));
	for (auto& level : group.levels)
	{
		level.screenRelativeHeight = reader.Read<float>();
		level.fadeTransitionWidth = reader.Read<float>();
		const auto rendererCount = reader.Read<int32_t>();
		if (rendererCount < 0 || static_cast<size_t>(rendererCount) > k_MaxLodRenderers ||
		    reader.Remaining() < static_cast<size_t>(rendererCount) * 12)
		{
			return MakeError("a level of the LODGroup has {} renderers", rendererCount);
		}
		for (int32_t i = 0; i < rendererCount; ++i)
		{
			level.renderers.push_back(unityfs::ReadPPtr(reader));
		}
	}
	group.enabled = reader.Read<uint8_t>() != 0;
	reader.Skip(3 + 4); // Padding to 4 bytes, and one more value.
	if (reader.Failed() || reader.Position() != reader.Size())
	{
		return MakeError("the LODGroup has {} bytes, the reader used {}", reader.Size(), reader.Position());
	}
	return group;
}

float LodRelativeHeight(float worldSize, float distance, float verticalFovRadians)
{
	const float span = 2.0f * std::max(distance, 1e-4f) * std::tan(verticalFovRadians * 0.5f);
	return worldSize / span;
}

std::optional<size_t> ChooseLod(std::span<const float> levelHeights, float relativeHeight)
{
	for (size_t level = 0; level < levelHeights.size(); ++level)
	{
		if (relativeHeight >= levelHeights[level])
		{
			return level;
		}
	}
	return std::nullopt;
}

SceneScan ScanScene(std::span<const SceneObjectData> objects, const SceneScanOptions& options)
{
	std::unordered_map<int64_t, GameObjectInfo> gameObjects;
	std::unordered_map<int64_t, unityfs::Transform> transforms;
	std::unordered_set<int64_t> interfaceTransforms;
	std::unordered_map<int64_t, int64_t> transformOf;  // GameObject to Transform.
	std::unordered_map<int64_t, unityfs::PPtr> meshOf; // GameObject to the mesh of its MeshFilter.
	std::vector<std::pair<int64_t, RendererAsset>> renderers;
	std::vector<LodGroupAsset> lodGroups;
	SceneScan scan;

	for (const auto& object : objects)
	{
		switch (static_cast<ClassId>(object.classId))
		{
		case ClassId::GameObject:
			if (auto read = unityfs::ReadGameObject(object.data); read)
			{
				gameObjects.emplace(object.pathId, GameObjectInfo {.name = std::move(read->name),
				                                                   .active = read->active,
				                                                   .components = std::move(read->components)});
			}
			break;
		case ClassId::Transform:
			if (auto read = unityfs::ReadTransform(object.data); read)
			{
				transformOf.emplace(read->gameObject.pathId, object.pathId);
				transforms.emplace(object.pathId, std::move(*read));
			}
			break;
		case ClassId::RectTransform:
		{
			// The interface is not part of the world. Only the GameObject of a RectTransform is necessary.
			BinaryReader reader(object.data);
			if (reader.Remaining() >= 12)
			{
				transformOf.emplace(unityfs::ReadPPtr(reader).pathId, object.pathId);
			}
			interfaceTransforms.insert(object.pathId);
			break;
		}
		case ClassId::MeshFilter:
			if (auto read = ReadMeshFilter(object.data); read)
			{
				meshOf.emplace(read->gameObject.pathId, read->mesh);
			}
			break;
		case ClassId::MeshRenderer:
		case ClassId::SkinnedMeshRenderer:
			if (auto read = ReadRenderer(object.classId, object.data); read)
			{
				renderers.emplace_back(object.pathId, std::move(*read));
			}
			else
			{
				++scan.skipped.unreadable;
			}
			break;
		case ClassId::LODGroup:
			if (auto read = ReadLodGroup(object.data); read)
			{
				lodGroups.push_back(std::move(*read));
			}
			break;
		default:
			break;
		}
	}

	Hierarchy hierarchy(gameObjects, transforms, interfaceTransforms, options);
	const auto placeGameObject = [&](int64_t gameObject) -> Placed {
		const auto transform = transformOf.find(gameObject);
		if (transform == transformOf.end())
		{
			return {.placement = Placement::Unreadable};
		}
		return hierarchy.Place(transform->second);
	};

	// The level of detail of each renderer in a shown LODGroup.
	std::unordered_map<int64_t, std::pair<size_t, uint8_t>> lodOf;
	for (const auto& group : lodGroups)
	{
		const auto placed = placeGameObject(group.gameObject.pathId);
		if (placed.placement != Placement::World || !group.enabled || group.levels.empty())
		{
			continue;
		}
		const auto index = scan.lodGroups.size();
		const glm::vec4 point = placed.world * glm::vec4(group.localReferencePoint[0], group.localReferencePoint[1],
		                                                 group.localReferencePoint[2], 1.0f);
		auto& out = scan.lodGroups.emplace_back(SceneLodGroup {.gameObject = group.gameObject.pathId,
		                                                       .worldReferencePoint = {point.x, point.y, point.z},
		                                                       .worldSize = group.size * LargestScale(placed.world),
		                                                       .levelHeights = {}});
		for (size_t level = 0; level < group.levels.size(); ++level)
		{
			out.levelHeights.push_back(group.levels[level].screenRelativeHeight);
			for (const auto& renderer : group.levels[level].renderers)
			{
				if (renderer.fileId == 0)
				{
					lodOf.try_emplace(renderer.pathId, index, static_cast<uint8_t>(level));
				}
			}
		}
	}

	for (auto& [pathId, renderer] : renderers)
	{
		const auto placed = placeGameObject(renderer.gameObject.pathId);
		if (placed.placement != Placement::World)
		{
			Count(scan.skipped, placed.placement);
			continue;
		}
		if (!renderer.enabled)
		{
			++scan.skipped.disabled;
			continue;
		}
		unityfs::PPtr mesh = renderer.skinnedMesh;
		if (!renderer.skinned)
		{
			const auto filter = meshOf.find(renderer.gameObject.pathId);
			mesh = filter != meshOf.end() ? filter->second : unityfs::PPtr {};
		}
		if (mesh.IsNull())
		{
			++scan.skipped.noMesh;
			continue;
		}
		SceneRenderer out {.gameObject = renderer.gameObject.pathId,
		                   .renderer = pathId,
		                   .name = gameObjects.at(renderer.gameObject.pathId).name,
		                   .world = {},
		                   .mesh = mesh,
		                   .materials = std::move(renderer.materials),
		                   .skinned = renderer.skinned,
		                   .lodGroup = std::nullopt,
		                   .lodLevel = 0};
		std::copy_n(glm::value_ptr(placed.world), 16, out.world.begin());
		if (const auto lod = lodOf.find(pathId); lod != lodOf.end())
		{
			out.lodGroup = lod->second.first;
			out.lodLevel = lod->second.second;
		}
		scan.renderers.push_back(std::move(out));
	}
	return scan;
}

Result<SceneScan> ScanScene(unityfs::AssetSet& assets, std::string_view nodePath, const SceneScanOptions& options)
{
	auto file = assets.File(nodePath);
	if (!file)
	{
		return file.GetError();
	}
	const auto* node = assets.GetBundle().FindNode(nodePath);
	if (node == nullptr)
	{
		return MakeError("the bundle has no node '{}'", nodePath);
	}
	// A scene file is small (some tens of megabytes). One read is much faster than one read for each object.
	auto bytes = assets.GetBundle().ReadNode(*node);
	if (!bytes)
	{
		return bytes.GetError();
	}
	const auto dataOffset = (*file)->GetDataOffset();
	std::vector<SceneObjectData> objects;
	objects.reserve((*file)->GetObjects().size());
	for (const auto& object : (*file)->GetObjects())
	{
		const auto start = dataOffset + object.byteStart;
		if (start + object.byteSize > bytes->size())
		{
			return MakeError("the object {} of '{}' is outside the file", object.pathId, nodePath);
		}
		objects.push_back({.pathId = object.pathId,
		                   .classId = object.classId,
		                   .data = std::span<const std::byte>(*bytes).subspan(start, object.byteSize)});
	}
	return ScanScene(objects, options);
}

} // namespace moa::unitymesh
