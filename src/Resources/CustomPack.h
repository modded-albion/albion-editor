/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

// The custom content of the editor: the models of the items (glTF binary files) and the packs that carry the items to
// the mod loader (`pack.json`). Only the desktop builds have this part, because
// the browser build has no glTF reader (`MOA_CUSTOM_CONTENT`).

#if defined(MOA_CUSTOM_CONTENT)

#include <cstddef>

#include <array>
#include <filesystem>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <moa/common/Result.h>
#include <moa/mesh/Model.h>
#include <moa_mod/objects/Pack.h>

namespace moa::resources
{

/// The largest model file that the editor reads.
constexpr uintmax_t k_MaxCustomModelBytes = 256ull * 1024 * 1024;

/// A model of a custom item, read from a GLB file in the space of the game.
struct CustomModel
{
	std::filesystem::path path;
	std::vector<std::byte> bytes; ///< The GLB file. It goes into the pack as the source model.
	mesh::Model model;
	/// The text values of the "asset" object of the file (the attribution that Sketchfab writes).
	std::map<std::string, std::string> info;
	std::array<float, 3> boundsMin {0.0f, 0.0f, 0.0f}; ///< The bounds of all the meshes, before the scale.
	std::array<float, 3> boundsMax {0.0f, 0.0f, 0.0f};
	size_t vertices = 0;
	size_t triangles = 0;
};

/// Read a GLB file into a custom model. Return an error if the file cannot be read, is too large, or is not a glTF
/// binary file with meshes.
[[nodiscard]] Result<CustomModel> ReadCustomModel(const std::filesystem::path& path);

/// Read a GLB file for the custom model cache.
struct CustomModelLoader
{
	using result_type = std::shared_ptr<CustomModel>;

	result_type operator()(const std::filesystem::path& path) const;
	/// Keep a model that is already in memory (tests use this).
	result_type operator()(CustomModel model) const { return std::make_shared<CustomModel>(std::move(model)); }
};

/// A pack that the editor read from a folder: the pack and its folder.
struct CustomPackFolder
{
	std::filesystem::path folder;
	moa_mod::objects::Pack pack;
};

/// Read the `pack.json` of a pack folder for the pack cache.
struct CustomPackLoader
{
	using result_type = std::shared_ptr<CustomPackFolder>;

	result_type operator()(const std::filesystem::path& folder) const;
};

/// The model of one item of a pack that the editor makes.
struct CustomItemModel
{
	std::shared_ptr<const CustomModel> model; ///< Null for an item with no model (a spell).
};

/// The input of a pack that the editor makes: the pack with its items, and the model of each item (at the same index).
struct CustomPackSource
{
	moa_mod::objects::Pack pack;
	std::vector<CustomItemModel> models;
};

/// One file of a pack, with its path in the pack folder.
struct CustomPackFile
{
	std::string path;
	std::vector<std::byte> bytes;
};

/// The name of the folder of the editor's pack in a mod zip: `packs/<k_CustomPackFolder>/`.
constexpr std::string_view k_CustomPackFolder = "custom";

/// Make the files of a pack: for each item with a model, the source GLB (`models/<name>.glb`), the runtime mesh with
/// the scale and the pivot of the item (`models/<name>.moamesh`) and the PNG textures of each material; then
/// `pack.json`, which names them. The function checks the result with the parser of the mod. Return an error if a model
/// does not make a mesh or the pack is not correct.
[[nodiscard]] Result<std::vector<CustomPackFile>> BakeCustomPack(const CustomPackSource& source);

/// Write the files of a pack into a folder, through a temporary folder next to it, so that a failure keeps the old
/// folder.
[[nodiscard]] Result<void> WriteCustomPackFolder(const std::filesystem::path& folder, std::span<const CustomPackFile> files);

} // namespace moa::resources

#endif
