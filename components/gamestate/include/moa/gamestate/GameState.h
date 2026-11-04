/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstdint>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <moa/common/Result.h>

namespace moa::gamestate
{

struct Vec2
{
	float x = 0.0f;
	float y = 0.0f;
};

struct Vec3
{
	float x = 0.0f;
	float y = 0.0f;
	float z = 0.0f;
};

/// A building of `m_buildings`. The game keeps only the ground position (x, z).
struct Building
{
	int32_t id = 0;
	std::string name;
	std::string title;
	std::string setPiecePrefab;
	std::string design; ///< The design text of the `GameState_Design` that `m_buildingDesign` points to.
	float x = 0.0f;
	float z = 0.0f;
	float direction = 0.0f;  ///< The value as the game keeps it. It can be more than 360.
	float plantLevel = 0.0f; ///< How far plants have grown over the building: 0 none, 1 fully.
	/// The size of the plot of the building in cells of 4 metres, as the game keeps it. 0 for a set piece.
	int32_t cachedWidth = 0;
	int32_t cachedHeight = 0;
};

struct Decoration
{
	std::string name;
	std::string displayName;
	Vec3 position;
	Vec3 rotation; ///< Euler angles in degrees.
	Vec3 scale {1.0f, 1.0f, 1.0f};
	float health = 1.0f;
	int32_t impactCount = 0;
	/// 0 is Default, 1 is Free, 2 is Locked (the `LockedInPlaceState` of the game).
	int32_t lockedInPlaceState = 1;
	/// The reference id of `m_derrivedState`; -2 is no reference.
	int64_t derivedStateRid = -2;
};

/// Return the index of the decoration record that a new decoration of this prefab copies when the editor saves it.
/// The best record has the same name and no state of its own (no derived state, full health, no impacts, free);
/// the next best is any record with no state of its own. Return -1 if the start map has no decorations.
[[nodiscard]] int32_t DecorationTemplateIndex(const std::vector<Decoration>& decorations, std::string_view name);

/// A named point. The game keeps only the ground position: x is the world x, and y is the world z.
struct NamedPoint
{
	std::string name;
	Vec2 position;
	float yRotation = 0.0f;
	std::string subScene;
};

struct TreasurePit
{
	Vec3 position;
	float rotation = 0.0f;
	std::string content;
	std::string prefab;
};

struct TreasureChest
{
	Vec3 position;
	float rotation = 0.0f;
	std::string content;
	std::string prefab;
	bool open = false;
};

struct Grotesque
{
	std::string prefab;
	std::string saveId;
	Vec3 position;
	float rotation = 0.0f;
	bool destroyed = false;
};

struct WildBlock
{
	int32_t id = 0;
	std::string design;
	Vec3 position;
	Vec3 rotation;
	float plantLevel = 0.0f; ///< How far plants have grown over the block: 0 none, 1 fully.
};

struct Farm
{
	Vec3 position;
	float radius = 0.0f;
};

/// A path of `m_paths`: a road, a footpath, a wall, a fence, a palisade or water. The game draws it through its points
/// with the road set of its type.
struct Path
{
	/// The index of the road set in the `RoadSet` components under the `RoadManager` object of the scene, in the order
	/// of the hierarchy (0 is `Fence`). A negative value n means the road set -n-1.
	int32_t roadType = 0;
	std::vector<Vec3> points;
	bool playerPath = false;
	bool constructionValid = true;
	int32_t cachedIndex = 0;       ///< The index of the path in `m_paths`.
	float finishedDistance = 0.0f; ///< How much of the path is built, in metres along the path.
	float cachedLength = 0.0f;     ///< The length of the smooth curve. The game computes it again when it is 0.
	float cachedLocStep = 0.0f;    ///< 0.8 divided by the length. The game sets it with the length.
};

/// The map objects of a `GameState` in the JSON form of the game (a save or a seed such as `seedmoa`).
struct GameState
{
	int32_t version = 0;
	std::vector<Building> buildings;
	std::vector<Decoration> decorations;
	std::vector<NamedPoint> namedPoints;
	std::vector<TreasurePit> treasurePits;
	std::vector<TreasureChest> treasureChests;
	std::vector<Grotesque> grotesques;
	std::vector<WildBlock> wildBlocks;
	std::vector<Farm> farms;
	std::vector<Path> paths;
	/// The saved state of the quests (`m_questSaveData`), in the text form of the game's serializer. `QuestSave.h`
	/// reads it.
	std::string questSaveData;
	/// The mana of the hand (`m_powerMana`), if the GameState has it.
	std::optional<float> powerMana;
	/// The id that the game gives to the next wild block (`m_nextWildBlockId`).
	int32_t nextWildBlockId = 0;
	/// The keys of the trees of the land that the player removed (`m_terrainPopulationState.m_deletes`). See
	/// `PopulationKey`.
	std::vector<int32_t> populationDeletes;
	/// The number of records in `m_roadPieces`. The game keeps no data in them: the roads are paths.
	size_t roadPieces = 0;
};

/// The key that the game keeps for a removed tree of the land: the world position in steps of 0.1 metres, z in the
/// high 16 bits and x in the low 16 bits.
[[nodiscard]] int32_t PopulationKey(float x, float z);

/// One edge between two district vertices. A district index of -1 means the edge of the map.
struct DistrictEdge
{
	int32_t vertex1 = 0;
	int32_t vertex2 = 0;
	int32_t district1 = -1;
	int32_t district2 = -1;
	/// The unit normal of the edge on the side of `district1`: the direction from vertex 1 to vertex 2, turned a
	/// quarter turn to the left or to the right.
	Vec2 perpendicular;
};

struct District
{
	std::string name;
	std::vector<int32_t> edges; ///< Indices into `DistrictMap::edges`, in no particular order.
};

/// The districts of the map (the `MOADistricts` TextAsset). Vertices are ground positions: x is the world x, and y
/// is the world z.
struct DistrictMap
{
	std::vector<Vec2> vertices;
	std::vector<DistrictEdge> edges;
	std::vector<District> districts;
};

/// Read the map objects of a GameState JSON text. Keys that the parser does not know stay out.
[[nodiscard]] Result<GameState> ParseGameState(std::string_view json);

/// Read a districts JSON text. Every edge and vertex index must be inside its list.
[[nodiscard]] Result<DistrictMap> ParseDistricts(std::string_view json);

} // namespace moa::gamestate
