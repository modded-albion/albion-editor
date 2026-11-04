/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <span>
#include <string>
#include <vector>

#include <moa/common/Result.h>
#include <moa/unityfs/Objects.h>

namespace moa::unitymesh
{

/// The fields of a `RoadSet` MonoBehaviour that tell how the game shows a path: its prefab pieces, its width and its
/// height. A road set is one kind of path: a road, a footpath, a wall, a fence, a palisade or water.
struct RoadSetData
{
	unityfs::PPtr prefabEnd;
	unityfs::PPtr prefabStraight;
	std::vector<unityfs::PPtr> prefabStraights; ///< Other straight pieces. The game picks one of them for each section.
	unityfs::PPtr prefabCap;                    ///< The piece at the start of the path, and at the end if there is no end cap.
	unityfs::PPtr prefabCapEnd;                 ///< The piece at the end of the path.
	unityfs::PPtr prefabConstruction;
	float heightAdjust = 0.0f;           ///< Metres that the game adds to the height of the pieces.
	bool onlyWholeSections = false;      ///< The game puts only whole straight pieces on the path.
	unityfs::PPtr createSurfaceMaterial; ///< The material of the water surface; a null reference for a path that is not water.
	bool isPerimeterType = false;
	float createSurfaceLevel = 0.0f; ///< The height of the water surface over the land.
	bool isRavine = false;
	bool splatOnly = false; ///< The game paints the land for the path and makes no mesh of pieces.
	float terrainAdjust = 0.0f;
	float heightWidthInner = 0.0f;
	float heightWidthOuter = 0.0f;
	bool isPavement = false;
	bool blocksNavigation = false;
	bool isConveyor = false;
	float pathWidth = 0.0f; ///< The width of the path, in metres.
	float extrudeInset = 0.0f;
	float handleRaise = 0.0f;
	int32_t priority = 0;
	float stepSize = 0.0f;

	/// True for a road set that makes water (a stream, a pond, a lake).
	[[nodiscard]] bool IsWater() const { return createSurfaceMaterial.pathId != 0; }
};

/// Read the fields of a `RoadSet` MonoBehaviour, in the serialized order of the class, up to `m_stepSize`. The fields
/// after it (the audio events) are not necessary, so the read stops there. `scriptData` starts at the first field
/// of the script, after the header of the MonoBehaviour.
[[nodiscard]] Result<RoadSetData> ReadRoadSet(std::span<const std::byte> scriptData);

} // namespace moa::unitymesh
