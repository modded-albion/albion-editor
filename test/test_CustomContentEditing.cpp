/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

// This test makes its own command system, so it can include the implementation.
#define LOCATOR_IMPLEMENTATIONS

#if defined(MOA_CUSTOM_CONTENT)

#include <cstddef>

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include <gtest/gtest.h>
#include <moa/gltf/Gltf.h>
#include <moa/mesh/Model.h>
#include <moa/unitymesh/RuntimeMesh.h>
#include <moa_mod/objects/Pack.h>
#include <moa_mod/objects/TemplatePlan.h>

#include "ECS/Commands/CustomContentCommands.h"
#include "ECS/Components/CustomContent.h"
#include "ECS/Registry.h"
#include "ECS/Systems/Implementations/CommandSystem.h"
#include "Resources/CustomPack.h"

using namespace moa;
namespace objects = moa_mod::objects;
using ecs::components::CustomItem;

namespace
{

/// A cube of 2 x 4 x 2 units around the origin, with one material and normals, as GLB bytes.
std::vector<std::byte> CubeGlb()
{
	mesh::Mesh cube;
	cube.name = "Cube";
	cube.positions = {{-1.0f, -2.0f, -1.0f}, {1.0f, -2.0f, -1.0f}, {1.0f, 2.0f, -1.0f}, {-1.0f, 2.0f, -1.0f},
	                  {-1.0f, -2.0f, 1.0f},  {1.0f, -2.0f, 1.0f},  {1.0f, 2.0f, 1.0f},  {-1.0f, 2.0f, 1.0f}};
	cube.texCoords[0] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}, {0, 0}, {1, 0}, {1, 1}, {0, 1}};
	cube.subMeshes = {
	    {{0, 2, 1, 0, 3, 2, 4, 5, 6, 4, 6, 7, 0, 4, 7, 0, 7, 3, 1, 2, 6, 1, 6, 5, 3, 7, 6, 3, 6, 2, 0, 1, 5, 0, 5, 4}}};
	mesh::Model model;
	model.meshes.push_back(std::move(cube));
	model.materials.resize(1);
	model.materials[0].name = "Stone";
	mesh::Node node;
	node.name = "Cube";
	node.mesh = mesh::MeshInstance {.mesh = 0, .materials = {0}};
	model.nodes = {node};
	model.roots = {0};
	auto bytes = gltf::WriteModelGlb(model);
	EXPECT_TRUE(bytes) << bytes.GetError().message;
	return bytes ? *bytes : std::vector<std::byte> {};
}

/// A folder for the files of one test, removed at the end.
struct TempFolder
{
	std::filesystem::path path;
	explicit TempFolder(std::string_view name)
	    : path(std::filesystem::temp_directory_path() / std::format("moa-custom-{}", name))
	{
		std::filesystem::remove_all(path);
		std::filesystem::create_directories(path);
	}
	~TempFolder() { std::filesystem::remove_all(path); }
};

CustomItem Throwable(std::string name)
{
	CustomItem custom;
	custom.item.kind = objects::PackKind::Throwable;
	custom.item.name = custom.item.prefab = std::move(name);
	custom.item.templateName = "MA_Throwable_Boulder1";
	custom.item.collider = objects::ColliderMode::Mesh;
	custom.item.values = {{"title", std::string("Rock")}, {"mass", 300.0}};
	return custom;
}

} // namespace

TEST(CustomContentEditing, AddChangeAndRemoveAreUndoable)
{
	ecs::Registry registry;
	ecs::systems::CommandSystem commands(registry);
	auto add = ecs::commands::MakeAddCustomItems(registry, {Throwable("MOAR_Rock")}, "Add a throwable");
	ASSERT_TRUE(add) << add.GetError().message;
	commands.Execute(std::move(*add));
	auto items = ecs::commands::CustomItems(registry);
	ASSERT_EQ(items.size(), 1u);
	const auto rock = items[0];

	// The same name, with another case, is refused.
	EXPECT_FALSE(ecs::commands::MakeAddCustomItems(registry, {Throwable("moar_rock")}, "Add"));

	// The frames of one edit join into one command; a bad value is refused.
	for (const double mass : {310.0, 320.0})
	{
		auto after = registry.Get<CustomItem>(rock);
		after.item.values[1].second = mass;
		auto change = ecs::commands::MakeChangeCustomItem(registry, rock, after, 9);
		ASSERT_TRUE(change) << change.GetError().message;
		commands.Execute(std::move(*change));
	}
	commands.EndMerge();
	auto bad = registry.Get<CustomItem>(rock);
	bad.item.values[1].second = 0.0;
	auto refused = ecs::commands::MakeChangeCustomItem(registry, rock, bad, 0);
	ASSERT_FALSE(refused);
	EXPECT_NE(refused.GetError().message.find("mass"), std::string::npos) << refused.GetError().message;
	EXPECT_EQ(commands.Descriptions().size(), 2u);
	EXPECT_EQ(std::get<double>(registry.Get<CustomItem>(rock).item.values[1].second), 320.0);

	// A new name moves the prefab with it.
	auto renamed = registry.Get<CustomItem>(rock);
	renamed.item.name = "MOAR_Stone";
	auto rename = ecs::commands::MakeChangeCustomItem(registry, rock, renamed, 0);
	ASSERT_TRUE(rename) << rename.GetError().message;
	commands.Execute(std::move(*rename));
	EXPECT_EQ(registry.Get<CustomItem>(rock).item.prefab, "MOAR_Stone");

	auto remove = ecs::commands::MakeRemoveCustomItem(registry, rock);
	ASSERT_TRUE(remove);
	commands.Execute(std::move(*remove));
	EXPECT_TRUE(ecs::commands::CustomItems(registry).empty());
	EXPECT_FALSE(ecs::commands::MakeRemoveCustomItem(registry, rock));

	commands.Undo();
	EXPECT_EQ(ecs::commands::CustomItems(registry).size(), 1u);
	commands.Undo();
	commands.Undo();
	EXPECT_EQ(std::get<double>(registry.Get<CustomItem>(rock).item.values[1].second), 300.0);
	commands.Undo();
	EXPECT_TRUE(ecs::commands::CustomItems(registry).empty());
	commands.Redo();
	EXPECT_EQ(ecs::commands::CustomItems(registry), std::vector {rock});
}

TEST(CustomContentEditing, ASpellTakesTheNameOfItsPowerAndLevel)
{
	ecs::Registry registry;
	CustomItem spell;
	spell.item.kind = objects::PackKind::Spell;
	spell.item.templateName = "Fireball";
	spell.item.name = spell.item.prefab = "Fireball6";
	spell.item.values = {{"level", 6.0}, {"manaCost", 60.0}};
	auto add = ecs::commands::MakeAddCustomItems(registry, {spell}, "Add a spell");
	ASSERT_TRUE(add) << add.GetError().message;
	add.Value()->Do(registry);
	const auto entity = ecs::commands::CustomItems(registry).at(0);

	auto after = spell;
	after.item.templateName = "Lightning";
	after.item.values[0].second = 7.0;
	auto change = ecs::commands::MakeChangeCustomItem(registry, entity, after, 0);
	ASSERT_TRUE(change) << change.GetError().message;
	change.Value()->Do(registry);
	EXPECT_EQ(registry.Get<CustomItem>(entity).item.name, "Lightning7");

	after.item.templateName = "Icebolt";
	EXPECT_FALSE(ecs::commands::MakeChangeCustomItem(registry, entity, after, 0));
}

TEST(CustomContentEditing, BakesAPackThatTheModReads)
{
	const TempFolder folder("bake");
	const auto glbPath = folder.path / "rock.glb";
	{
		const auto bytes = CubeGlb();
		std::ofstream stream(glbPath, std::ios::binary);
		stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
	}
	auto model = resources::ReadCustomModel(glbPath);
	ASSERT_TRUE(model) << model.GetError().message;
	EXPECT_EQ(model->vertices, 8u);
	EXPECT_EQ(model->triangles, 12u);
	EXPECT_FLOAT_EQ(model->boundsMax[1] - model->boundsMin[1], 4.0f);

	auto rock = Throwable("MOAR_Rock").item;
	rock.scale = 0.5f;
	rock.grip = std::array {0.0f, 2.0f, 0.0f};
	objects::PackResource spell;
	spell.kind = objects::PackKind::Spell;
	spell.templateName = "Fireball";
	spell.name = spell.prefab = "Fireball6";
	spell.values = {{"level", 6.0}};
	resources::CustomPackSource source;
	source.pack = objects::Pack {
	    .folder = {}, .id = "kit", .name = "Kit", .version = "1.0.0", .description = {}, .resources = {rock, spell}};
	source.models = {{.model = std::make_shared<resources::CustomModel>(std::move(*model))}, {}};

	auto files = resources::BakeCustomPack(source);
	ASSERT_TRUE(files) << files.GetError().message;
	ASSERT_GE(files->size(), 3u);
	EXPECT_EQ(files->front().path, "pack.json");
	const std::string text(reinterpret_cast<const char*>(files->front().bytes.data()), files->front().bytes.size());
	auto pack = objects::ParsePack(text);
	ASSERT_TRUE(pack) << pack.GetError().message << "\n" << text;
	ASSERT_EQ(pack->resources.size(), 2u);
	const auto& baked = pack->resources[0];
	EXPECT_EQ(baked.mesh, "models/MOAR_Rock.moamesh");
	EXPECT_EQ(baked.model, "models/MOAR_Rock.glb");
	EXPECT_FLOAT_EQ(baked.scale, 0.5f);
	EXPECT_EQ(baked.grip, rock.grip);
	ASSERT_EQ(baked.materials.size(), 1u);

	// The mod reads the mesh with its own reader: the bottom of the cube is at the pivot, in the units of the model.
	const auto read = [&](const std::string& path) -> Result<std::vector<std::byte>> {
		const auto found = std::ranges::find(*files, path, &resources::CustomPackFile::path);
		if (found == files->end())
		{
			return MakeError("no file {}", path);
		}
		return found->bytes;
	};
	auto loaded = objects::LoadResourceModel(baked, read);
	ASSERT_TRUE(loaded) << loaded.GetError().message;
	EXPECT_EQ(loaded->mesh.vertices.size(), 8u);
	EXPECT_NEAR(loaded->mesh.boundsCentre[1] - loaded->mesh.boundsExtents[1], 0.0f, 1.0e-5f);
	EXPECT_NEAR(loaded->mesh.boundsExtents[1], 2.0f, 1.0e-5f);

	// The folder writer replaces a folder as a whole.
	const auto packFolder = folder.path / "kit";
	ASSERT_TRUE(resources::WriteCustomPackFolder(packFolder, *files));
	EXPECT_TRUE(std::filesystem::exists(packFolder / "models" / "MOAR_Rock.moamesh"));
	auto opened = resources::CustomPackLoader {}(packFolder);
	ASSERT_TRUE(opened);
	EXPECT_EQ(opened->pack.id, "kit");

	// An item with no model, and a carried resource, are refused.
	source.models[0].model = nullptr;
	EXPECT_FALSE(resources::BakeCustomPack(source));
}

#endif
