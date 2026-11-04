/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/terrain/SceneTrees.h"

#include <cstring>

#include <algorithm>
#include <array>
#include <unordered_map>

namespace moa::terrain
{

namespace
{
/// The position of the height in the data of a Transform: after the GameObject reference, the rotation and x.
constexpr size_t k_HeightOffset = 12 + 16 + 4;
/// A chain of parents longer than this is not a scene of the game.
constexpr int32_t k_MaxDepth = 256;

/// Return true if the name is the prefix followed by one or more digits.
[[nodiscard]] bool IsNumbered(std::string_view name, std::string_view prefix)
{
	if (!name.starts_with(prefix) || name.size() == prefix.size())
	{
		return false;
	}
	return std::ranges::all_of(name.substr(prefix.size()), [](char letter) { return letter >= '0' && letter <= '9'; });
}

[[nodiscard]] bool TurnsOrScales(const unityfs::Transform& transform)
{
	constexpr std::array<float, 4> k_NoTurn {0.0f, 0.0f, 0.0f, 1.0f};
	constexpr std::array<float, 3> k_NoScale {1.0f, 1.0f, 1.0f};
	return transform.rotation != k_NoTurn || transform.scale != k_NoScale;
}
} // namespace

TransformMoves MoveTransformsOnLand(std::span<const SceneTransform> transforms, std::string_view prefix,
                                    const std::function<float(float x, float z)>& landChange)
{
	std::unordered_map<int64_t, const SceneTransform*> byPathId;
	for (const auto& transform : transforms)
	{
		byPathId.emplace(transform.pathId, &transform);
	}
	TransformMoves result;
	for (const auto& transform : transforms)
	{
		if (!IsNumbered(transform.name, prefix))
		{
			continue;
		}
		++result.matched;
		float x = transform.transform.position[0];
		float z = transform.transform.position[2];
		bool valid = true;
		auto parent = transform.transform.parent;
		for (int32_t depth = 0; !parent.IsNull() && valid; ++depth)
		{
			const auto it = byPathId.find(parent.pathId);
			if (parent.fileId != 0 || it == byPathId.end() || depth >= k_MaxDepth || TurnsOrScales(it->second->transform))
			{
				valid = false;
				break;
			}
			x += it->second->transform.position[0];
			z += it->second->transform.position[2];
			parent = it->second->transform.parent;
		}
		if (!valid)
		{
			++result.skipped;
			continue;
		}
		const float change = landChange(x, z);
		if (change == 0.0f)
		{
			continue;
		}
		const float before = transform.transform.position[1];
		result.moves.push_back({.pathId = transform.pathId, .before = before, .after = before + change});
	}
	return result;
}

Result<std::vector<std::byte>> SetTransformHeight(std::span<const std::byte> data, float height)
{
	auto transform = unityfs::ReadTransform(data);
	if (!transform)
	{
		return transform.GetError();
	}
	float stored = 0.0f;
	std::memcpy(&stored, data.data() + k_HeightOffset, sizeof(stored));
	if (std::memcmp(&stored, &transform->position[1], sizeof(stored)) != 0)
	{
		return MakeError("the Transform does not keep its height at the expected place");
	}
	std::vector<std::byte> copy(data.begin(), data.end());
	std::memcpy(copy.data() + k_HeightOffset, &height, sizeof(height));
	return copy;
}

} // namespace moa::terrain
