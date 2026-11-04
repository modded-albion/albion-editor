/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <array>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <moa/common/Result.h>

namespace moa::gamestate
{

/// The number fields of a hand power, in the order of `k_HandPowerFieldKeys`.
enum class HandPowerField : uint8_t
{
	BaseDamage,
	MinDamage,
	NumOfHits,
	KnockbackPower,
	PerChainDamageModifier,
	AoeRadius,
	AttackWidth,
	AttackLength,
	BonusAttackChance,
	TickSpeed,
	ManaCost,
	ManaCostPerSecond,
	BaseCooldownTime,
};

/// The keys of the number fields in the `MAHandPowerInfo` text.
constexpr std::array<std::string_view, 13> k_HandPowerFieldKeys {
    "m_baseDamage", "m_minDamage",         "m_numOfHits",        "m_knockbackPower",    "m_perChainDamageModifier",
    "m_aoeRadius",  "m_attackWidth",       "m_attackLength",     "m_bonusAttackChance", "m_tickSpeed",
    "m_manaCost",   "m_manaCostPerSecond", "m_baseCooldownTime",
};

/// One level of one hand power (a spell of the player's hand): an item of the `MAHandPowerInfo` text asset.
struct HandPower
{
	std::string id;      ///< The record id of the game's data base. It does not change.
	std::string indexer; ///< The name and the level, for example `Fireball2`.
	std::string name;    ///< The power, for example `Fireball`.
	int32_t level = 0;
	std::string title;
	std::string description;
	std::string targetAnimOverride;
	/// The number fields. A field has no value when the text gives an empty string.
	std::array<std::optional<float>, k_HandPowerFieldKeys.size()> values {};

	[[nodiscard]] std::optional<float>& Value(HandPowerField field) { return values.at(static_cast<size_t>(field)); }
	[[nodiscard]] const std::optional<float>& Value(HandPowerField field) const
	{
		return values.at(static_cast<size_t>(field));
	}
};

/// Read the `MAHandPowerInfo` text asset: a JSON list of hand powers. The game keeps most numbers as text (`"5.00"`)
/// and some as JSON numbers.
[[nodiscard]] Result<std::vector<HandPower>> ParseHandPowers(std::string_view json);

/// Write the `MAHandPowerInfo` text with edited hand powers. The list must have the original records in the original
/// order (the same ids). The writer changes only the values that are different, and keeps the form of each value:
/// - a value that was text stays text, with two decimals when that keeps the value (`"7.50"`), as the game writes;
/// - a value that was a JSON number stays a number;
/// - a field with no value becomes an empty text.
/// The title and the description change only when they are different.
[[nodiscard]] Result<std::string> WriteHandPowers(std::string_view originalJson, std::span<const HandPower> edited);

} // namespace moa::gamestate
