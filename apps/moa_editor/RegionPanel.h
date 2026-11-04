/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <array>
#include <string>
#include <vector>

#include <entt/entity/entity.hpp>

#include "Editor/RegionReferences.h"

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

/// The Regions panel: the rows of the region table (`ReactDistrictTable`) with the colour of their districts on the
/// Map panel. The user changes the name, the costs, the lock flag and the unlock script of a region with commands,
/// opens the unlock script section in the Scripts panel, finds what names a district, draws a new district and
/// deletes a district. It lists the gifts and decisions whose statements name the region, and changes their region. The region
/// table is data of the game for all maps: an export writes it to its text asset.
class RegionPanel
{
public:
	void Draw(ecs::Registry& registry, resources::ResourcesInterface& resources, ecs::systems::CommandSystemInterface& commands,
	          std::string& status, bool& open, bool& showScripts);

private:
	void DrawList(ecs::Registry& registry);
	void DrawRegion(ecs::Registry& registry, resources::ResourcesInterface& resources,
	                ecs::systems::CommandSystemInterface& commands, std::string& status, bool& showScripts, entt::entity row);
	void DrawDistrict(ecs::Registry& registry, resources::ResourcesInterface& resources,
	                  ecs::systems::CommandSystemInterface& commands, std::string& status, entt::entity district);
	void DrawNewDistrict(ecs::Registry& registry);
	/// Show the fields of the game tables that name the region (gifts that unlock it, for example), and let the user
	/// change the region that each one names.
	void DrawTableLinks(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands, std::string& status,
	                    bool& showScripts, entt::entity row);

	/// Find what names the district, in the game data and in the registry.
	void FindReferences(ecs::Registry& registry, resources::ResourcesInterface& resources, entt::entity district);

	/// The district of the last search of references, and what the search found.
	entt::entity _referencesOf = entt::null;
	std::vector<DistrictReference> _references;
	bool _confirmDelete = false; ///< The user asked to delete the district of the search, and it has references.
	std::string _newName;
	bool _newNameSet = false;
};

} // namespace moa::editor
