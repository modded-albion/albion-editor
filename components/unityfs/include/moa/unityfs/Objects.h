/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <array>
#include <span>
#include <string>
#include <vector>

#include <moa/common/BinaryReader.h>
#include <moa/common/Result.h>

#include "SerializedFile.h"

namespace moa::unityfs
{

// The layouts of Unity 6000.5 classes, without type trees. Each reader of a complete class makes sure that it used all
// the bytes of the object, so that a wrong layout gives an error and not wrong values.

struct GameObject
{
	std::vector<PPtr> components;
	uint32_t layer = 0;
	std::string name;
	uint16_t tag = 0;
	bool active = false;
};

struct Transform
{
	PPtr gameObject;
	std::array<float, 4> rotation {0.0f, 0.0f, 0.0f, 1.0f}; ///< x, y, z, w
	std::array<float, 3> position {};
	std::array<float, 3> scale {1.0f, 1.0f, 1.0f};
	std::vector<PPtr> children;
	PPtr parent;
};

struct MonoScript
{
	std::string name;
	int32_t executionOrder = 0;
	std::string className;
	std::string space; ///< The namespace.
	std::string assembly;

	[[nodiscard]] std::string FullName() const { return space.empty() ? className : space + "." + className; }
};

/// The fields that every MonoBehaviour has before the fields of its script.
struct MonoBehaviourHeader
{
	PPtr gameObject;
	bool enabled = false;
	PPtr script;
	std::string name;
	size_t scriptDataOffset = 0; ///< The position of the first field of the script in the object data.
};

/// One entry of the ResourceManager: a path that `Resources.Load` takes, and the object that it gives.
struct ResourceEntry
{
	std::string path; ///< Lower case, with no extension, for example "powereffects/treasurepit".
	PPtr object;
};

struct TextAsset
{
	std::string name;
	std::vector<std::byte> bytes;
};

/// Read a PPtr: a 32-bit file identifier and a 64-bit path identifier.
[[nodiscard]] PPtr ReadPPtr(BinaryReader& reader);

/// Read text as Unity writes it: a 32-bit length, the bytes, then padding to 4 bytes.
[[nodiscard]] std::string ReadAlignedString(BinaryReader& reader);

[[nodiscard]] Result<GameObject> ReadGameObject(std::span<const std::byte> data);
[[nodiscard]] Result<Transform> ReadTransform(std::span<const std::byte> data);
[[nodiscard]] Result<MonoScript> ReadMonoScript(std::span<const std::byte> data);
[[nodiscard]] Result<MonoBehaviourHeader> ReadMonoBehaviourHeader(std::span<const std::byte> data);
[[nodiscard]] Result<TextAsset> ReadTextAsset(std::span<const std::byte> data);

/// Read the container of the ResourceManager: each path that the game can load by name. The reader stops after the
/// container and does not read the dependency lists that follow it.
[[nodiscard]] Result<std::vector<ResourceEntry>> ReadResourceContainer(std::span<const std::byte> data);

} // namespace moa::unityfs
