/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstdint>

#include <moa/terrain/GridRect.h>
#include <moa/terrain/Heightfield.h>

namespace moa::ecs::components
{

/// The heights of the land of the map, with the edits of the user. The registry context holds one when the map has
/// land. The land resource keeps the heights of the game data; these heights start as a copy of them.
struct LandHeights
{
	terrain::Heightfield heights; ///< In metres, at world positions.
	float heightScale = 0.0f;     ///< The height of the largest sample of the TerrainData, in metres.
	float baseHeight = 0.0f;      ///< The world height of the Terrain, which the heights include.
	/// The samples that changed since the 3D view last put the heights on the GPU.
	terrain::GridRect dirty;
	/// The count of changes. Each change to the heights adds one.
	uint64_t revision = 0;

	/// Record that the samples of a rectangle changed.
	void MarkChanged(const terrain::GridRect& rect)
	{
		dirty = terrain::Union(dirty, rect);
		++revision;
	}
};

} // namespace moa::ecs::components
