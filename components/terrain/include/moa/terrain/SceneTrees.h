/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <moa/common/Result.h>
#include <moa/unityfs/Objects.h>

namespace moa::terrain
{

/// A Transform of a scene and the name of its GameObject.
struct SceneTransform
{
	int64_t pathId = 0;
	std::string name;
	unityfs::Transform transform;
};

/// A new local height for a Transform.
struct TransformMove
{
	int64_t pathId = 0;
	float before = 0.0f;
	float after = 0.0f;
};

/// The result of `MoveTransformsOnLand`.
struct TransformMoves
{
	std::vector<TransformMove> moves;
	size_t matched = 0; ///< The transforms with the name prefix and a number.
	/// The transforms with the name prefix that the function did not move, because a parent turns or scales them.
	size_t skipped = 0;
};

/// Find the transforms whose GameObject name is `prefix` followed by a number, and move each one up or down by the change of
/// the land under it. `landChange` gives the change in metres at a world position (x, z). The world position of a
/// transform is the sum of its local position and the positions of its parents. The function moves only transforms
/// whose parents do not turn or scale, and only where the change is not zero.
[[nodiscard]] TransformMoves MoveTransformsOnLand(std::span<const SceneTransform> transforms, std::string_view prefix,
                                                  const std::function<float(float x, float z)>& landChange);

/// Return a copy of the data of a Transform object with a new local height. The data must be a Transform.
[[nodiscard]] Result<std::vector<std::byte>> SetTransformHeight(std::span<const std::byte> data, float height);

} // namespace moa::terrain
