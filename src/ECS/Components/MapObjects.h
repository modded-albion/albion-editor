/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstdint>

#include <string>

namespace moa::ecs::components
{

struct Building
{
	int32_t id = 0;
	std::string title;
	std::string setPiecePrefab;
	std::string design; ///< The design text: the base, the blocks and their positions.
	// The direction of the building is the y rotation of its Transform, in the units of the game (it can be more
	// than 360).
};

struct Decoration
{
	std::string displayName;
};

struct NamedPoint
{
	std::string subScene;
};

/// The content of a treasure pit or a treasure chest.
struct Treasure
{
	std::string content;
	std::string prefab;
};

/// The id of a wild block. The game keeps the id of the next wild block in the start map.
struct WildBlock
{
	int32_t id = 0;
};

struct Farm
{
	float radius = 0.0f;
};

} // namespace moa::ecs::components
