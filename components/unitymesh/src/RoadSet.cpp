/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/unitymesh/RoadSet.h"

#include <moa/common/BinaryReader.h>

namespace moa::unitymesh
{

namespace
{
/// The largest count of an array of prefab references that the reader accepts.
constexpr int32_t k_MaxPrefabs = 4096;

/// Read a bool that Unity aligns to four bytes.
[[nodiscard]] bool ReadAlignedBool(BinaryReader& reader)
{
	const bool value = reader.Read<uint8_t>() != 0;
	reader.Align(4);
	return value;
}

/// Read an array of object references.
[[nodiscard]] std::vector<unityfs::PPtr> ReadPPtrArray(BinaryReader& reader)
{
	std::vector<unityfs::PPtr> items;
	const auto count = reader.Read<int32_t>();
	if (count < 0 || count > k_MaxPrefabs || static_cast<size_t>(count) * 12 > reader.Remaining())
	{
		// Make the read fail: the count does not fit the data.
		reader.Skip(reader.Remaining() + 1);
		return items;
	}
	items.reserve(static_cast<size_t>(count));
	for (int32_t i = 0; i < count; ++i)
	{
		items.push_back(unityfs::ReadPPtr(reader));
	}
	return items;
}

void SkipPPtrs(BinaryReader& reader, int count)
{
	for (int i = 0; i < count; ++i)
	{
		static_cast<void>(unityfs::ReadPPtr(reader));
	}
}

void SkipFloats(BinaryReader& reader, int count)
{
	reader.Skip(static_cast<size_t>(count) * sizeof(float));
}

void SkipBools(BinaryReader& reader, int count)
{
	for (int i = 0; i < count; ++i)
	{
		static_cast<void>(ReadAlignedBool(reader));
	}
}
} // namespace

Result<RoadSetData> ReadRoadSet(std::span<const std::byte> scriptData)
{
	BinaryReader reader(scriptData);
	RoadSetData set;
	set.prefabEnd = unityfs::ReadPPtr(reader);
	set.prefabStraight = unityfs::ReadPPtr(reader);
	set.prefabStraights = ReadPPtrArray(reader);
	// The corner, the junction, the cross and the blend.
	SkipPPtrs(reader, 4);
	set.prefabCap = unityfs::ReadPPtr(reader);
	set.prefabCapEnd = unityfs::ReadPPtr(reader);
	// The caps of an intersection, a minor end and furniture.
	SkipPPtrs(reader, 3);
	set.prefabConstruction = unityfs::ReadPPtr(reader);
	set.heightAdjust = reader.Read<float>();
	set.onlyWholeSections = ReadAlignedBool(reader);
	// The shadows, the colliders and the test of self-intersections.
	SkipBools(reader, 3);
	static_cast<void>(reader.Read<int32_t>());             // The surface type.
	SkipPPtrs(reader, 6);                                  // The pieces of a bridge and their colliders.
	SkipFloats(reader, 1);                                 // The overlap of a bridge.
	static_cast<void>(reader.Read<int32_t>());             // The surface type of a bridge.
	SkipPPtrs(reader, 1);                                  // The gate.
	SkipFloats(reader, 1);                                 // The inset of a gate.
	SkipPPtrs(reader, 7);                                  // The effects, the breaks and the colliders.
	SkipFloats(reader, 1);                                 // The scale of the collider.
	static_cast<void>(unityfs::ReadAlignedString(reader)); // The material of a repair.
	set.isPerimeterType = ReadAlignedBool(reader);
	set.createSurfaceMaterial = unityfs::ReadPPtr(reader);
	static_cast<void>(ReadPPtrArray(reader)); // The decorations on the top of the water.
	static_cast<void>(ReadPPtrArray(reader)); // The decorations on the bottom of the water.
	set.createSurfaceLevel = reader.Read<float>();
	SkipBools(reader, 1);  // The surface is always flat.
	SkipFloats(reader, 4); // The drops and the slope of the surface.
	SkipBools(reader, 1);  // The water presence.
	SkipFloats(reader, 6); // The island.
	set.isRavine = ReadAlignedBool(reader);
	SkipFloats(reader, 3);            // The fractions and the edge of the ravine.
	reader.Skip(2 * sizeof(int32_t)); // The channels of the splat.
	SkipFloats(reader, 5);            // The radius and the noise of the splat.
	set.splatOnly = ReadAlignedBool(reader);
	set.terrainAdjust = reader.Read<float>();
	SkipFloats(reader, 1); // The distance to a building.
	set.heightWidthInner = reader.Read<float>();
	set.heightWidthOuter = reader.Read<float>();
	SkipFloats(reader, 2); // The widths of the detail and of the tree removal.
	SkipBools(reader, 1);  // The path removes grass.
	set.isPavement = ReadAlignedBool(reader);
	set.blocksNavigation = ReadAlignedBool(reader);
	// Push through, creature breakable, non-cutter, corruptible, corrupts others, no interrupt, ignore water, public.
	SkipBools(reader, 8);
	set.isConveyor = ReadAlignedBool(reader);
	set.pathWidth = reader.Read<float>();
	SkipFloats(reader, 4); // The pavement width, the widths for navigation and the radius of a bridge.
	set.extrudeInset = reader.Read<float>();
	SkipFloats(reader, 1); // The height adjustment of a building.
	SkipBools(reader, 1);  // The adjacent navigation blocker.
	SkipFloats(reader, 2); // The width and the offset of that blocker.
	set.handleRaise = reader.Read<float>();
	SkipPPtrs(reader, 1); // The icon of the button.
	set.priority = reader.Read<int32_t>();
	set.stepSize = reader.Read<float>();
	if (reader.Failed())
	{
		return MakeError("the RoadSet has {} bytes, which is shorter than its layout", scriptData.size());
	}
	return set;
}

} // namespace moa::unitymesh
