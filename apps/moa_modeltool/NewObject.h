/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <filesystem>
#include <optional>
#include <string>

#include <moa/unityfs/AssetSet.h>
#include <moa/unitymesh/RuntimeMeshFromModel.h>
#include <moa_mod/objects/Pack.h>

namespace moa::modeltool
{

/// The settings of the command `new-object`.
struct NewObjectSettings
{
	std::filesystem::path model;  ///< The source GLB or glTF file.
	std::filesystem::path output; ///< The pack folder. Empty: `%LOCALAPPDATA%\MastersOfAlbionReforged\packs\<pack id>`.
	std::string packId;
	std::string packName;        ///< Empty: keep the name of an existing pack, else the pack id.
	std::string packDescription; ///< Empty: keep the description of an existing pack.
	std::string name;            ///< The m_name of the new resource.
	std::string templateName = "Wood";
	std::string title; ///< Empty: the name.
	std::string description;
	std::optional<float> scale;      ///< A fixed scale.
	std::optional<float> sizeMetres; ///< The length of the side `sizeAxis` in the game, in metres.
	unitymesh::SizeAxis sizeAxis = unitymesh::SizeAxis::Longest;
	std::string fitTo; ///< A GameObject of the game: the model gets the length of its longest side.
	unitymesh::RuntimeUpAxis up = unitymesh::RuntimeUpAxis::Y;
	unitymesh::RuntimePivot pivot = unitymesh::RuntimePivot::BottomCentre;
	moa_mod::objects::ColliderMode collider = moa_mod::objects::ColliderMode::Box;
	moa_mod::objects::PackCredits credits; ///< Empty fields get the values of the "asset.extras" of the GLB file.
	bool dryRun = false;
};

/// Make or change a pack: make a runtime mesh and PNG textures from the model, copy the model, and put the resource
/// into `pack.json`. The bundle gives the table of the carried resources (for a check of the merge) and the sizes of
/// the template and of `fitTo`. Return the exit code of the tool.
[[nodiscard]] int NewObject(unityfs::AssetSet& assets, const NewObjectSettings& settings);

} // namespace moa::modeltool
