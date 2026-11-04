/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstdint>

#include <string>
#include <vector>

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

namespace moa::ecs::components
{

/// A path of the start map: a road, a footpath, a wall, a fence, a palisade or water.
struct MapPath
{
	/// The index of the record in `m_paths` of the start map, or -1 for a path that the user added.
	int32_t sourceIndex = -1;
	/// For a path that the user added: the record of the start map that the saved record copies for the keys that the
	/// editor does not change.
	int32_t templateIndex = -1;
	/// The road set of the path: an index in the `RoadSet` components under the `RoadManager` object of the scene.
	int32_t roadType = 0;
	/// The points of the path in world coordinates. The game draws a smooth curve through them.
	std::vector<glm::vec3> points;
	bool playerPath = false;
	bool constructionValid = true;
	/// How much of the path is built, in metres along the path, as the start map gives it.
	float finishedDistance = 0.0f;
	/// The length and the step that the start map gives. The editor writes them again only for a path that it does
	/// not change; for a changed path the game computes them again.
	float cachedLength = 0.0f;
	float cachedLocStep = 0.0f;
};

/// One piece of a road set along a path, in the 3D view.
struct ShapePiece
{
	uint8_t kind = 0;     ///< The kind of piece, as `RoadPiece` gives it: a straight section, a cap or an end cap.
	uint32_t variant = 0; ///< The straight section of the road set.
	glm::mat4 world {1.0f};
};

/// The shape of a path in the 3D view, as the game shows it: points on the smooth curve on the land, and the pieces
/// of its road set along it. The path shape system makes it from the path, its road set and the land.
struct PathShape
{
	/// The values that the shape comes from. When one of them changes, the system makes the shape again.
	int32_t roadType = -1;
	std::vector<glm::vec3> source;
	uint64_t landRevision = 0;
	int32_t pathIndex = -1;        ///< The position of the path in the list that the editor saves.
	std::vector<float> pieceSizes; ///< The sizes of the pieces of the road set that the shape used.

	std::vector<glm::vec3> curve;   ///< Points on the curve, at the height of the land.
	std::vector<glm::vec3> sides;   ///< The direction to the right side at each point of the curve, on the ground.
	std::vector<ShapePiece> pieces; ///< The pieces of the road set along the curve.
	glm::vec3 low {0.0f};           ///< The bounds of the curve and the pieces.
	glm::vec3 high {0.0f};
};

/// A path that the user selected.
struct SelectedPath
{
};

/// The draw mode for a new path, in the Map panel and the 3D view. The registry context keeps one. While it is active,
/// a click on the land adds a point, and Enter adds the path with one command.
struct PathDrawing
{
	bool active = false;
	int32_t roadType = 0;
	std::vector<glm::vec3> points; ///< The points so far, in world coordinates, on the land.
	std::string message;           ///< The result of the last try to add the path.
};

/// How the game shows the paths of one road set.
struct RoadTypeShape
{
	float width = 2.0f;        ///< The width of the path, in metres.
	float heightAdjust = 0.0f; ///< Metres that the game adds to the height of the pieces.
	bool water = false;        ///< The road set makes water: a stream, a pond or a lake.
	bool blocksNavigation = false;
	bool onlyWholeSections = false; ///< The game puts only whole straight pieces on the path.
	bool splatOnly = false;         ///< The game paints the land for the path and makes no mesh of pieces.
	float stepSize = 8.0f;          ///< The distance between the points of the smooth curve of the game, in metres.
	float extrudeInset = 0.0f;      ///< The pieces overlap by this length, in metres.
};

/// The names of the road sets, in the order of `MapPath::roadType`. The registry context keeps one of these.
struct RoadTypes
{
	std::vector<std::string> names;
	/// How the game shows each road set, in the same order as the names. It is empty if the fields did not read.
	std::vector<RoadTypeShape> shapes;
};

} // namespace moa::ecs::components
