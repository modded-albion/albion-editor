/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <moa/common/Result.h>

namespace moa::gamestate
{

/// One region of the game: an item of the `ReactDistrictTable` text asset. The game finds the row of a district by
/// `districtId`, which must be the same text as the name of the district polygon (`m_name` in `MOADistricts`).
struct Region
{
	std::string id;           ///< The record id of the game's data base. Each row must have one.
	std::string districtId;   ///< `m_districtID`, for example `District4`.
	std::string name;         ///< `m_districtName`: the name that the game shows.
	std::string manufactures; ///< `m_districtManufactures`: the resources of the region, divided by commas.
	std::string flavourText;  ///< `m_districtFlavourText`.
	int32_t moneyCost = 0;    ///< `m_moneyCost`.
	int32_t legacyGemCost = 0;
	bool locked = false;      ///< `m_isDistrictLocked`, which the game keeps as the text `True` or `False`.
	std::string imageName;    ///< `m_imageName`: a sprite in `_Art/Districts/`.
	std::string unlockScript; ///< `m_regionUnlockScript`: a section of the region unlock flow script.

	bool operator==(const Region&) const = default;
};

/// Read the `ReactDistrictTable` text asset: a JSON list of regions. Numbers can be JSON numbers or texts.
[[nodiscard]] Result<std::vector<Region>> ParseRegionTable(std::string_view json);

/// A row of the table after an edit.
struct EditedRegion
{
	Region value;
	/// The index of the row in the original list, or -1 for a new row.
	int32_t sourceIndex = -1;
	/// For a new row: the index of the original row whose text the new row starts from, so that the keys that the
	/// editor does not know stay. With -1, the new row has only the keys of `Region`.
	int32_t copyOf = -1;
};

/// Write the `ReactDistrictTable` text with edited rows. The original rows must come first, in their original order;
/// a row of the original that is not in the list is deleted. New rows follow.
///
/// The writer changes only the values that are different, and keeps the form of each value: a number that was a text
/// stays a text, and the flag stays the text `True` or `False`. The other rows keep their original bytes.
[[nodiscard]] Result<std::string> WriteRegionTable(std::string_view originalJson, std::span<const EditedRegion> edited);

/// Return a new record id that no row of the list has: 24 hexadecimal digits, one more than the largest id.
[[nodiscard]] std::string NewRegionId(std::span<const Region> regions);

/// One place in a text that names an id.
struct TextReference
{
	size_t offset = 0;   ///< The position of the id in the text.
	size_t line = 0;     ///< The line of the id, from 1.
	std::string excerpt; ///< The line that holds the id, without the spaces at its ends, cut to a short length.
};

/// Find each place in a text that names an id, with no attention to case. The characters next to the id must not be
/// letters, digits or `_`, so that `District1` does not find `District14`.
[[nodiscard]] std::vector<TextReference> FindIdReferences(std::string_view text, std::string_view id);

} // namespace moa::gamestate
