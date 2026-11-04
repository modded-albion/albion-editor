/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <gtest/gtest.h>

#include "ECS/Systems/ObjectModelRules.h"
#include "Graphics/Frustum.h"
#include "Graphics/ModelGpu.h"
#include "Resources/MergeModel.h"

using namespace moa;

namespace
{
constexpr float k_Half = 0.70710678f;
const glm::quat k_Up {k_Half, -k_Half, 0.0f, 0.0f};
const glm::quat k_Down {k_Half, k_Half, 0.0f, 0.0f};

/// A model with no GPU parts: only the bounds and the hinges matter to the rules.
entt::resource<resources::RenderModel> FakeModel(glm::vec3 low, glm::vec3 high, std::vector<unitymesh::Hinge> hinges)
{
	auto model = std::make_shared<resources::RenderModel>();
	model->boundsMin = low;
	model->boundsMax = high;
	model->hinges = std::move(hinges);
	return entt::resource<resources::RenderModel>(std::move(model));
}

/// A base with a top hinge at (4, 0.8, 0), and a wall with a bottom hinge at its origin and a top hinge at 3.5.
struct Blocks
{
	entt::resource<resources::RenderModel> base =
	    FakeModel({0.0f, 0.0f, 0.0f}, {4.0f, 0.8f, 4.0f}, {{{0.0f, 0.0f, 0.0f}, k_Down}, {{4.0f, 0.8f, 0.0f}, k_Up}});
	entt::resource<resources::RenderModel> wall =
	    FakeModel({-2.0f, 0.0f, -0.2f}, {2.0f, 3.5f, 0.2f}, {{{0.0f, 3.5f, 0.0f}, k_Up}, {{0.0f, 0.0f, 0.0f}, k_Down}});

	ecs::systems::ModelLookup Lookup(bool withWall) const
	{
		return [this, withWall](std::string_view name) -> entt::resource<resources::RenderModel> {
			if (name == "Base")
			{
				return base;
			}
			if (name == "Wall" && withWall)
			{
				return wall;
			}
			return {};
		};
	}
};

void ExpectNear(glm::vec3 actual, glm::vec3 expected)
{
	EXPECT_NEAR(actual.x, expected.x, 1e-4f);
	EXPECT_NEAR(actual.y, expected.y, 1e-4f);
	EXPECT_NEAR(actual.z, expected.z, 1e-4f);
}
} // namespace

TEST(ObjectModel, RequiredPrefabs)
{
	using ecs::components::Appearance;
	EXPECT_EQ(ecs::systems::RequiredPrefabs(Appearance {.prefab = "Tree"}), (std::vector<std::string> {"Tree"}));
	EXPECT_EQ(ecs::systems::RequiredPrefabs(Appearance {.design = "2|Base@|Wall@1^2|1|1.1.0.1.0|"}),
	          (std::vector<std::string> {"Base", "Wall"}));
	EXPECT_TRUE(ecs::systems::RequiredPrefabs(Appearance {.design = "broken"}).empty());
	EXPECT_TRUE(ecs::systems::RequiredPrefabs(Appearance {}).empty());
}

TEST(ObjectModel, ComposesAPrefab)
{
	const Blocks blocks;
	const auto model = ecs::systems::ComposeObjectModel({.prefab = "Base"}, blocks.Lookup(true));
	ASSERT_EQ(model.parts.size(), 1u);
	ExpectNear(model.boundsMin, {0.0f, 0.0f, 0.0f});
	ExpectNear(model.boundsMax, {4.0f, 0.8f, 4.0f});
	EXPECT_TRUE(ecs::systems::ComposeObjectModel({.prefab = "Missing"}, blocks.Lookup(true)).parts.empty());
}

TEST(ObjectModel, ComposesADesignAtTheHinges)
{
	const Blocks blocks;
	// The bottom hinge (1) of the wall goes on the top hinge (1) of the base.
	const auto model = ecs::systems::ComposeObjectModel({.design = "2|Base@|Wall@|1|1.1.0.1.0|"}, blocks.Lookup(true));
	ASSERT_EQ(model.parts.size(), 2u);
	ExpectNear(glm::vec3(model.parts[1].local[3]), {4.0f, 0.8f, 0.0f});
	ExpectNear(glm::vec3(model.parts[1].local * glm::vec4(0.0f, 1.0f, 0.0f, 0.0f)), {0.0f, 1.0f, 0.0f});
	EXPECT_NEAR(model.boundsMin.y, 0.0f, 1e-4f);
	EXPECT_NEAR(model.boundsMax.y, 4.3f, 1e-4f);
}

TEST(ObjectModel, LeavesOutABlockThatDidNotLoad)
{
	const Blocks blocks;
	const auto model = ecs::systems::ComposeObjectModel({.design = "2|Base@|Wall@|1|1.1.0.1.0|"}, blocks.Lookup(false));
	ASSERT_EQ(model.parts.size(), 1u);
	EXPECT_EQ(&*model.parts[0].model, &*blocks.base);
}

TEST(ObjectModel, ObjectMatrixTurnsZThenXThenY)
{
	// A turn of 90 degrees about y moves +x to -z (Unity is left-handed, but the matrix is the same).
	const auto turned = ecs::systems::ObjectMatrix({1.0f, 2.0f, 3.0f}, {0.0f, 90.0f, 0.0f}, glm::vec3(2.0f));
	ExpectNear(glm::vec3(turned * glm::vec4(1.0f, 0.0f, 0.0f, 1.0f)), {1.0f, 2.0f, 1.0f});

	// z first: +x goes to +y; then x by 90: +y goes to +z.
	const auto both = ecs::systems::ObjectMatrix({0.0f, 0.0f, 0.0f}, {90.0f, 0.0f, 90.0f}, glm::vec3(1.0f));
	ExpectNear(glm::vec3(both * glm::vec4(1.0f, 0.0f, 0.0f, 0.0f)), {0.0f, 0.0f, 1.0f});
}

TEST(Frustum, CullsTheBoxesOutsideTheView)
{
	const auto view = glm::lookAtLH(glm::vec3(0.0f), glm::vec3(0.0f, 0.0f, 1.0f), glm::vec3(0.0f, 1.0f, 0.0f));
	for (const bool homogeneous : {false, true})
	{
		const auto projection = homogeneous ? glm::perspectiveLH_NO(glm::radians(60.0f), 1.0f, 0.1f, 100.0f)
		                                    : glm::perspectiveLH_ZO(glm::radians(60.0f), 1.0f, 0.1f, 100.0f);
		const auto frustum = graphics::Frustum::FromMatrix(projection * view, homogeneous);
		EXPECT_TRUE(frustum.Intersects({-1.0f, -1.0f, 9.0f}, {1.0f, 1.0f, 11.0f}));
		EXPECT_FALSE(frustum.Intersects({-1.0f, -1.0f, -11.0f}, {1.0f, 1.0f, -9.0f}));          // Behind the eye.
		EXPECT_FALSE(frustum.Intersects({50.0f, -1.0f, 9.0f}, {52.0f, 1.0f, 11.0f}));           // At the right.
		EXPECT_FALSE(frustum.Intersects({-1.0f, -1.0f, 200.0f}, {1.0f, 1.0f, 210.0f}));         // After the far plane.
		EXPECT_TRUE(frustum.Intersects({-100.0f, -100.0f, -100.0f}, {100.0f, 100.0f, 100.0f})); // Around the eye.
	}
}

TEST(Frustum, TransformBoundsHoldsTheTurnedBox)
{
	glm::vec3 low;
	glm::vec3 high;
	const auto matrix = glm::rotate(glm::translate(glm::mat4(1.0f), glm::vec3(10.0f, 0.0f, 0.0f)), glm::radians(90.0f),
	                                glm::vec3(0.0f, 1.0f, 0.0f));
	graphics::TransformBounds(matrix, {0.0f, 0.0f, 0.0f}, {2.0f, 1.0f, 1.0f}, low, high);
	ExpectNear(low, {10.0f, 0.0f, -2.0f});
	ExpectNear(high, {11.0f, 1.0f, 0.0f});
}

TEST(ModelGpu, MipChainHalvesEachLevel)
{
	mesh::Image image {.name = "test", .width = 4, .height = 2, .pixels = std::vector<uint8_t>(4 * 2 * 4, 255)};
	for (size_t i = 0; i < 8; ++i)
	{
		image.pixels[i * 4] = static_cast<uint8_t>(i * 10);
	}
	uint8_t levels = 0;
	const auto chain = graphics::MakeMipChain(image, &levels);
	EXPECT_EQ(levels, 3);
	ASSERT_EQ(chain.size(), 32u + 8u + 4u);
	EXPECT_EQ(chain[32], 25);  // (0 + 10 + 40 + 50) / 4
	EXPECT_EQ(chain[36], 45);  // (20 + 30 + 60 + 70) / 4
	EXPECT_EQ(chain[40], 35);  // (25 + 45) / 2
	EXPECT_EQ(chain[41], 255); // The other channels stay.
}

TEST(MergeModel, PutsTheNodesInOneMeshWithASubMeshForEachMaterial)
{
	mesh::Model model;
	mesh::Mesh triangle;
	triangle.positions = {{0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}};
	triangle.tangents = {{1.0f, 0.0f, 0.0f, 1.0f}, {1.0f, 0.0f, 0.0f, 1.0f}, {1.0f, 0.0f, 0.0f, 1.0f}};
	triangle.subMeshes = {{.indices = {0, 1, 2}}};
	model.meshes.push_back(triangle);
	// The root moves 10 on x and scales 2. Its first child moves 1 up (in the space of the root) with another
	// material. Its second child is a mirror with the material of the root.
	model.nodes.push_back({.name = "root",
	                       .translation = {10.0f, 0.0f, 0.0f},
	                       .scale = {2.0f, 2.0f, 2.0f},
	                       .mesh = mesh::MeshInstance {.mesh = 0, .materials = {0}},
	                       .children = {1, 2}});
	model.nodes.push_back(
	    {.name = "up", .translation = {0.0f, 1.0f, 0.0f}, .mesh = mesh::MeshInstance {.mesh = 0, .materials = {1}}});
	model.nodes.push_back(
	    {.name = "mirror", .scale = {-1.0f, 1.0f, 1.0f}, .mesh = mesh::MeshInstance {.mesh = 0, .materials = {0}}});
	model.roots = {0};

	const auto merged = resources::MergeModelMeshes(model);
	ASSERT_EQ(merged.mesh.positions.size(), 9u);
	ASSERT_EQ(merged.materials.size(), 2u);
	ASSERT_EQ(merged.mesh.subMeshes.size(), 2u);
	const auto material0 = merged.materials[0] == std::optional<size_t> {0} ? 0u : 1u;
	EXPECT_EQ(merged.mesh.subMeshes[material0].indices.size(), 6u);
	EXPECT_EQ(merged.mesh.subMeshes[1 - material0].indices.size(), 3u);
	EXPECT_EQ(merged.mesh.normals.size(), 9u);
	EXPECT_EQ(merged.mesh.texCoords[0].size(), 9u);

	// Each vertex is in the space of the model.
	std::vector<glm::vec3> positions;
	for (const auto& p : merged.mesh.positions)
	{
		positions.emplace_back(p[0], p[1], p[2]);
	}
	const auto has = [&positions](glm::vec3 point) {
		return std::ranges::any_of(positions, [point](glm::vec3 p) { return glm::length(p - point) < 1e-4f; });
	};
	EXPECT_TRUE(has({12.0f, 0.0f, 0.0f})); // The root.
	EXPECT_TRUE(has({12.0f, 2.0f, 0.0f})); // The child that moves up.
	EXPECT_TRUE(has({8.0f, 0.0f, 0.0f}));  // The mirror.
	for (const auto& tangent : merged.mesh.tangents)
	{
		EXPECT_TRUE(tangent[3] == 1.0f || tangent[3] == -1.0f);
	}
	EXPECT_EQ(std::ranges::count_if(merged.mesh.tangents, [](const auto& t) { return t[3] < 0.0f; }), 3);
}
