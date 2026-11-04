/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstdint>

#include <optional>
#include <string>
#include <vector>

#include "GameStateWriter.h"
#include "ObjectCatalogue.h"

namespace moa::gamestate
{

/// How bad a problem is.
enum class CheckLevel : uint8_t
{
	/// The game can load the map, but the object can be lost or wrong in the game.
	Warning,
	/// The game can fail, or two objects can become one. The writer refuses some of these.
	Error,
};

/// A problem of one object that the game can refuse or change.
struct CheckIssue
{
	CheckLevel level = CheckLevel::Warning;
	ObjectKind kind = ObjectKind::Decoration;
	int32_t index = 0;  ///< The index of the object in its list of the edited state.
	bool added = false; ///< The object is new, or a copy, so the original start map does not have it.
	std::string name;   ///< The name of the object that the user sees.
	std::string message;
};

/// The ground area of the map: world x and z.
struct MapArea
{
	float minX = 0.0f;
	float minZ = 0.0f;
	float maxX = 0.0f;
	float maxZ = 0.0f;
};

/// The length of the side of one cell of a building plot, in metres.
constexpr float k_PlotCellMetres = 4.0f;

/// Find the objects of an edited start map that the game can refuse, lose or change:
/// - names and blocks that are not in the tables of the game (the game does not make these objects),
/// - set pieces and grotesque prefabs that the start map does not use,
/// - the same id, name or save id on two objects,
/// - objects outside the map area, when the area is given,
/// - buildings whose plots overlap. A plot is its cached width and height in cells, with its middle at the position.
/// The issues of the new objects come first.
[[nodiscard]] std::vector<CheckIssue> CheckMap(const EditedGameState& edited, const ObjectCatalogue& catalogue,
                                               std::optional<MapArea> area);

} // namespace moa::gamestate
