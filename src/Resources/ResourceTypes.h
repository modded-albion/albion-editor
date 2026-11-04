/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstdint>

#include <array>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>
#include <moa/lighting/LightingData.h>
#include <moa/lighting/LightingMath.h>
#include <moa/maparser/Functions.h>
#include <moa/mesh/Model.h>
#include <moa/terrain/Heightfield.h>
#include <moa/terrain/TerrainData.h>
#include <moa/unityfs/AssetSet.h>
#include <moa/unityfs/Bundle.h>
#include <moa/unitymesh/BuildingDesign.h>
#include <moa/unitymesh/RoadSet.h>
#include <moa/unitymesh/SceneScan.h>
#include <moa/unitymesh/UnityTexture.h>

#include "Graphics/LandMaterial.h"
#include "Graphics/ModelGpu.h"
#include "MergeModel.h"

namespace moa::resources
{

/// The game data file (`data.unity3d`), open for reads. The bundle and the asset set stay at the same address for
/// the life of the resource, because the asset set keeps a reference to the bundle.
struct GameData
{
	std::filesystem::path path;
	std::unique_ptr<unityfs::Bundle> bundle;
	std::unique_ptr<unityfs::AssetSet> assets; ///< Declared after the bundle, so that it is destroyed first.
};

/// A flow script of the game: a TextAsset of `resources.assets` that `MAParserManager` loads by its path.
struct FlowScriptEntry
{
	std::string path; ///< The path that `Resources.Load` takes, in lower case, for example `flows/quests/questlostboy`.
	std::string name; ///< The name of the TextAsset, with its case.
	int64_t pathId = 0;
};

/// The flow scripts of the game data: those in the folder that the game runs (`flows/`) first, then the others.
using FlowScriptIndex = std::vector<FlowScriptEntry>;

/// The text of one flow script, as the game data has it.
struct FlowScript
{
	FlowScriptEntry entry;
	std::string text;
};

/// The serialized file that holds the assets that the game loads by name (TextAssets, prefabs, meshes).
constexpr std::string_view k_ResourcesFile = "resources.assets";

/// The serialized file of the main scene: the land, the managers and the scenery.
constexpr std::string_view k_SceneFile = "level1";

/// The serialized file of the global managers. Its ResourceManager names the assets that the game loads by a path.
constexpr std::string_view k_GlobalManagersFile = "globalgamemanagers";

/// An object in one file of the game data.
struct ObjectRef
{
	std::string node;
	int64_t pathId = 0;
};

/// The land of the map: a Unity Terrain and its TerrainData, in world coordinates.
struct Terrain
{
	std::string name;
	/// The heights in metres at world positions. The heights include the world height of the Terrain.
	terrain::Heightfield heights;
	/// The trees of the land, with positions that are normalised on the land (0 to 1 on x and z).
	std::vector<terrain::TreeInstance> trees;
	/// The prefab of each tree prototype. A prototype whose prefab does not resolve has an empty node.
	std::vector<ObjectRef> treePrefabs;
	/// The file of the TerrainData, and its splat maps (the weights of the land layers) as references from that file.
	std::string terrainDataNode;
	int64_t terrainDataPathId = 0;
	std::vector<unityfs::PPtr> splatMaps;
	float heightScale = 0.0f; ///< The height of the largest sample, in metres.
	float baseHeight = 0.0f;  ///< The world height of the Terrain.
};

/// The scenery of a scene: the meshes that the scene file puts in its world (rocks, cliffs, fences, quest props,
/// water). The map objects (buildings, decorations, chests) are not part of it: they come from the start map. The
/// editor does not change the scenery, so it is one resource for the whole map, not one entity for each mesh.
struct Scenery
{
	/// One model for each mesh and list of materials. The first GameObject that shows it is the source of the model.
	struct Model
	{
		std::string key; ///< The key of the model in the model caches.
		ObjectRef gameObject;
		size_t instances = 0;
	};

	struct Instance
	{
		uint32_t model = 0;
		glm::mat4 world {1.0f};
		std::optional<uint32_t> lodGroup; ///< An index in `lodGroups`.
		uint8_t lodLevel = 0;
	};

	std::vector<Model> models;
	std::vector<Instance> instances;
	std::vector<unitymesh::SceneLodGroup> lodGroups;
	unitymesh::SceneScanSkips skipped;
};

/// The road sets of a scene, in the order that the paths of the map use (`m_roadType`): the RoadSet components under
/// the GameObject of the road manager, depth first, on active GameObjects only.
struct RoadSets
{
	/// One road set: the fields that tell how the game shows a path of this kind, and its pieces as objects of the
	/// game data.
	struct Set
	{
		std::string name; ///< The name of the GameObject of the road set.
		/// The fields of the RoadSet component, or no value if they do not read.
		std::optional<unitymesh::RoadSetData> data;
		/// The straight pieces that the game puts along a path: the list of straight pieces when it has two or more,
		/// else the one straight piece. It is empty for a road set that makes no mesh of pieces.
		std::vector<ObjectRef> straights;
		ObjectRef cap;    ///< The piece at the start of a path. An empty node if the road set has none.
		ObjectRef capEnd; ///< The piece at the end of a path. An empty node if the road set has none.
	};

	std::vector<std::string> names; ///< The name of the GameObject of each road set.
	std::vector<Set> sets;          ///< The road sets, in the same order as the names.
};

/// The light of a scene as the game sets it: the render settings of the scene, the procedural sky that changes the
/// light with the time of day, the lights of the sun and the moon, the post-processing of the camera, and the
/// cubemaps of the sky. A part that does not read stays empty, and `notes` tells why.
struct GameLighting
{
	/// The six faces of a cubemap (+x, -x, +y, -y, +z, -z) as linear RGBA floats, from its largest mip level.
	struct CubeImage
	{
		std::string name;
		uint32_t size = 0;
		std::vector<float> pixels;
	};

	std::optional<lighting::RenderSettings> renderSettings;
	std::optional<lighting::SkyProfile> sky;
	std::optional<lighting::LightData> sun;
	std::optional<lighting::LightData> moon;
	/// The world rotation of the parent of the sun path.
	std::optional<lighting::Quaternion> earthRotation;
	/// The post-processing of the camera: the default profile of URP, with the overrides of the volume of the sky.
	lighting::ColourAdjustments colourAdjustments;
	lighting::BloomData bloom;
	lighting::TonemappingData tonemapping;
	lighting::VignetteData vignette;
	bool post = false; ///< The post-processing came from the game data.
	/// The reflection cubemaps of the day, the sunset and the night. The sky blends them for the time of day.
	std::array<CubeImage, 3> reflections;
	/// The cubemaps that the skybox shows in the day, at sunset and at night, with their mip levels.
	std::array<std::optional<unitymesh::TextureMips>, 3> skyboxes;
	std::vector<std::string> notes;
};

/// A prefab of the game, read on the CPU: its meshes, materials and images, and the hinges of a building block.
struct PrefabModel
{
	std::string key; ///< The name of the prefab, or "node#pathId" for a prefab that a reference names.
	/// The materials of the prefab. The model thread moves the meshes into `merged` and the images into `images`.
	mesh::Model model;
	MergedMesh merged;
	/// The images of the model with their mip levels, at the same indices as the images of the model.
	std::vector<graphics::MipImage> images;
	std::vector<unitymesh::Hinge> hinges;
};

/// A prefab, ready to draw: the parts that reference meshes and materials on the GPU, the bounds of the parts in the
/// space of the prefab, and the hinges of a building block.
struct RenderModel
{
	std::vector<graphics::RenderPart> parts;
	glm::vec3 boundsMin {0.0f};
	glm::vec3 boundsMax {0.0f};
	std::vector<unitymesh::Hinge> hinges;
};

} // namespace moa::resources
