/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/unitymesh/PrefabTree.h"

#include <algorithm>
#include <utility>

#include <moa/unityfs/Objects.h>

namespace moa::unitymesh
{
namespace
{

struct ClassEntry
{
	int32_t classId;
	std::string_view name;
};

// The Unity classes that the prefabs and the resource paths of the game use.
constexpr std::array k_ClassNames = {
    ClassEntry {1, "GameObject"},
    ClassEntry {4, "Transform"},
    ClassEntry {20, "Camera"},
    ClassEntry {21, "Material"},
    ClassEntry {23, "MeshRenderer"},
    ClassEntry {28, "Texture2D"},
    ClassEntry {33, "MeshFilter"},
    ClassEntry {43, "Mesh"},
    ClassEntry {48, "Shader"},
    ClassEntry {49, "TextAsset"},
    ClassEntry {54, "Rigidbody"},
    ClassEntry {64, "MeshCollider"},
    ClassEntry {65, "BoxCollider"},
    ClassEntry {74, "AnimationClip"},
    ClassEntry {82, "AudioSource"},
    ClassEntry {83, "AudioClip"},
    ClassEntry {84, "RenderTexture"},
    ClassEntry {90, "Avatar"},
    ClassEntry {91, "AnimatorController"},
    ClassEntry {95, "Animator"},
    ClassEntry {96, "TrailRenderer"},
    ClassEntry {108, "Light"},
    ClassEntry {111, "Animation"},
    ClassEntry {114, "MonoBehaviour"},
    ClassEntry {120, "LineRenderer"},
    ClassEntry {135, "SphereCollider"},
    ClassEntry {136, "CapsuleCollider"},
    ClassEntry {137, "SkinnedMeshRenderer"},
    ClassEntry {153, "ConfigurableJoint"},
    ClassEntry {198, "ParticleSystem"},
    ClassEntry {199, "ParticleSystemRenderer"},
    ClassEntry {205, "LODGroup"},
    ClassEntry {208, "NavMeshObstacle"},
    ClassEntry {212, "SpriteRenderer"},
    ClassEntry {213, "Sprite"},
    ClassEntry {222, "CanvasRenderer"},
    ClassEntry {223, "Canvas"},
    ClassEntry {224, "RectTransform"},
    ClassEntry {225, "CanvasGroup"},
    ClassEntry {320, "PlayableDirector"},
};

/// The state of one read: the readers, and the number of GameObjects so far.
struct TreeReader
{
	const PrefabObjectReader& read;
	const ScriptNameReader& scriptName;
	size_t maxNodes;
	size_t nodes = 0;

	Result<PrefabNode> ReadNode(int64_t gameObjectId)
	{
		if (++nodes > maxNodes)
		{
			return MakeError("the prefab has more than {} GameObjects", maxNodes);
		}
		auto object = read({.fileId = 0, .pathId = gameObjectId});
		if (!object)
		{
			return object.GetError();
		}
		if (object->classId != static_cast<int32_t>(unityfs::ClassId::GameObject))
		{
			return MakeError("object {} is class {}, not a GameObject", gameObjectId, object->classId);
		}
		auto gameObject = unityfs::ReadGameObject(object->data);
		if (!gameObject)
		{
			return MakeError("GameObject {}: {}", gameObjectId, gameObject.GetError().message);
		}

		PrefabNode node {.gameObject = gameObjectId,
		                 .name = std::move(gameObject->name),
		                 .active = gameObject->active,
		                 .layer = gameObject->layer,
		                 .tag = gameObject->tag};
		std::vector<unityfs::PPtr> children;
		for (const auto& pointer : gameObject->components)
		{
			auto component = read(pointer);
			if (!component)
			{
				return MakeError("GameObject '{}': component {}: {}", node.name, pointer.pathId, component.GetError().message);
			}
			PrefabComponent entry {.pointer = pointer, .classId = component->classId};
			if (component->classId == static_cast<int32_t>(unityfs::ClassId::Transform))
			{
				auto transform = unityfs::ReadTransform(component->data);
				if (!transform)
				{
					return MakeError("GameObject '{}': {}", node.name, transform.GetError().message);
				}
				node.position = transform->position;
				node.rotation = transform->rotation;
				node.scale = transform->scale;
				children = std::move(transform->children);
			}
			else if (component->classId == static_cast<int32_t>(unityfs::ClassId::MonoBehaviour))
			{
				if (auto header = unityfs::ReadMonoBehaviourHeader(component->data); header)
				{
					entry.script = scriptName(header->script);
				}
			}
			node.components.push_back(std::move(entry));
		}

		for (const auto& child : children)
		{
			auto transform = read(child);
			if (!transform)
			{
				return MakeError("GameObject '{}': child {}: {}", node.name, child.pathId, transform.GetError().message);
			}
			// A RectTransform has more fields after those of a Transform; the tree does not follow it.
			if (transform->classId != static_cast<int32_t>(unityfs::ClassId::Transform))
			{
				continue;
			}
			auto childTransform = unityfs::ReadTransform(transform->data);
			if (!childTransform)
			{
				return MakeError("GameObject '{}': child {}: {}", node.name, child.pathId, childTransform.GetError().message);
			}
			if (childTransform->gameObject.fileId != 0)
			{
				return MakeError("GameObject '{}': child {} is in another file", node.name, child.pathId);
			}
			auto childNode = ReadNode(childTransform->gameObject.pathId);
			if (!childNode)
			{
				return childNode.GetError();
			}
			node.children.push_back(std::move(*childNode));
		}
		return node;
	}
};

} // namespace

size_t PrefabNode::Count() const
{
	size_t count = 1;
	for (const auto& child : children)
	{
		count += child.Count();
	}
	return count;
}

std::string_view UnityClassName(int32_t classId)
{
	const auto found = std::ranges::find(k_ClassNames, classId, &ClassEntry::classId);
	return found != k_ClassNames.end() ? found->name : std::string_view {};
}

Result<PrefabNode> ReadPrefabTree(int64_t gameObject, const PrefabObjectReader& read, const ScriptNameReader& scriptName,
                                  size_t maxNodes)
{
	TreeReader reader {.read = read, .scriptName = scriptName, .maxNodes = maxNodes};
	return reader.ReadNode(gameObject);
}

} // namespace moa::unitymesh
