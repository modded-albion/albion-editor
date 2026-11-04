/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <array>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include <moa/common/Result.h>
#include <moa/unityfs/SerializedFile.h>

namespace moa::unitymesh
{

/// One component of a GameObject in a prefab.
struct PrefabComponent
{
	unityfs::PPtr pointer;
	int32_t classId = 0;
	std::string script; ///< For a MonoBehaviour: the full name of its script class, or an empty text if it is not known.
};

/// One GameObject of a prefab, with its local transform, its components and its children.
struct PrefabNode
{
	int64_t gameObject = 0;
	std::string name;
	bool active = false;
	uint32_t layer = 0;
	uint16_t tag = 0;
	std::array<float, 3> position {};
	std::array<float, 4> rotation {0.0f, 0.0f, 0.0f, 1.0f}; ///< x, y, z, w
	std::array<float, 3> scale {1.0f, 1.0f, 1.0f};
	std::vector<PrefabComponent> components;
	std::vector<PrefabNode> children;

	/// Return the number of GameObjects in this node and all the nodes below it.
	[[nodiscard]] size_t Count() const;
};

/// The class and the bytes of one object.
struct PrefabObject
{
	int32_t classId = 0;
	std::vector<std::byte> data;
};

/// Read the object that a PPtr points to. The pointer is relative to the file of the prefab.
using PrefabObjectReader = std::function<Result<PrefabObject>(const unityfs::PPtr& pointer)>;

/// Return the full class name of a MonoScript, or an empty text if the script does not read.
using ScriptNameReader = std::function<std::string(const unityfs::PPtr& script)>;

/// Return the name of a Unity class identifier, for example "MeshCollider" for 64, or an empty text if the tools do
/// not know the class.
[[nodiscard]] std::string_view UnityClassName(int32_t classId);

/// Read the tree of GameObjects below a GameObject: each GameObject, its transform and the class of each of its
/// components. The tree follows the children of the Transform. A child that does not read is an error. The read
/// stops with an error after `maxNodes` GameObjects, so that a bad loop in the data cannot stop the tool.
[[nodiscard]] Result<PrefabNode> ReadPrefabTree(int64_t gameObject, const PrefabObjectReader& read,
                                                const ScriptNameReader& scriptName, size_t maxNodes = 4096);

} // namespace moa::unitymesh
