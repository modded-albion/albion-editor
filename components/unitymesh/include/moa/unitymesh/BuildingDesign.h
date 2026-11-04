/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <glm/gtc/quaternion.hpp>
#include <glm/vec3.hpp>
#include <moa/common/Result.h>

namespace moa::unityfs
{
class AssetSet;
}

namespace moa::unitymesh
{

/// One link between two blocks of a design: the hinge of the block that moves goes to the hinge of a block that is
/// already in place.
struct DesignLink
{
	size_t block = 0;      ///< The block that moves.
	size_t hinge = 0;      ///< The index of its hinge, in the children of its "Hinges" object.
	size_t otherBlock = 0; ///< The block that is already in place.
	size_t otherHinge = 0;
	float angle = 0.0f; ///< Degrees about the forward axis of the other hinge.
};

/// A building design, as the game writes it in the `m_design` text of a `GameState_Design`:
/// `count|name@data|...|linkCount|block.hinge.otherBlock.otherHinge.angle|...|`. Block 0 is the base.
struct Design
{
	std::vector<std::string> blocks; ///< The prefab name of each block (the part before '@').
	std::vector<DesignLink> links;
};

/// Read a design text. Return an error if the text does not have the form above.
[[nodiscard]] Result<Design> ParseDesign(std::string_view text);

/// A hinge of a block, in the space of the block. The forward axis (z) of a hinge points out of the block.
struct Hinge
{
	glm::vec3 position {0.0f};
	glm::quat rotation {1.0f, 0.0f, 0.0f, 0.0f};
};

/// A place in the space of the building (the base block is at the origin).
struct Placement
{
	glm::vec3 position {0.0f};
	glm::quat rotation {1.0f, 0.0f, 0.0f, 0.0f};
};

/// Put each block of a design in place, as the game does when it builds a design again: the hinge of the block that
/// moves turns to look against the forward axis of the other hinge, with an up axis that is the up axis of the other
/// hinge turned by the angle of the link about that forward axis. Then the two hinges go to the same point.
/// `hinges[i]` holds the hinges of block i. A block with no link, or with a link to a hinge that it does not have,
/// stays at the origin, and its index goes into `unplaced` if that is given.
[[nodiscard]] std::vector<Placement> PlaceBlocks(const Design& design, std::span<const std::vector<Hinge>> hinges,
                                                 std::vector<size_t>* unplaced = nullptr);

/// Read the hinges of a block prefab: the children of its child "Hinges", in their order, in the space of the block.
/// A prefab with no "Hinges" child gives no hinges.
[[nodiscard]] Result<std::vector<Hinge>> ReadHinges(unityfs::AssetSet& assets, std::string_view nodePath, int64_t gameObject);

} // namespace moa::unitymesh
