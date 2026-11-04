/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#if defined(MOA_CUSTOM_CONTENT)

#include <string>

#include <moa_mod/objects/Pack.h>

namespace moa::ecs::components
{

/// One custom item that the editor makes for a mod: a spell (a new level of a hand power), a weapon part or a
/// throwable. The values are the values of the item in the pack of the mod (`pack.json`). Each item is one entity, so
/// that the commands and the undo history work on them as on the map objects.
struct CustomItem
{
	moa_mod::objects::PackResource item;
	/// The GLB file of the model on the disk, as UTF-8 text. Empty for a spell, or for an item with no model yet.
	std::string modelFile;

	[[nodiscard]] bool operator==(const CustomItem& other) const
	{
		return modelFile == other.modelFile && item.upZ == other.item.upZ && item.name == other.item.name &&
		       item.templateName == other.item.templateName && item.prefab == other.item.prefab && item.id == other.item.id &&
		       item.scale == other.item.scale && item.pivot == other.item.pivot && item.pivotPoint == other.item.pivotPoint &&
		       item.collider == other.item.collider && item.credits == other.item.credits && item.kind == other.item.kind &&
		       item.values == other.item.values && item.grip == other.item.grip;
	}
};

/// A custom item that the user selected in the custom content panel.
struct SelectedCustomItem
{
};

/// A custom item that the user removed. The entity stays, so that an undo brings it back.
struct RemovedCustomItem
{
};

} // namespace moa::ecs::components

#endif
