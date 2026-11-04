/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstdint>

namespace moa::ecs
{
class Registry;
} // namespace moa::ecs

namespace moa::ecs::systems
{

class ObjectModelSystemInterface;

/// Make the shape of each path in the 3D view, as the game shows it: the smooth curve on the land and the straight
/// pieces of its road set along it. The result is the `PathShape` component of each path. The system makes a shape
/// again only when its path, its road set, its piece or the land changed.
class PathShapeSystemInterface
{
public:
	virtual ~PathShapeSystemInterface() = default;

	/// Call one time in each frame, before the 3D view draws. `models` gives the straight piece of each road set.
	virtual void Update(Registry& registry, const ObjectModelSystemInterface& models) = 0;

	/// The number of shapes that the system made since it started.
	[[nodiscard]] virtual uint64_t ShapesMade() const = 0;
};

} // namespace moa::ecs::systems
