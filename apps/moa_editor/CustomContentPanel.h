/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstdint>

#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <bgfx/bgfx.h>
#include <entt/entity/entity.hpp>

#include "ContentPreview.h"

namespace moa::ecs
{
class Registry;
namespace systems
{
class CommandSystemInterface;
} // namespace systems
} // namespace moa::ecs

namespace moa::resources
{
class ResourcesInterface;
} // namespace moa::resources

namespace moa::editor
{

/// The Custom content panel: the spells (new levels of the hand powers), the sword blades and the throwables of a mod.
/// The user makes an item from a template of the game, gives it a model (a GLB file) and values, and sees the model
/// with its collider and its grip or tip in a preview. Each change is a command. File > Export as mod zip puts the
/// items into the zip as a pack; the panel can also save them to a pack folder and open a pack folder.
class CustomContentPanel
{
public:
	/// The preview renders with the bgfx view `previewView`.
	explicit CustomContentPanel(bgfx::ViewId previewView)
	    : _previewView(previewView)
	{
	}

	void Draw(ecs::Registry& registry, resources::ResourcesInterface& resources, ecs::systems::CommandSystemInterface& commands,
	          std::string& status, bool& open);

	/// The id of the pack of the custom items (also the folder name when the panel saves the pack).
	[[nodiscard]] const std::string& PackId() const { return _packId; }

private:
	void DrawToolbar(ecs::Registry& registry, resources::ResourcesInterface& resources,
	                 ecs::systems::CommandSystemInterface& commands, std::string& status);
	void DrawList(ecs::Registry& registry);
	void DrawItem(ecs::Registry& registry, resources::ResourcesInterface& resources,
	              ecs::systems::CommandSystemInterface& commands, std::string& status, entt::entity entity);
	void DrawPreview(ecs::Registry& registry, resources::ResourcesInterface& resources, entt::entity entity);
	[[nodiscard]] const std::vector<std::string>& Templates(resources::ResourcesInterface& resources, uint8_t kind);

	bgfx::ViewId _previewView;
	std::optional<ContentPreview> _preview;
	bool _previewTried = false;
	std::string _packId = "custom-content";
	std::string _openFolder;
	std::string _nameBuffer;
	entt::entity _nameEntity = entt::null;
	bool _nameActive = false;
	std::string _modelBuffer;
	entt::entity _modelEntity = entt::null;
	std::vector<std::string> _problems;
	bool _checked = false;
	std::map<uint8_t, std::vector<std::string>> _templates;
};

} // namespace moa::editor
