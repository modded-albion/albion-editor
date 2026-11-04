/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#if defined(MOA_CUSTOM_CONTENT)

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <entt/entity/entity.hpp>
#include <moa/common/Result.h>
#include <moa/gamestate/KnackTable.h>

#include "ECS/Commands/CustomContentCommands.h"
#include "ECS/Components/CustomContent.h"
#include "Resources/ResourcesInterface.h"

namespace moa::ecs
{
class Registry;
} // namespace moa::ecs

namespace moa::editor
{

/// The game tables that the custom items copy, and the names of their template rows.
inline constexpr std::string_view k_DecorationTable = "NGDecorationInfo";
inline constexpr std::string_view k_BlockTable = "NGBlockInfo";
inline constexpr std::string_view k_HandPowerTable = "MAHandPowerInfo";
inline constexpr std::string_view k_ResearchTable = "MAResearchInfo";
/// The default templates: a solid throwable and a sword blade.
inline constexpr std::string_view k_DefaultThrowableTemplate = "MA_Throwable_Boulder1";
inline constexpr std::string_view k_DefaultWeaponTemplate = "Weapon_Blade_Sword_A";
/// The parts of the sword that the preview puts around a new blade: a pommel, a grip and a crossguard, as in the design
/// of the gift "RL_Swords Pack".
inline constexpr std::array<std::string_view, 3> k_SwordParts {"Weapon_Pummel_A", "Weapon_Handle_A", "Weapon_Hilt_A"};

/// Load a Knack table of the game through the TextAsset cache and the table cache, or return an empty handle.
[[nodiscard]] entt::resource<std::vector<gamestate::KnackRow>> LoadGameTable(resources::ResourcesInterface& resources,
                                                                             std::string_view name);

/// Load the text of a table of the game through the TextAsset cache, or return nothing.
[[nodiscard]] std::optional<std::string> LoadGameTableText(resources::ResourcesInterface& resources, std::string_view name);

/// The template rows that a kind of item can copy: the throwable decorations, the weapon parts of the blades drawer, or
/// the hand powers. Each item is the key of a row.
[[nodiscard]] std::vector<std::string> TemplateNames(resources::ResourcesInterface& resources, moa_mod::objects::PackKind kind);

/// Return the row of a template, or null.
[[nodiscard]] const gamestate::KnackRow* TemplateRow(resources::ResourcesInterface& resources, moa_mod::objects::PackKind kind,
                                                     std::string_view templateName, int level = 0);

/// The highest level of a hand power in the game table, or 0.
[[nodiscard]] int GameLevel(resources::ResourcesInterface& resources, std::string_view power);

/// Make a new item of a kind with a free name and the default template. A spell gets the next free level of Fireball.
[[nodiscard]] ecs::components::CustomItem NewCustomItem(const ecs::Registry& registry, resources::ResourcesInterface& resources,
                                                        moa_mod::objects::PackKind kind);

/// Load the model of an item through the custom model cache, or return an empty handle.
[[nodiscard]] entt::resource<resources::CustomModel> LoadCustomModel(resources::ResourcesInterface& resources,
                                                                     const std::string& modelFile);

/// Put the model of an item on the GPU through the prefab and model caches, one time, and return it. Return null if
/// the model does not load.
[[nodiscard]] const resources::RenderModel* CustomRenderModel(resources::ResourcesInterface& resources,
                                                              const std::string& modelFile);

/// Make the input of the pack of the custom items: each item that is not removed, with its model from the cache.
/// Return an error if there are no items, or if the model of an item does not load.
[[nodiscard]] Result<resources::CustomPackSource> MakeCustomPackSource(const ecs::Registry& registry,
                                                                       resources::ResourcesInterface& resources,
                                                                       std::string_view packId, std::string_view packName,
                                                                       std::string_view version);

/// Check the custom items against the tables of the game: do the merges of the mod, and return the problems (empty if
/// the mod will add every item).
[[nodiscard]] std::vector<std::string> CheckWithGameTables(resources::ResourcesInterface& resources,
                                                           const moa_mod::objects::Pack& pack);

/// Read a pack folder through the pack cache, and make a command that adds its typed items. The model of each item is
/// its source GLB in the folder. Carried resources stay out (the model tool makes them).
[[nodiscard]] Result<std::unique_ptr<ecs::commands::AddCustomItems>>
MakeOpenCustomPack(const ecs::Registry& registry, resources::ResourcesInterface& resources,
                   const std::filesystem::path& folder);

/// Write the pack of the custom items into a folder (for example the development folder of the packs). Return the
/// count of files.
[[nodiscard]] Result<size_t> SaveCustomPack(const ecs::Registry& registry, resources::ResourcesInterface& resources,
                                            const std::filesystem::path& folder, std::string_view packId);

} // namespace moa::editor

#endif
