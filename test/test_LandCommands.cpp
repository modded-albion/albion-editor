/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

// This test makes its own command system, so it can include the implementation.
#define LOCATOR_IMPLEMENTATIONS

#include <memory>
#include <vector>

#include <gtest/gtest.h>
#include <moa/terrain/Heightfield.h>
#include <moa/terrain/LandBrush.h>

#include "ECS/Commands/LandCommands.h"
#include "ECS/Components/Editing.h"
#include "ECS/Components/Land.h"
#include "ECS/Components/MapObject.h"
#include "ECS/Components/Transform.h"
#include "ECS/Registry.h"
#include "ECS/Systems/Implementations/CommandSystem.h"

using namespace moa;
using namespace moa::ecs;

namespace
{
/// A registry with a flat land of 33 x 33 samples, 1 m apart, at height 10 m.
void AddLand(Registry& registry)
{
	registry.Context().insert_or_assign(components::LandHeights {
	    .heights = terrain::Heightfield(33, {0.0f, 0.0f}, {1.0f, 1.0f}, std::vector<float>(33 * 33, 10.0f)),
	    .heightScale = 100.0f,
	    .baseHeight = 0.0f,
	    .dirty = {},
	    .revision = 0});
}

entt::entity AddObject(Registry& registry, glm::vec3 position)
{
	const auto entity = registry.Create();
	registry.Assign<components::MapObject>(entity, components::MapObject {.kind = components::MapObjectKind::Decoration});
	registry.Assign<components::Transform>(entity, components::Transform {.position = position});
	return entity;
}

/// Raise the land around (16, 16) with one stroke, as the 3D view does.
terrain::HeightChange Stroke(Registry& registry)
{
	auto& land = registry.Context().get<components::LandHeights>();
	terrain::StrokeRecorder stroke;
	stroke.Begin(land.heights);
	const terrain::Brush brush {.mode = terrain::BrushMode::Raise, .radius = 4.0f, .strength = 1.0f, .falloff = 0.0f};
	const auto rect = terrain::BrushRect(land.heights, 16.0f, 16.0f, brush.radius);
	stroke.Save(land.heights, rect);
	terrain::ApplyBrush(land.heights, brush, 16.0f, 16.0f, 0.1f);
	land.MarkChanged(rect);
	auto change = stroke.Finish(land.heights);
	EXPECT_TRUE(change.has_value());
	return std::move(*change);
}
} // namespace

TEST(LandCommands, UndoAndRedoAStroke)
{
	Registry registry;
	AddLand(registry);
	systems::CommandSystem history(registry);
	auto change = Stroke(registry);
	auto& land = registry.Context().get<components::LandHeights>();
	land.dirty = {};
	const float raised = land.heights.Sample(16, 16);
	ASSERT_GT(raised, 10.0f);

	history.Execute(std::make_unique<commands::ChangeLand>("Raise the land", std::move(change)));
	EXPECT_EQ(land.heights.Sample(16, 16), raised);
	ASSERT_TRUE(history.Undo());
	EXPECT_EQ(land.heights.Sample(16, 16), 10.0f);
	EXPECT_EQ(land.dirty, (terrain::GridRect {.column = 13, .row = 13, .width = 7, .height = 7}));
	ASSERT_TRUE(history.Redo());
	EXPECT_EQ(land.heights.Sample(16, 16), raised);
	EXPECT_EQ(history.Descriptions().back(), "Raise the land");
}

TEST(LandCommands, NoUndoOrRedoDuringAStroke)
{
	Registry registry;
	AddLand(registry);
	systems::CommandSystem history(registry);
	history.Execute(std::make_unique<commands::ChangeLand>("Raise the land", Stroke(registry)));
	history.EndMerge();
	ASSERT_TRUE(history.CanUndo());

	// A new stroke starts: the history waits until it ends.
	registry.Context().emplace<components::ActionInProgress>();
	EXPECT_FALSE(history.CanUndo());
	EXPECT_FALSE(history.Undo());
	EXPECT_EQ(history.Position(), 1u);
	registry.Context().erase<components::ActionInProgress>();
	ASSERT_TRUE(history.Undo());
	registry.Context().emplace<components::ActionInProgress>();
	EXPECT_FALSE(history.CanRedo());
	EXPECT_FALSE(history.Redo());
	registry.Context().erase<components::ActionInProgress>();
	EXPECT_TRUE(history.Redo());
}

TEST(LandCommands, KeepsObjectsOnTheLand)
{
	Registry registry;
	AddLand(registry);
	const auto onLand = AddObject(registry, {16.0f, 10.2f, 16.0f});
	const auto high = AddObject(registry, {16.5f, 20.0f, 16.0f});
	const auto away = AddObject(registry, {2.0f, 10.0f, 2.0f});
	const auto removed = AddObject(registry, {16.0f, 10.0f, 16.5f});
	registry.Assign<components::Removed>(removed);

	auto change = Stroke(registry);
	const auto& land = registry.Context().get<components::LandHeights>();
	auto objects = commands::KeepObjectsOnLand(registry, land.heights, change.before, 0.5f);
	ASSERT_EQ(objects.size(), 1u);
	EXPECT_EQ(objects[0].entity, onLand);
	const float rise = land.heights.HeightAt(16.0f, 16.0f) - 10.0f;

	systems::CommandSystem history(registry);
	history.Execute(std::make_unique<commands::ChangeLand>("Raise the land", std::move(change), std::move(objects)));
	EXPECT_FLOAT_EQ(registry.Get<components::Transform>(onLand).position.y, 10.2f + rise);
	EXPECT_EQ(registry.Get<components::Transform>(high).position.y, 20.0f);
	EXPECT_EQ(registry.Get<components::Transform>(away).position.y, 10.0f);
	ASSERT_TRUE(history.Undo());
	EXPECT_FLOAT_EQ(registry.Get<components::Transform>(onLand).position.y, 10.2f);
}

TEST(LandCommands, WriteWithoutLandDoesNothing)
{
	Registry registry;
	commands::WriteLand(registry, {.rect = {.column = 0, .row = 0, .width = 1, .height = 1}, .heights = {5.0f}});
	EXPECT_FALSE(registry.Context().contains<components::LandHeights>());
}
