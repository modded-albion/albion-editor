/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <array>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <moa/common/Result.h>
#include <moa/unityfs/SerializedFile.h>

namespace moa::unityfs
{
class AssetSet;
}

namespace moa::unitymesh
{

/// One level of detail of a LODGroup.
struct LodLevel
{
	/// The level shows while the object fills more than this part of the screen height (0 to 1).
	float screenRelativeHeight = 0.0f;
	float fadeTransitionWidth = 0.0f;
	std::vector<unityfs::PPtr> renderers;
};

/// A LODGroup: the renderers of each level of detail of an object, from the most detailed level.
struct LodGroupAsset
{
	unityfs::PPtr gameObject;
	std::array<float, 3> localReferencePoint {};
	float size = 1.0f; ///< The size of the object in its local space.
	int32_t fadeMode = 0;
	bool animateCrossFading = false;
	bool lastLodBillboard = false;
	std::vector<LodLevel> levels;
	bool enabled = true;
};

/// Read a LODGroup.
[[nodiscard]] Result<LodGroupAsset> ReadLodGroup(std::span<const std::byte> data);

/// The part of the screen height that an object of a world size fills at a distance from a perspective camera.
[[nodiscard]] float LodRelativeHeight(float worldSize, float distance, float verticalFovRadians);

/// Return the level of detail to show for a relative height, or an empty value when the object is too small to show.
/// The levels hold the screen relative height of each level, from the most detailed level.
[[nodiscard]] std::optional<size_t> ChooseLod(std::span<const float> levelHeights, float relativeHeight);

/// One object of a serialized file and its data.
struct SceneObjectData
{
	int64_t pathId = 0;
	int32_t classId = 0;
	std::span<const std::byte> data;
};

struct SceneScanOptions
{
	/// The names of the root GameObjects whose trees are the world. The other roots (interface, menus, tools of the
	/// designers) are not scanned. Empty: all roots are the world.
	std::vector<std::string> worldRoots;
	/// The names of GameObjects in the world whose trees are not part of it, for example cameras or holders of
	/// templates.
	std::vector<std::string> excludedNames;
};

/// A mesh renderer that the scene shows, with its place in the world.
struct SceneRenderer
{
	int64_t gameObject = 0;
	int64_t renderer = 0;
	std::string name;
	std::array<float, 16> world {}; ///< From the GameObject to the world, by columns.
	unityfs::PPtr mesh;             ///< In the scene file.
	std::vector<unityfs::PPtr> materials;
	bool skinned = false;
	std::optional<size_t> lodGroup; ///< The index in `SceneScan::lodGroups`.
	uint8_t lodLevel = 0;
};

/// A LODGroup of the scene in world space.
struct SceneLodGroup
{
	int64_t gameObject = 0;
	std::array<float, 3> worldReferencePoint {};
	float worldSize = 1.0f; ///< The local size times the largest scale of the world transform.
	std::vector<float> levelHeights;
};

/// Why the scan did not keep renderers.
struct SceneScanSkips
{
	size_t outsideWorld = 0; ///< Under a root that is not in the world, or under an excluded GameObject.
	size_t interface = 0;    ///< Under a RectTransform.
	size_t inactive = 0;     ///< The GameObject or a parent is not active.
	size_t disabled = 0;     ///< The renderer is not enabled.
	size_t noMesh = 0;       ///< No MeshFilter, or no mesh in it.
	size_t unreadable = 0;   ///< An object of the tree does not read.
};

/// The renderers and LODGroups that a scene shows in its world.
struct SceneScan
{
	std::vector<SceneRenderer> renderers;
	std::vector<SceneLodGroup> lodGroups;
	SceneScanSkips skipped;
};

/// Find the shown renderers of a scene in the objects of its serialized file. The world transform of each renderer
/// comes from its Transform and the Transforms of its parents.
[[nodiscard]] SceneScan ScanScene(std::span<const SceneObjectData> objects, const SceneScanOptions& options);

/// Read all objects of a serialized file of a bundle in one read, and scan them.
[[nodiscard]] Result<SceneScan> ScanScene(unityfs::AssetSet& assets, std::string_view nodePath,
                                          const SceneScanOptions& options);

} // namespace moa::unitymesh
