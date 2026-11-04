/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstdint>

namespace moa::ecs::components
{

/// A map object that the user selected.
struct Selected
{
};

/// A map object that the user deleted. The entity stays, so that an undo can bring the object back with the same
/// entity. Views of the map leave these entities out.
struct Removed
{
};

/// The record of the start map JSON that a map object comes from. The list is the list of the kind of the object.
struct Source
{
	/// The index of the record in its list, or -1 for an object that the user added.
	int32_t index = -1;
	/// For an added object: the index of the record that it is a copy of.
	int32_t copyOf = -1;
};

/// The registry context holds this while the user does an action that becomes one command only at its end, for
/// example a stroke of a land brush. The history does not undo or redo while the action continues.
struct ActionInProgress
{
};

/// The next free ids for new map objects. The registry context keeps one of these.
struct IdAllocator
{
	int32_t nextBuildingId = 1;
	int32_t nextWildBlockId = 1;
};

} // namespace moa::ecs::components
