/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstdint>

#include <string>
#include <vector>

#include <glm/vec2.hpp>
#include <moa/gamestate/RegionTable.h>

namespace moa::ecs::components
{

/// One row of the region table (`ReactDistrictTable`): the name, the cost and the unlock script of the district with
/// the same id. The table is data of the game for all maps, not data of the start map: an export writes it to its
/// text asset. Each row is one entity, so that the commands and the undo history work on it as on the districts. A
/// row that the user added and then took back has the Removed tag.
struct RegionRow
{
	/// The index of the row in the original table, or -1 for a row that the user added.
	int32_t sourceIndex = -1;
	/// For an added row: the original row whose text the new row starts from, or -1.
	int32_t copyOf = -1;
	gamestate::Region value;
};

/// A region row that the user selected in the region panel.
struct SelectedRegion
{
};

/// A district that the user draws on the map: the corners so far, and the name that the new district gets. The registry
/// context keeps one after the user first starts to draw.
struct DistrictDrawing
{
	bool active = false; ///< The Map panel takes the clicks as corners.
	std::string name;
	bool addRegionRow = true;       ///< Also add a region row for the new district.
	std::vector<glm::vec2> corners; ///< The ground positions (x, z) of the corners, in the order of the clicks.
	std::string message;            ///< The result of the last try to add the district.
};

} // namespace moa::ecs::components
