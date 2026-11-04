/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "CustomContent.h"

#if defined(MOA_CUSTOM_CONTENT)

#include <charconv>

#include <algorithm>
#include <array>
#include <format>

#include <moa_mod/objects/TypedMerge.h>

#include "ECS/Registry.h"
#include "Graphics/ModelGpu.h"
#include "Resources/MergeModel.h"

namespace moa::editor
{
namespace
{

namespace objects = moa_mod::objects;
namespace ids = resources::ids;
using ecs::components::CustomItem;

[[nodiscard]] resources::GameData* GameDataOf(resources::ResourcesInterface& resources)
{
	auto& cache = resources.GetGameData();
	const auto id = ids::k_GameData.value();
	return cache.contains(id) ? cache[id].handle().get() : nullptr;
}

[[nodiscard]] int ToInt(std::string_view text)
{
	int value = 0;
	std::from_chars(text.data(), text.data() + text.size(), value);
	return value;
}

[[nodiscard]] std::string_view TableOfKind(objects::PackKind kind)
{
	switch (kind)
	{
	case objects::PackKind::Throwable:
		return k_DecorationTable;
	case objects::PackKind::Weapon:
		return k_BlockTable;
	case objects::PackKind::Spell:
		return k_HandPowerTable;
	case objects::PackKind::Resource:
		break;
	}
	return {};
}

[[nodiscard]] std::string_view KeyOfKind(objects::PackKind kind)
{
	return kind == objects::PackKind::Weapon ? "m_prefabName" : "m_name";
}

/// Return a free name with a prefix and a number, for example "MOAR_Throwable2".
[[nodiscard]] std::string FreeName(const ecs::Registry& registry, std::string_view prefix)
{
	for (int number = 1;; ++number)
	{
		auto name = std::format("{}{}", prefix, number);
		const auto items = ecs::commands::CustomItems(registry);
		if (std::ranges::none_of(items, [&](entt::entity entity) {
			    return objects::EqualsIgnoreCase(registry.Get<CustomItem>(entity).item.name, name);
		    }))
		{
			return name;
		}
	}
}

} // namespace

entt::resource<std::vector<gamestate::KnackRow>> LoadGameTable(resources::ResourcesInterface& resources, std::string_view name)
{
	const auto id = ids::KnackTableId(name);
	auto& tables = resources.GetKnackTables();
	if (tables.contains(id))
	{
		return tables[id];
	}
	auto* gameData = GameDataOf(resources);
	if (gameData == nullptr)
	{
		return {};
	}
	auto text = resources::LoadResourceAt(resources.GetTextAssets(), id, *gameData, resources::k_ResourcesFile, name);
	if (!text)
	{
		return {};
	}
	return resources::LoadResourceAt(tables, id, *text);
}

std::optional<std::string> LoadGameTableText(resources::ResourcesInterface& resources, std::string_view name)
{
	const auto id = ids::KnackTableId(name);
	auto& texts = resources.GetTextAssets();
	if (!texts.contains(id))
	{
		auto* gameData = GameDataOf(resources);
		if (gameData == nullptr)
		{
			return std::nullopt;
		}
		if (!resources::LoadResourceAt(texts, id, *gameData, resources::k_ResourcesFile, name))
		{
			return std::nullopt;
		}
	}
	const auto& bytes = texts[id]->bytes;
	return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}

std::vector<std::string> TemplateNames(resources::ResourcesInterface& resources, objects::PackKind kind)
{
	std::vector<std::string> names;
	const auto table = LoadGameTable(resources, TableOfKind(kind));
	if (!table)
	{
		return names;
	}
	if (kind == objects::PackKind::Spell)
	{
		for (const auto power : objects::k_SpellPowers)
		{
			if (std::ranges::any_of(*table, [&](const gamestate::KnackRow& row) { return row.Get("m_name") == power; }))
			{
				names.emplace_back(power);
			}
		}
		return names;
	}
	for (const auto& row : *table)
	{
		if (kind == objects::PackKind::Weapon && row.Get("m_nGProductInfo") != objects::k_WeaponProductLine)
		{
			continue;
		}
		if (const auto name = row.Get(KeyOfKind(kind)); !name.empty())
		{
			names.emplace_back(name);
		}
	}
	std::ranges::sort(names);
	return names;
}

const gamestate::KnackRow* TemplateRow(resources::ResourcesInterface& resources, objects::PackKind kind,
                                       std::string_view templateName, int level)
{
	const auto table = LoadGameTable(resources, TableOfKind(kind));
	if (!table)
	{
		return nullptr;
	}
	const gamestate::KnackRow* best = nullptr;
	for (const auto& row : *table)
	{
		if (!objects::EqualsIgnoreCase(row.Get(KeyOfKind(kind)), templateName))
		{
			continue;
		}
		if (kind != objects::PackKind::Spell)
		{
			return &row;
		}
		// A spell copies the row of its template level, or the highest level of the game.
		const auto rowLevel = ToInt(row.Get("m_level"));
		if (level > 0 ? rowLevel == level : (best == nullptr || rowLevel > ToInt(best->Get("m_level"))))
		{
			best = &row;
		}
	}
	return best;
}

int GameLevel(resources::ResourcesInterface& resources, std::string_view power)
{
	const auto* row = TemplateRow(resources, objects::PackKind::Spell, power);
	return row == nullptr ? 0 : ToInt(row->Get("m_level"));
}

CustomItem NewCustomItem(const ecs::Registry& registry, resources::ResourcesInterface& resources, objects::PackKind kind)
{
	CustomItem result;
	auto& item = result.item;
	item.kind = kind;
	switch (kind)
	{
	case objects::PackKind::Throwable:
		item.name = FreeName(registry, "MOAR_Throwable");
		item.templateName = k_DefaultThrowableTemplate;
		item.collider = objects::ColliderMode::Mesh;
		item.values = {{"title", item.name}, {"starterPack", true}, {"onDecorationStrip", true}};
		break;
	case objects::PackKind::Weapon:
		item.name = FreeName(registry, "MOAR_Blade");
		item.templateName = k_DefaultWeaponTemplate;
		item.collider = objects::ColliderMode::Box;
		item.values = {{"title", item.name}, {"starterPack", true}};
		break;
	case objects::PackKind::Spell:
	{
		item.templateName = "Fireball";
		int level = GameLevel(resources, item.templateName);
		for (const auto entity : ecs::commands::CustomItems(registry))
		{
			const auto& other = registry.Get<CustomItem>(entity).item;
			if (other.kind == objects::PackKind::Spell && other.templateName == item.templateName)
			{
				const auto otherLevel = objects::PackValue(other, "level");
				level = std::max(level, otherLevel ? static_cast<int>(std::get<double>(*otherLevel)) : 0);
			}
		}
		level = std::max(level + 1, 2);
		item.values = {{"level", static_cast<double>(level)}};
		item.name = objects::SpellItemName(item.templateName, level);
		break;
	}
	case objects::PackKind::Resource:
		break;
	}
	item.prefab = item.name;
	return result;
}

entt::resource<resources::CustomModel> LoadCustomModel(resources::ResourcesInterface& resources, const std::string& modelFile)
{
	if (modelFile.empty())
	{
		return {};
	}
	const auto path = std::filesystem::path(std::u8string(modelFile.begin(), modelFile.end()));
	return resources::LoadResourceAt(resources.GetCustomModels(), resources::IdOf(modelFile), path);
}

const resources::RenderModel* CustomRenderModel(resources::ResourcesInterface& resources, const std::string& modelFile)
{
	const auto key = "custom:" + modelFile;
	const auto id = resources::IdOf(key);
	auto& models = resources.GetModels();
	if (models.contains(id))
	{
		return models[id].handle().get();
	}
	auto source = LoadCustomModel(resources, modelFile);
	if (!source)
	{
		return nullptr;
	}
	// The same steps as the model thread does for a prefab of the game: one merged mesh, and images with mip levels.
	auto prefab = std::make_shared<resources::PrefabModel>();
	prefab->key = key;
	prefab->model = source->model;
	prefab->merged = resources::MergeModelMeshes(prefab->model);
	for (const auto& image : prefab->model.images)
	{
		prefab->images.push_back(graphics::MakeMipImage(image));
	}
	for (const auto& material : prefab->model.materials)
	{
		for (const auto& reference : {material.baseColourTexture, material.emissiveTexture})
		{
			if (reference && reference->image < prefab->images.size())
			{
				prefab->images[reference->image].srgb = true;
			}
		}
	}
	prefab->model.meshes.clear();
	prefab->model.nodes.clear();
	prefab->model.roots.clear();
	prefab->model.images.clear();
	const resources::RenderCaches caches {
	    .meshes = resources.GetMeshes(), .materials = resources.GetMaterials(), .textures = resources.GetTextures()};
	auto cpu = resources::LoadResourceAt(resources.GetPrefabs(), id, prefab);
	auto gpu = cpu ? resources::LoadResourceAt(models, id, *cpu, caches) : entt::resource<resources::RenderModel> {};
	resources.GetPrefabs().erase(id);
	return gpu ? gpu.handle().get() : nullptr;
}

Result<resources::CustomPackSource> MakeCustomPackSource(const ecs::Registry& registry,
                                                         resources::ResourcesInterface& resources, std::string_view packId,
                                                         std::string_view packName, std::string_view version)
{
	auto entities = ecs::commands::CustomItems(registry);
	if (entities.empty())
	{
		return MakeError("there are no custom items");
	}
	std::ranges::stable_sort(entities, {},
	                         [&registry](entt::entity entity) { return registry.Get<CustomItem>(entity).item.kind; });
	resources::CustomPackSource source;
	source.pack.id = packId;
	source.pack.name = packName;
	source.pack.version = version;
	source.pack.description = "Custom content made with moa_editor";
	for (const auto entity : entities)
	{
		const auto& custom = registry.Get<CustomItem>(entity);
		resources::CustomItemModel model {.model = nullptr};
		if (objects::HasModel(custom.item.kind))
		{
			auto handle = LoadCustomModel(resources, custom.modelFile);
			if (!handle)
			{
				return MakeError("{}: the model '{}' does not load", custom.item.name, custom.modelFile);
			}
			model.model = handle.handle();
		}
		source.pack.resources.push_back(custom.item);
		source.models.push_back(std::move(model));
	}
	return source;
}

std::vector<std::string> CheckWithGameTables(resources::ResourcesInterface& resources, const objects::Pack& pack)
{
	std::vector<std::string> problems;
	const std::array packs {pack};
	const auto report = [&](const std::vector<objects::PackError>& errors) {
		for (const auto& error : errors)
		{
			problems.push_back(error.message);
		}
	};
	const auto need = [&](objects::PackKind kind) {
		return std::ranges::any_of(pack.resources, [kind](const auto& item) { return item.kind == kind; });
	};
	const auto merge = [&](objects::PackKind kind, std::string_view table, auto&& run) {
		if (!need(kind))
		{
			return;
		}
		const auto text = LoadGameTableText(resources, table);
		if (!text)
		{
			problems.push_back(std::format("the table {} of the game does not load", table));
			return;
		}
		run(*text);
	};
	merge(objects::PackKind::Throwable, k_DecorationTable, [&](const std::string& text) {
		if (auto result = objects::MergeThrowableRows(text, packs))
		{
			report(result->errors);
		}
	});
	merge(objects::PackKind::Weapon, k_BlockTable, [&](const std::string& text) {
		if (auto result = objects::MergeWeaponRows(text, packs))
		{
			report(result->errors);
		}
	});
	merge(objects::PackKind::Spell, k_HandPowerTable, [&](const std::string& powers) {
		const auto research = LoadGameTableText(resources, k_ResearchTable);
		if (!research)
		{
			problems.push_back(std::format("the table {} of the game does not load", k_ResearchTable));
			return;
		}
		if (auto result = objects::MergeSpellRows(powers, *research, packs))
		{
			report(result->errors);
		}
	});
	return problems;
}

Result<std::unique_ptr<ecs::commands::AddCustomItems>>
MakeOpenCustomPack(const ecs::Registry& registry, resources::ResourcesInterface& resources, const std::filesystem::path& folder)
{
	// Read the folder again each time, because the user can change it outside the editor.
	const auto id = resources::IdOf(folder.generic_string());
	resources.GetCustomPacks().erase(id);
	auto opened = resources::LoadResourceAt(resources.GetCustomPacks(), id, folder);
	if (!opened)
	{
		return MakeError("{} has no correct pack.json (see the log)", folder.string());
	}
	std::vector<CustomItem> items;
	for (const auto& item : opened->pack.resources)
	{
		if (item.kind == objects::PackKind::Resource)
		{
			continue;
		}
		CustomItem custom {.item = item, .modelFile = {}};
		if (item.model)
		{
			const auto path =
			    (folder / std::filesystem::path(std::u8string(item.model->begin(), item.model->end()))).u8string();
			custom.modelFile = std::string(path.begin(), path.end());
		}
		// The source model goes through the bake again, so the files of the bake do not stay in the item.
		custom.item.mesh.reset();
		custom.item.materials.clear();
		custom.item.model.reset();
		items.push_back(std::move(custom));
	}
	return ecs::commands::MakeAddCustomItems(registry, std::move(items), std::format("Open the pack {}", opened->pack.id));
}

Result<size_t> SaveCustomPack(const ecs::Registry& registry, resources::ResourcesInterface& resources,
                              const std::filesystem::path& folder, std::string_view packId)
{
	auto source = MakeCustomPackSource(registry, resources, packId, packId, "1.0.0");
	if (!source)
	{
		return source.GetError();
	}
	auto files = resources::BakeCustomPack(*source);
	if (!files)
	{
		return files.GetError();
	}
	if (auto written = resources::WriteCustomPackFolder(folder, *files); !written)
	{
		return written.GetError();
	}
	return files->size();
}

} // namespace moa::editor

#endif
