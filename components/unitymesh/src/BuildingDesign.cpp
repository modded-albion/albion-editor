/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/unitymesh/BuildingDesign.h"

#include <charconv>
#include <cmath>

#include <optional>

#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/mat3x3.hpp>
#include <moa/unityfs/AssetSet.h>
#include <moa/unityfs/Objects.h>

namespace moa::unitymesh
{

namespace
{
constexpr int32_t k_GameObject = 1;
constexpr int32_t k_Transform = 4;
constexpr size_t k_MaxBlocks = 4096;

/// Cut text at each separator. The last part after the last separator is kept, also when it is empty.
[[nodiscard]] std::vector<std::string_view> Split(std::string_view text, char separator)
{
	std::vector<std::string_view> parts;
	size_t start = 0;
	while (true)
	{
		const auto end = text.find(separator, start);
		if (end == std::string_view::npos)
		{
			parts.push_back(text.substr(start));
			return parts;
		}
		parts.push_back(text.substr(start, end - start));
		start = end + 1;
	}
}

template <typename T>
[[nodiscard]] std::optional<T> ToNumber(std::string_view text)
{
	T value {};
	const auto* end = text.data() + text.size();
	const auto [pointer, error] = std::from_chars(text.data(), end, value);
	if (error != std::errc {} || pointer != end)
	{
		return std::nullopt;
	}
	return value;
}

/// The rotation that turns the z axis to `forward` and the y axis towards `up`, as Unity's Quaternion.LookRotation.
[[nodiscard]] glm::quat LookRotation(glm::vec3 forward, glm::vec3 up)
{
	forward = glm::normalize(forward);
	auto right = glm::cross(up, forward);
	if (glm::dot(right, right) < 1e-12f)
	{
		// The up axis is on the forward axis. Use any axis at a right angle.
		right = glm::cross(std::abs(forward.y) < 0.9f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f), forward);
	}
	right = glm::normalize(right);
	const auto trueUp = glm::cross(forward, right);
	return glm::normalize(glm::quat_cast(glm::mat3(right, trueUp, forward)));
}

[[nodiscard]] Result<unityfs::Transform> ReadTransformAt(unityfs::AssetSet& assets, std::string& node,
                                                         const unityfs::PPtr& pointer)
{
	auto location = assets.Resolve(node, pointer);
	if (!location)
	{
		return location.GetError();
	}
	if (location->object->classId != k_Transform)
	{
		return MakeError("the object {} is class {}, not a Transform", pointer.pathId, location->object->classId);
	}
	auto data = assets.Read(*location);
	if (!data)
	{
		return data.GetError();
	}
	node = location->node->path;
	return unityfs::ReadTransform(*data);
}

[[nodiscard]] Result<unityfs::GameObject> ReadGameObjectAt(unityfs::AssetSet& assets, const std::string& node,
                                                           const unityfs::PPtr& pointer)
{
	auto location = assets.Resolve(node, pointer);
	if (!location)
	{
		return location.GetError();
	}
	if (location->object->classId != k_GameObject)
	{
		return MakeError("the object {} is class {}, not a GameObject", pointer.pathId, location->object->classId);
	}
	auto data = assets.Read(*location);
	if (!data)
	{
		return data.GetError();
	}
	return unityfs::ReadGameObject(*data);
}

/// Find the Transform of a GameObject among its components.
[[nodiscard]] Result<unityfs::Transform> TransformOf(unityfs::AssetSet& assets, std::string& node,
                                                     const unityfs::GameObject& gameObject)
{
	for (const auto& component : gameObject.components)
	{
		auto location = assets.Resolve(node, component);
		if (location && location->object->classId == k_Transform)
		{
			return ReadTransformAt(assets, node, component);
		}
	}
	return MakeError("the GameObject '{}' has no Transform", gameObject.name);
}

[[nodiscard]] glm::quat ToQuat(const std::array<float, 4>& value)
{
	return {value[3], value[0], value[1], value[2]};
}
} // namespace

Result<Design> ParseDesign(std::string_view text)
{
	const auto parts = Split(text, '|');
	if (parts.empty())
	{
		return MakeError("the design text is empty");
	}
	const auto blockCount = ToNumber<size_t>(parts[0]);
	if (!blockCount || *blockCount == 0 || *blockCount > k_MaxBlocks || parts.size() < *blockCount + 2)
	{
		return MakeError("the design text does not start with a valid block count");
	}
	Design design;
	for (size_t i = 0; i < *blockCount; ++i)
	{
		const auto block = parts[1 + i];
		design.blocks.emplace_back(block.substr(0, block.find('@')));
	}
	const auto linkCount = ToNumber<size_t>(parts[1 + *blockCount]);
	if (!linkCount || parts.size() < *blockCount + 2 + *linkCount)
	{
		return MakeError("the design text does not have a valid link count");
	}
	for (size_t i = 0; i < *linkCount; ++i)
	{
		const auto fields = Split(parts[2 + *blockCount + i], '.');
		if (fields.size() != 5)
		{
			return MakeError("the link {} of the design does not have five numbers", i);
		}
		const auto block = ToNumber<size_t>(fields[0]);
		const auto hinge = ToNumber<size_t>(fields[1]);
		const auto other = ToNumber<size_t>(fields[2]);
		const auto otherHinge = ToNumber<size_t>(fields[3]);
		const auto angle = ToNumber<float>(fields[4]);
		if (!block || !hinge || !other || !otherHinge || !angle || *block >= *blockCount || *other >= *blockCount)
		{
			return MakeError("the link {} of the design is not valid", i);
		}
		design.links.push_back(
		    {.block = *block, .hinge = *hinge, .otherBlock = *other, .otherHinge = *otherHinge, .angle = *angle});
	}
	return design;
}

std::vector<Placement> PlaceBlocks(const Design& design, std::span<const std::vector<Hinge>> hinges,
                                   std::vector<size_t>* unplaced)
{
	std::vector<Placement> placements(design.blocks.size());
	std::vector<bool> placed(design.blocks.size(), false);
	if (!placed.empty())
	{
		placed[0] = true;
	}
	// The game writes the links in the order that it builds them, so one pass is enough. More passes place a block
	// whose link names a block that comes later in the list.
	for (size_t pass = 0; pass < design.blocks.size(); ++pass)
	{
		bool changed = false;
		for (const auto& link : design.links)
		{
			if (placed[link.block] || !placed[link.otherBlock] || link.block >= hinges.size() ||
			    link.otherBlock >= hinges.size() || link.hinge >= hinges[link.block].size() ||
			    link.otherHinge >= hinges[link.otherBlock].size())
			{
				continue;
			}
			const auto& other = placements[link.otherBlock];
			const auto& otherHinge = hinges[link.otherBlock][link.otherHinge];
			const auto& hinge = hinges[link.block][link.hinge];

			const auto otherRotation = other.rotation * otherHinge.rotation;
			const auto otherPosition = other.position + other.rotation * otherHinge.position;
			const auto forward = otherRotation * glm::vec3(0.0f, 0.0f, 1.0f);
			const auto up = glm::angleAxis(glm::radians(link.angle), forward) * (otherRotation * glm::vec3(0.0f, 1.0f, 0.0f));
			const auto target = LookRotation(-forward, up);

			auto& placement = placements[link.block];
			placement.rotation = glm::normalize(target * glm::inverse(hinge.rotation));
			placement.position = otherPosition - placement.rotation * hinge.position;
			placed[link.block] = true;
			changed = true;
		}
		if (!changed)
		{
			break;
		}
	}
	if (unplaced != nullptr)
	{
		for (size_t i = 0; i < placed.size(); ++i)
		{
			if (!placed[i])
			{
				unplaced->push_back(i);
			}
		}
	}
	return placements;
}

Result<std::vector<Hinge>> ReadHinges(unityfs::AssetSet& assets, std::string_view nodePath, int64_t gameObject)
{
	std::string node(nodePath);
	auto root = ReadGameObjectAt(assets, node, {.fileId = 0, .pathId = gameObject});
	if (!root)
	{
		return root.GetError();
	}
	auto rootTransform = TransformOf(assets, node, *root);
	if (!rootTransform)
	{
		return rootTransform.GetError();
	}
	std::vector<Hinge> hinges;
	for (const auto& child : rootTransform->children)
	{
		std::string childNode = node;
		auto childTransform = ReadTransformAt(assets, childNode, child);
		if (!childTransform)
		{
			continue;
		}
		auto childObject = ReadGameObjectAt(assets, childNode, childTransform->gameObject);
		if (!childObject || childObject->name != "Hinges")
		{
			continue;
		}
		const glm::vec3 holderPosition(childTransform->position[0], childTransform->position[1], childTransform->position[2]);
		const auto holderRotation = ToQuat(childTransform->rotation);
		for (const auto& hingePointer : childTransform->children)
		{
			std::string hingeNode = childNode;
			auto hinge = ReadTransformAt(assets, hingeNode, hingePointer);
			if (!hinge)
			{
				return hinge.GetError();
			}
			const glm::vec3 position(hinge->position[0], hinge->position[1], hinge->position[2]);
			hinges.push_back({.position = holderPosition + holderRotation * position,
			                  .rotation = glm::normalize(holderRotation * ToQuat(hinge->rotation))});
		}
		break;
	}
	return hinges;
}

} // namespace moa::unitymesh
