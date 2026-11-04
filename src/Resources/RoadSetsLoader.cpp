/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <algorithm>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "Loaders.h"

namespace moa::resources
{

namespace
{
constexpr int k_MaxDepth = 64;

/// Read the GameObject at a pointer. Return no value if it does not read.
[[nodiscard]] std::optional<unityfs::GameObject> ReadGameObjectAt(unityfs::AssetSet& assets, std::string_view node,
                                                                  const unityfs::PPtr& pointer)
{
	auto location = assets.Resolve(node, pointer);
	auto data = location ? assets.Read(*location) : Result<std::vector<std::byte>>(location.GetError());
	auto object = data ? unityfs::ReadGameObject(*data) : Result<unityfs::GameObject>(data.GetError());
	if (!object)
	{
		return std::nullopt;
	}
	return std::move(*object);
}

/// The script of a component: its class name, and the bytes of its fields.
struct ScriptOfComponent
{
	std::string className;
	std::vector<std::byte> data;
	size_t fieldsOffset = 0;
	std::string node; ///< The file of the component.
};

/// Return the script of a component, or an empty class name if the component is not a MonoBehaviour.
[[nodiscard]] ScriptOfComponent ReadScript(unityfs::AssetSet& assets, std::string_view node, const unityfs::PPtr& component)
{
	auto location = assets.Resolve(node, component);
	if (!location || location->object->classId != static_cast<int32_t>(unityfs::ClassId::MonoBehaviour))
	{
		return {};
	}
	auto data = assets.Read(*location);
	auto header = data ? unityfs::ReadMonoBehaviourHeader(*data) : Result<unityfs::MonoBehaviourHeader>(data.GetError());
	if (!header)
	{
		return {};
	}
	auto script = assets.Script(location->node->path, header->script);
	if (!script)
	{
		return {};
	}
	return {.className = (*script)->className,
	        .data = std::move(*data),
	        .fieldsOffset = header->scriptDataOffset,
	        .node = location->node->path};
}

/// Return the class name of the script of a component, or an empty text if the component is not a MonoBehaviour.
[[nodiscard]] std::string ScriptClass(unityfs::AssetSet& assets, std::string_view node, const unityfs::PPtr& component)
{
	return ReadScript(assets, node, component).className;
}

/// Make a road set from its GameObject name and its RoadSet component.
[[nodiscard]] RoadSets::Set MakeSet(unityfs::AssetSet& assets, std::string name, const ScriptOfComponent& script)
{
	RoadSets::Set set {.name = std::move(name), .data = std::nullopt, .straights = {}, .cap = {}, .capEnd = {}};
	if (script.fieldsOffset > script.data.size())
	{
		return set;
	}
	auto data = unitymesh::ReadRoadSet(std::span(script.data).subspan(script.fieldsOffset));
	if (!data)
	{
		spdlog::warn("the road set '{}' does not read: {}", set.name, data.GetError().message);
		return set;
	}
	const auto resolve = [&](const unityfs::PPtr& pointer) -> ObjectRef {
		if (pointer.pathId == 0)
		{
			return {};
		}
		auto location = assets.Resolve(script.node, pointer);
		return location ? ObjectRef {.node = location->node->path, .pathId = location->object->pathId} : ObjectRef {};
	};
	// A road set that only paints the land makes no mesh, so it needs no pieces.
	if (!data->splatOnly)
	{
		// The game uses the list of straight pieces only when it has two or more.
		const std::vector<unityfs::PPtr> one {data->prefabStraight};
		for (const auto& pointer : data->prefabStraights.size() >= 2 ? data->prefabStraights : one)
		{
			if (auto piece = resolve(pointer); !piece.node.empty())
			{
				set.straights.push_back(std::move(piece));
			}
		}
		set.cap = resolve(data->prefabCap);
		set.capEnd = resolve(data->prefabCapEnd);
	}
	set.data = std::move(*data);
	return set;
}

/// Add the road sets of a GameObject and of its children, depth first. Skip GameObjects that are not active, as the
/// game does.
void CollectRoadSets(unityfs::AssetSet& assets, std::string_view node, const unityfs::GameObject& gameObject,
                     RoadSets& roadSets, int depth)
{
	if (!gameObject.active || depth > k_MaxDepth)
	{
		return;
	}
	std::optional<unityfs::PPtr> transformPointer;
	for (const auto& component : gameObject.components)
	{
		auto location = assets.Resolve(node, component);
		if (location && location->object->classId == static_cast<int32_t>(unityfs::ClassId::Transform))
		{
			transformPointer = component;
		}
		else if (auto script = ReadScript(assets, node, component); script.className == "RoadSet")
		{
			roadSets.names.push_back(gameObject.name);
			roadSets.sets.push_back(MakeSet(assets, gameObject.name, script));
		}
	}
	if (!transformPointer)
	{
		return;
	}
	auto location = assets.Resolve(node, *transformPointer);
	auto data = location ? assets.Read(*location) : Result<std::vector<std::byte>>(location.GetError());
	auto transform = data ? unityfs::ReadTransform(*data) : Result<unityfs::Transform>(data.GetError());
	if (!transform)
	{
		return;
	}
	for (const auto& child : transform->children)
	{
		auto childLocation = assets.Resolve(location->node->path, child);
		auto childData = childLocation ? assets.Read(*childLocation) : Result<std::vector<std::byte>>(childLocation.GetError());
		auto childTransform = childData ? unityfs::ReadTransform(*childData) : Result<unityfs::Transform>(childData.GetError());
		if (!childTransform)
		{
			continue;
		}
		if (auto owner = ReadGameObjectAt(assets, childLocation->node->path, childTransform->gameObject); owner)
		{
			CollectRoadSets(assets, childLocation->node->path, *owner, roadSets, depth + 1);
		}
	}
}
} // namespace

RoadSetsLoader::result_type RoadSetsLoader::operator()(GameData& gameData, std::string_view sceneNode,
                                                       std::string_view gameObjectName) const
{
	auto& assets = *gameData.assets;
	auto scene = assets.File(sceneNode);
	if (!scene)
	{
		spdlog::error("the scene '{}' does not open: {}", sceneNode, scene.GetError().message);
		return nullptr;
	}
	for (const auto& object : (*scene)->GetObjects())
	{
		if (object.classId != static_cast<int32_t>(unityfs::ClassId::GameObject))
		{
			continue;
		}
		auto owner = ReadGameObjectAt(assets, sceneNode, unityfs::PPtr {.fileId = 0, .pathId = object.pathId});
		if (!owner || owner->name != gameObjectName)
		{
			continue;
		}
		const bool hasManager = std::ranges::any_of(owner->components, [&](const unityfs::PPtr& component) {
			return ScriptClass(assets, sceneNode, component) == "RoadManager";
		});
		if (!hasManager)
		{
			continue;
		}
		auto roadSets = std::make_shared<RoadSets>();
		CollectRoadSets(assets, sceneNode, *owner, *roadSets, 0);
		spdlog::info("the scene '{}' has {} road sets", sceneNode, roadSets->names.size());
		return roadSets;
	}
	spdlog::error("the scene '{}' has no RoadManager on a GameObject '{}'", sceneNode, gameObjectName);
	return nullptr;
}

} // namespace moa::resources
