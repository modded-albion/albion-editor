/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <array>
#include <string>
#include <string_view>

namespace moa::ecs::components
{

enum class MapObjectKind : uint8_t
{
	Building,
	Decoration,
	NamedPoint,
	TreasurePit,
	TreasureChest,
	Grotesque,
	WildBlock,
	Farm,
	Count,
};

constexpr std::array<std::string_view, static_cast<size_t>(MapObjectKind::Count)> k_MapObjectKindNames {
    "Building", "Decoration", "Named point", "Treasure pit", "Treasure chest", "Grotesque", "Wild block", "Farm",
};

[[nodiscard]] constexpr std::string_view ToString(MapObjectKind kind)
{
	return kind < MapObjectKind::Count ? k_MapObjectKindNames[static_cast<size_t>(kind)] : "Unknown";
}

/// Every map object has this component: its kind and the name that the game gives it.
struct MapObject
{
	MapObjectKind kind = MapObjectKind::Building;
	std::string name;
};

} // namespace moa::ecs::components
