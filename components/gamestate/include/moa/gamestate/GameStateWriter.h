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

#include "GameState.h"

namespace moa::gamestate
{

/// One map object to write, and the record of the original JSON that it comes from.
template <typename T>
struct EditedRecord
{
	T value;
	/// The index of the record in its list of the original JSON, or -1 for a new object.
	int32_t sourceIndex = -1;
	/// For a new object: the index of the record that it is a copy of. The writer keeps the fields of that record
	/// that the editor does not change.
	int32_t copyOf = -1;
};

/// The map objects of a GameState after an edit, in the order to write them. An object of the original JSON that is
/// not here is deleted.
struct EditedGameState
{
	std::vector<EditedRecord<Building>> buildings;
	std::vector<EditedRecord<Decoration>> decorations;
	std::vector<EditedRecord<NamedPoint>> namedPoints;
	std::vector<EditedRecord<TreasurePit>> treasurePits;
	std::vector<EditedRecord<TreasureChest>> treasureChests;
	std::vector<EditedRecord<Grotesque>> grotesques;
	std::vector<EditedRecord<WildBlock>> wildBlocks;
	std::vector<EditedRecord<Farm>> farms;
	/// The paths to write. With no value, the writer keeps `m_paths` as it is. A new path copies the keys of another
	/// record, and the writer sets each field of the path from the edit.
	std::optional<std::vector<EditedRecord<Path>>> paths;
	/// The new `m_questSaveData` text. With no value, the writer keeps the original text.
	std::optional<std::string> questSaveData;
	/// The new mana of the hand (`m_powerMana`). With no value, the writer keeps the original value.
	std::optional<float> powerMana;
};

/// Write a GameState JSON: the original JSON with the edited map objects.
///
/// The writer keeps every key and value of the original that the editor does not change, in the original order. In a
/// record, it writes a field only when the value is different from the original value. Rules for the links between
/// records:
/// - A deleted building or wild block also removes the `m_buildHelpers` items that name its id.
/// - A new building gets its own copy of the design of the building that it is a copy of (`references.RefIds`). The
///   Its `m_lastWildBlocks` is empty. Each component of the copy gets a new id above `m_highestComponentId` and above
///   each key of `m_maComponentData`, and a new saved state in `m_maComponentData`. The new state has the type and
///   block of the source state, but no saved text, so it does not copy stock or progress. `m_highestComponentId`
///   becomes the largest new id. If a component id of the source has no saved state, the copy gets no component ids,
///   and the game makes new ids when it loads the building.
/// - A new named point has no spawned group, nest or day of death (-1).
/// - A new wild block has no speed, no component ids, no plants and the flags of a new block. `m_nextWildBlockId`
///   becomes more than the id of each wild block.
/// - A new named point, grotesque, wild block or building with the name, save id or id of another one is refused.
/// - A deleted path is refused while `m_pathBreaks` or `m_pathUndo` holds items, because they refer to paths by their
///   index. The writer writes the path fields as the edit gives them; the editor decides the cached fields. A new path
///   goes after the paths of the original, so that the index of each original path stays the same.
[[nodiscard]] Result<std::string> WriteGameState(std::string_view originalJson, const EditedGameState& edited);

/// Make an EditedGameState that holds every object of a GameState with no change, in the original order.
[[nodiscard]] EditedGameState Unchanged(const GameState& state);

} // namespace moa::gamestate
