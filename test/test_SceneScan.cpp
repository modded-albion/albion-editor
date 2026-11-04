/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <cmath>
#include <cstring>

#include <numbers>
#include <string>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>
#include <gtest/gtest.h>
#include <moa/unityfs/Objects.h>
#include <moa/unitymesh/BuiltinMesh.h>
#include <moa/unitymesh/SceneScan.h>

#include "Graphics/SceneryCulling.h"
#include "Resources/Scenery.h"

using namespace moa;
using unitymesh::BuiltinMesh;

namespace
{

/// Writes the bytes of a serialized object, as Unity writes them on a little-endian platform.
class Bytes
{
public:
	template <typename T>
	Bytes& Put(T value)
	{
		const auto at = _data.size();
		_data.resize(at + sizeof(T));
		std::memcpy(_data.data() + at, &value, sizeof(T));
		return *this;
	}

	Bytes& PPtr(int32_t fileId, int64_t pathId) { return Put(fileId).Put(pathId); }

	Bytes& Zeros(size_t count)
	{
		_data.resize(_data.size() + count);
		return *this;
	}

	Bytes& Align()
	{
		_data.resize((_data.size() + 3) / 4 * 4);
		return *this;
	}

	Bytes& Text(const std::string& text)
	{
		Put(static_cast<int32_t>(text.size()));
		for (const char c : text)
		{
			Put(c);
		}
		return Align();
	}

	[[nodiscard]] const std::vector<std::byte>& Data() const { return _data; }

private:
	std::vector<std::byte> _data;
};

Bytes GameObject(const std::vector<int64_t>& components, const std::string& name, bool active = true)
{
	Bytes bytes;
	bytes.Put(static_cast<int32_t>(components.size()));
	for (const auto component : components)
	{
		bytes.PPtr(0, component);
	}
	bytes.Put(uint32_t {0}).Text(name).Put(uint16_t {0}).Put(static_cast<uint8_t>(active ? 1 : 0)).Align();
	return bytes;
}

Bytes Transform(int64_t gameObject, std::array<float, 3> position, float scale, const std::vector<int64_t>& children,
                int64_t parent)
{
	Bytes bytes;
	bytes.PPtr(0, gameObject).Put(0.0f).Put(0.0f).Put(0.0f).Put(1.0f);
	bytes.Put(position[0]).Put(position[1]).Put(position[2]).Put(scale).Put(scale).Put(scale);
	bytes.Put(static_cast<int32_t>(children.size()));
	for (const auto child : children)
	{
		bytes.PPtr(0, child);
	}
	return bytes.PPtr(0, parent);
}

Bytes MeshFilter(int64_t gameObject, int32_t meshFile, int64_t mesh)
{
	return Bytes().PPtr(0, gameObject).PPtr(meshFile, mesh);
}

Bytes MeshRenderer(int64_t gameObject, int64_t material, bool enabled = true)
{
	Bytes bytes;
	bytes.PPtr(0, gameObject).Put(static_cast<uint8_t>(enabled ? 1 : 0)).Zeros(67);
	bytes.Put(int32_t {1}).PPtr(0, material);
	bytes.Put(uint16_t {0}).Put(uint16_t {0}).Zeros(48).Zeros(24);
	return bytes;
}

Bytes LodGroup(int64_t gameObject, float size, const std::vector<std::pair<float, std::vector<int64_t>>>& levels)
{
	Bytes bytes;
	bytes.PPtr(0, gameObject).Put(0.0f).Put(1.0f).Put(0.0f).Put(size).Put(int32_t {0});
	bytes.Put(uint8_t {0}).Put(uint8_t {0}).Zeros(2).Put(static_cast<int32_t>(levels.size()));
	for (const auto& [height, renderers] : levels)
	{
		bytes.Put(height).Put(0.0f).Put(static_cast<int32_t>(renderers.size()));
		for (const auto renderer : renderers)
		{
			bytes.PPtr(0, renderer);
		}
	}
	return bytes.Put(uint8_t {1}).Zeros(3).Put(int32_t {0});
}

std::array<float, 3> Cross(const std::array<float, 3>& a, const std::array<float, 3>& b)
{
	return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

/// A small scene: a world root "Town" with a child that has a mesh and a LOD group, an inactive child, a child under
/// an excluded holder, and an interface root.
struct Scene
{
	std::vector<Bytes> bytes;
	std::vector<unitymesh::SceneObjectData> objects;

	void Add(int64_t pathId, unityfs::ClassId classId, Bytes data)
	{
		bytes.push_back(std::move(data));
		pathIds.push_back(pathId);
		classIds.push_back(static_cast<int32_t>(classId));
	}

	void Finish()
	{
		for (size_t i = 0; i < bytes.size(); ++i)
		{
			objects.push_back({.pathId = pathIds[i], .classId = classIds[i], .data = bytes[i].Data()});
		}
	}

	std::vector<int64_t> pathIds;
	std::vector<int32_t> classIds;
};

Scene MakeScene()
{
	using unityfs::ClassId;
	Scene scene;
	// Town (1, transform 2) at x = 100, scale 2.
	scene.Add(1, ClassId::GameObject, GameObject({2}, "Town"));
	scene.Add(2, ClassId::Transform, Transform(1, {100.0f, 0.0f, 0.0f}, 2.0f, {12, 22, 32}, 0));
	// Rock (11) at local x = 5: a mesh, a renderer and a LOD group with the renderer in level 0.
	scene.Add(11, ClassId::GameObject, GameObject({12, 13, 14, 15}, "Rock"));
	scene.Add(12, ClassId::Transform, Transform(11, {5.0f, 0.0f, 0.0f}, 1.0f, {}, 2));
	scene.Add(13, ClassId::MeshFilter, MeshFilter(11, 2, 500));
	scene.Add(14, ClassId::MeshRenderer, MeshRenderer(11, 900));
	scene.Add(15, ClassId::LODGroup, LodGroup(11, 3.0f, {{0.5f, {14}}, {0.1f, {}}}));
	// An inactive child.
	scene.Add(21, ClassId::GameObject, GameObject({22, 23, 24}, "Hidden", false));
	scene.Add(22, ClassId::Transform, Transform(21, {}, 1.0f, {}, 2));
	scene.Add(23, ClassId::MeshFilter, MeshFilter(21, 2, 500));
	scene.Add(24, ClassId::MeshRenderer, MeshRenderer(21, 900));
	// A holder of templates, excluded by name, with a renderer under it.
	scene.Add(31, ClassId::GameObject, GameObject({32}, "TreePrototypeHolder"));
	scene.Add(32, ClassId::Transform, Transform(31, {}, 1.0f, {42}, 2));
	scene.Add(41, ClassId::GameObject, GameObject({42, 43, 44}, "Template"));
	scene.Add(42, ClassId::Transform, Transform(41, {}, 1.0f, {}, 32));
	scene.Add(43, ClassId::MeshFilter, MeshFilter(41, 2, 501));
	scene.Add(44, ClassId::MeshRenderer, MeshRenderer(41, 900));
	// A root that is not the world, and a disabled renderer in the world on the Town object.
	scene.Add(51, ClassId::GameObject, GameObject({52, 53, 54}, "Design"));
	scene.Add(52, ClassId::Transform, Transform(51, {}, 1.0f, {}, 0));
	scene.Add(53, ClassId::MeshFilter, MeshFilter(51, 2, 502));
	scene.Add(54, ClassId::MeshRenderer, MeshRenderer(51, 900));
	scene.Finish();
	return scene;
}

unitymesh::SceneScanOptions Options()
{
	return {.worldRoots = {"Town"}, .excludedNames = {"TreePrototypeHolder"}};
}

} // namespace

TEST(BuiltinMesh, KnowsTheMeshesOfTheDefaultResources)
{
	EXPECT_EQ(unitymesh::FindBuiltinMesh(10202), BuiltinMesh::Cube);
	EXPECT_EQ(unitymesh::FindBuiltinMesh(10207), BuiltinMesh::Sphere);
	EXPECT_EQ(unitymesh::FindBuiltinMesh(10210), BuiltinMesh::Quad);
	EXPECT_FALSE(unitymesh::FindBuiltinMesh(42).has_value());
}

TEST(BuiltinMesh, FacesOutwardWithTheWindingOfUnity)
{
	for (const auto which : {BuiltinMesh::Cube, BuiltinMesh::Cylinder, BuiltinMesh::Sphere, BuiltinMesh::Capsule,
	                         BuiltinMesh::Plane, BuiltinMesh::Quad})
	{
		const auto mesh = unitymesh::MakeBuiltinMesh(which);
		ASSERT_EQ(mesh.subMeshes.size(), 1u);
		ASSERT_EQ(mesh.normals.size(), mesh.VertexCount());
		ASSERT_EQ(mesh.tangents.size(), mesh.VertexCount());
		const auto& indices = mesh.subMeshes[0].indices;
		ASSERT_FALSE(indices.empty());
		ASSERT_EQ(indices.size() % 3, 0u);
		for (size_t i = 0; i < indices.size(); i += 3)
		{
			const auto& a = mesh.positions[indices[i]];
			const auto& b = mesh.positions[indices[i + 1]];
			const auto& c = mesh.positions[indices[i + 2]];
			const auto face = Cross({b[0] - a[0], b[1] - a[1], b[2] - a[2]}, {c[0] - a[0], c[1] - a[1], c[2] - a[2]});
			const auto& n = mesh.normals[indices[i]];
			EXPECT_GE(face[0] * n[0] + face[1] * n[1] + face[2] * n[2], 0.0f) << mesh.name << " triangle " << i / 3;
		}
	}
}

TEST(BuiltinMesh, HasTheSizesOfUnity)
{
	const auto extent = [](const mesh::Mesh& mesh, size_t axis) {
		float low = 1e9f;
		float high = -1e9f;
		for (const auto& p : mesh.positions)
		{
			low = std::min(low, p[axis]);
			high = std::max(high, p[axis]);
		}
		return high - low;
	};
	const auto cube = unitymesh::MakeBuiltinMesh(BuiltinMesh::Cube);
	EXPECT_EQ(cube.VertexCount(), 24u);
	EXPECT_FLOAT_EQ(extent(cube, 0), 1.0f);
	const auto plane = unitymesh::MakeBuiltinMesh(BuiltinMesh::Plane);
	EXPECT_EQ(plane.VertexCount(), 121u);
	EXPECT_FLOAT_EQ(extent(plane, 2), 10.0f);
	EXPECT_FLOAT_EQ(plane.normals[0][1], 1.0f);
	const auto quad = unitymesh::MakeBuiltinMesh(BuiltinMesh::Quad);
	EXPECT_FLOAT_EQ(quad.normals[0][2], -1.0f);
	EXPECT_FLOAT_EQ(extent(quad, 1), 1.0f);
	EXPECT_NEAR(extent(unitymesh::MakeBuiltinMesh(BuiltinMesh::Cylinder), 1), 2.0f, 1e-5f);
	EXPECT_NEAR(extent(unitymesh::MakeBuiltinMesh(BuiltinMesh::Capsule), 1), 2.0f, 1e-5f);
	EXPECT_NEAR(extent(unitymesh::MakeBuiltinMesh(BuiltinMesh::Sphere), 1), 1.0f, 1e-5f);
}

TEST(SceneScan, ReadsALodGroup)
{
	const auto bytes = LodGroup(7, 2.5f, {{0.6f, {1, 2}}, {0.2f, {3}}, {0.01f, {}}});
	const auto group = unitymesh::ReadLodGroup(bytes.Data());
	ASSERT_TRUE(group) << group.GetError().message;
	EXPECT_EQ(group->gameObject.pathId, 7);
	EXPECT_FLOAT_EQ(group->size, 2.5f);
	ASSERT_EQ(group->levels.size(), 3u);
	EXPECT_FLOAT_EQ(group->levels[1].screenRelativeHeight, 0.2f);
	ASSERT_EQ(group->levels[0].renderers.size(), 2u);
	EXPECT_EQ(group->levels[0].renderers[1].pathId, 2);
	EXPECT_TRUE(group->enabled);
}

TEST(SceneScan, RefusesALodGroupOfTheWrongSize)
{
	auto bytes = LodGroup(7, 2.5f, {{0.6f, {1}}});
	bytes.Put(int32_t {0});
	EXPECT_FALSE(unitymesh::ReadLodGroup(bytes.Data()));
}

TEST(SceneScan, ChoosesTheLevelOfDetailByScreenHeight)
{
	const std::vector<float> heights {0.5f, 0.1f, 0.02f};
	EXPECT_EQ(unitymesh::ChooseLod(heights, 0.9f), 0u);
	EXPECT_EQ(unitymesh::ChooseLod(heights, 0.3f), 1u);
	EXPECT_EQ(unitymesh::ChooseLod(heights, 0.05f), 2u);
	EXPECT_FALSE(unitymesh::ChooseLod(heights, 0.01f).has_value());
	// An object of 2 m at 10 m, with a field of view of 90 degrees, fills a tenth of the screen height.
	EXPECT_NEAR(unitymesh::LodRelativeHeight(2.0f, 10.0f, std::numbers::pi_v<float> / 2.0f), 0.1f, 1e-5f);
}

TEST(SceneScan, KeepsTheShownRenderersOfTheWorld)
{
	const auto scene = MakeScene();
	const auto scan = unitymesh::ScanScene(scene.objects, Options());
	ASSERT_EQ(scan.renderers.size(), 1u);
	const auto& rock = scan.renderers[0];
	EXPECT_EQ(rock.name, "Rock");
	EXPECT_EQ(rock.mesh.pathId, 500);
	ASSERT_EQ(rock.materials.size(), 1u);
	// The world position: the Town at x = 100 with scale 2, and the rock at local x = 5.
	EXPECT_FLOAT_EQ(rock.world[12], 110.0f);
	EXPECT_FLOAT_EQ(rock.world[0], 2.0f);
	EXPECT_EQ(scan.skipped.inactive, 1u);
	EXPECT_EQ(scan.skipped.outsideWorld, 2u);

	ASSERT_EQ(scan.lodGroups.size(), 1u);
	ASSERT_TRUE(rock.lodGroup.has_value());
	EXPECT_EQ(rock.lodLevel, 0u);
	const auto& group = scan.lodGroups[*rock.lodGroup];
	EXPECT_FLOAT_EQ(group.worldSize, 6.0f);
	EXPECT_FLOAT_EQ(group.worldReferencePoint[0], 110.0f);
	EXPECT_FLOAT_EQ(group.worldReferencePoint[1], 2.0f);
	EXPECT_EQ(group.levelHeights.size(), 2u);
}

TEST(SceneScan, TakesAllRootsWithNoWorldRoots)
{
	const auto scene = MakeScene();
	const auto scan = unitymesh::ScanScene(scene.objects, {});
	EXPECT_EQ(scan.renderers.size(), 3u); // The rock, the template and the design.
}

TEST(Scenery, GroupsTheRenderersByMeshAndMaterials)
{
	unitymesh::SceneScan scan;
	const auto renderer = [](int64_t gameObject, int64_t mesh, int64_t material) {
		unitymesh::SceneRenderer out;
		out.gameObject = gameObject;
		out.mesh = {.fileId = 2, .pathId = mesh};
		out.materials = {{.fileId = 2, .pathId = material}};
		out.world[0] = out.world[5] = out.world[10] = out.world[15] = 1.0f;
		out.world[12] = static_cast<float>(gameObject);
		return out;
	};
	scan.renderers = {renderer(1, 10, 100), renderer(2, 10, 100), renderer(3, 10, 101), renderer(4, 11, 100)};
	const auto scenery = resources::GroupScenery(scan, "level1");
	ASSERT_EQ(scenery.models.size(), 3u);
	ASSERT_EQ(scenery.instances.size(), 4u);
	EXPECT_EQ(scenery.models[0].instances, 2u);
	EXPECT_EQ(scenery.models[0].gameObject.pathId, 1);
	EXPECT_EQ(scenery.models[0].gameObject.node, "level1");
	EXPECT_EQ(scenery.instances[1].model, 0u);
	EXPECT_EQ(scenery.instances[2].model, 1u);
	EXPECT_FLOAT_EQ(scenery.instances[3].world[3][0], 4.0f);
}

TEST(ResourceContainer, ReadsThePathsAndTheirObjects)
{
	Bytes bytes;
	bytes.Put(int32_t {2}).Text("powereffects/treasurepit").PPtr(4, 183062).Text("abc").PPtr(3, 5);
	bytes.Put(int32_t {99}); // The dependency lists follow; the reader does not read them.
	const auto entries = unityfs::ReadResourceContainer(bytes.Data());
	ASSERT_TRUE(entries) << entries.GetError().message;
	ASSERT_EQ(entries->size(), 2u);
	EXPECT_EQ((*entries)[0].path, "powereffects/treasurepit");
	EXPECT_EQ((*entries)[0].object.pathId, 183062);
	EXPECT_EQ((*entries)[1].object.fileId, 3);
}

TEST(SceneryCulling, ChoosesTheLevelAndKeepsTheLastLevelFarAway)
{
	unitymesh::SceneLodGroup group;
	group.worldSize = 2.0f;
	group.levelHeights = {0.5f, 0.1f};
	// projectionScale 1 is a field of view of 90 degrees: at 10 m the object fills 0.1 of the screen height.
	EXPECT_EQ(graphics::ChooseSceneryLevel(group, {0.0f, 0.0f, 1.0f}, 1.0f, 1.0f), 0u);
	EXPECT_EQ(graphics::ChooseSceneryLevel(group, {0.0f, 0.0f, 9.0f}, 1.0f, 1.0f), 1u);
	EXPECT_EQ(graphics::ChooseSceneryLevel(group, {0.0f, 0.0f, 500.0f}, 1.0f, 1.0f), 1u);
	EXPECT_EQ(graphics::ChooseSceneryLevel(group, {0.0f, 0.0f, 9.0f}, 1.0f, 5.0f), 0u);
}

TEST(SceneryCulling, KeepsTheInstancesInViewAtTheirLevel)
{
	resources::Scenery scenery;
	scenery.models = {{.key = "a", .gameObject = {}, .instances = 4}};
	const auto at = [](float z) { return glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, z)); };
	scenery.lodGroups.push_back(
	    {.gameObject = 1, .worldReferencePoint = {0.0f, 0.0f, -1.0f}, .worldSize = 2.0f, .levelHeights = {0.5f, 0.1f}});
	scenery.instances = {
	    {.model = 0, .world = at(-10.0f), .lodGroup = std::nullopt, .lodLevel = 0}, // In front.
	    {.model = 0, .world = at(10.0f), .lodGroup = std::nullopt, .lodLevel = 0},  // Behind the eye.
	    {.model = 0, .world = at(-5.0f), .lodGroup = 0u, .lodLevel = 0},            // The shown level.
	    {.model = 0, .world = at(-5.0f), .lodGroup = 0u, .lodLevel = 1},            // Another level.
	};
	resources::RenderModel model;
	model.parts.resize(1);
	model.boundsMin = glm::vec3(-0.5f);
	model.boundsMax = glm::vec3(0.5f);

	const auto projection = glm::perspective(std::numbers::pi_v<float> / 2.0f, 1.0f, 0.1f, 100.0f);
	const auto view = glm::lookAt(glm::vec3(0.0f), glm::vec3(0.0f, 0.0f, -1.0f), glm::vec3(0.0f, 1.0f, 0.0f));
	const graphics::SceneryCamera camera {.viewProjection = projection * view,
	                                      .eye = glm::vec3(0.0f),
	                                      .projectionScale = projection[1][1],
	                                      .homogeneousDepth = true,
	                                      .lodBias = 1.0f};
	graphics::SceneryCuller culler;
	std::vector<uint32_t> visible;
	culler.Collect(scenery, [&](uint32_t) { return &model; }, camera, visible);
	EXPECT_EQ(visible, (std::vector<uint32_t> {0, 2}));
	EXPECT_EQ(culler.OutsideView(), 1u);
	EXPECT_EQ(culler.OtherLevel(), 1u);

	// The box at 10 m fills about 0.09 of the view height, and the box at 5 m about 0.17.
	auto smallLimit = camera;
	smallLimit.minimumScreenHeight = 0.12f;
	culler.Collect(scenery, [&](uint32_t) { return &model; }, smallLimit, visible);
	EXPECT_EQ(visible, (std::vector<uint32_t> {2}));
	EXPECT_EQ(culler.TooSmall(), 1u);

	// A model that is not ready leaves its instances out, and they come back when it is ready.
	culler = {};
	culler.Collect(scenery, [](uint32_t) -> const resources::RenderModel* { return nullptr; }, camera, visible);
	EXPECT_TRUE(visible.empty());
	culler.Collect(scenery, [&](uint32_t) { return &model; }, camera, visible);
	EXPECT_EQ(visible.size(), 2u);
}
