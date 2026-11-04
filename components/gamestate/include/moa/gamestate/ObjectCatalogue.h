/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstdint>

#include <array>
#include <functional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <moa/common/Result.h>

#include "DecorationInfo.h"
#include "GameState.h"

namespace moa::gamestate
{

/// One block that the game can build: an item of the `NGBlockInfo` text asset. Building designs and wild blocks name
/// blocks by their id.
struct BlockInfo
{
	std::string id; ///< The name that a design text uses (`m_prefabName`).
	std::string displayName;
	/// The kind of building that the block makes, for example "NGHouse" or "NGFactory". Empty for most blocks.
	std::string partType;
	std::string prefabPath; ///< The path of the prefab under the folder of the blocks.
};

/// Read the `NGBlockInfo` text asset: a JSON list of blocks.
[[nodiscard]] Result<std::vector<BlockInfo>> ParseBlockInfo(std::string_view json);

/// Return the block ids of a design text (`count|id@data|...|linkCount|links|`), in their order. A text that does not
/// have this form gives the ids that it has before the error.
[[nodiscard]] std::vector<std::string> DesignBlockIds(std::string_view design);

/// Return the ids of the base blocks that the game adds to the block table when it starts: `MABase<W>x<H>` for each
/// width and height of 1 to 5 cells, and four large bases. The text asset of the table does not have them.
[[nodiscard]] std::vector<std::string> BaseBlockIds();

/// Make the design text of one block, in the form of the wild blocks of the start map.
[[nodiscard]] std::string SingleBlockDesign(std::string_view blockId);

/// The grotesque prefabs that the game knows, in the order of its list (under `_Art/Grotesques/`).
constexpr std::array<std::string_view, 4> k_GrotesquePrefabs {"MA_Grotesque", "MA_Grotesque_Dragon", "MA_Grotesque_Griffin",
                                                              "MA_Grotesque_OakridgeCave"};

/// The kinds of map objects that the editor can add from the catalogue.
enum class ObjectKind : uint8_t
{
	Building,
	Decoration,
	NamedPoint,
	Grotesque,
	WildBlock,
	TreasurePit,
	TreasureChest,
	Farm,
};

[[nodiscard]] std::string_view ToString(ObjectKind kind);

/// One kind of object that the user can place.
struct CatalogueEntry
{
	ObjectKind kind = ObjectKind::Decoration;
	std::string name;        ///< The name that the record keeps (`m_name` or `m_prefab`). Empty for a new name.
	std::string displayName; ///< The name that the list shows.
	std::string group;       ///< A group of the list, for example "Aesthetic" or "House".
	std::string prefab;      ///< The prefab that shows the object, or the set piece of a building.
	std::string design;      ///< The design text of a building or a wild block.
	std::string content;     ///< The content of a treasure pit or a treasure chest.
	float radius = 0.0f;     ///< The radius of a farm.
	/// The record of the start map that a new record copies for the fields that the editor does not set.
	int32_t templateIndex = -1;
};

/// The objects that the game accepts in a start map, from the game's own tables, and the names that the checks use.
struct ObjectCatalogue
{
	std::vector<CatalogueEntry> entries;
	std::set<std::string, std::less<>> decorationNames; ///< The `m_name` of each row of the decoration table.
	std::set<std::string, std::less<>> blockIds;        ///< The id of each row of the block table.
	std::set<std::string, std::less<>> setPieces;       ///< The set piece prefabs that the start map uses.
	/// The grotesque prefabs of the game's list and of the start map.
	std::set<std::string, std::less<>> grotesquePrefabs;
};

/// Make the catalogue: the rows of the decoration table, the building designs and set pieces of the start map, one
/// new named point, the grotesque prefabs of the game, and the rows of the block table as wild blocks. A kind
/// with no record in the start map to copy is not in the list, because the editor writes a new record as a copy.
[[nodiscard]] ObjectCatalogue MakeObjectCatalogue(const GameState& start, std::span<const DecorationInfo> decorations,
                                                  std::span<const BlockInfo> blocks);

} // namespace moa::gamestate
