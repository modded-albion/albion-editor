/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <memory>
#include <optional>
#include <vector>

#include <moa/common/Result.h>

#include "Bundle.h"

namespace moa::unityfs
{

/// One part of the new content of a bundle node: a range of the original node, new bytes, or zero bytes. A large node
/// is mostly copies or zeros, so a writer never needs all of it in memory.
struct ContentPart
{
	uint64_t size = 0;
	std::optional<uint64_t> sourceOffset;                ///< The start of the range in the original node, for a copy.
	std::shared_ptr<const std::vector<std::byte>> bytes; ///< The new bytes, when the part is not a copy.

	[[nodiscard]] static ContentPart Copy(uint64_t sourceOffset, uint64_t size)
	{
		return {.size = size, .sourceOffset = sourceOffset, .bytes = nullptr};
	}
	/// A range of zero bytes. The writer makes them block by block, so a large range costs no memory.
	[[nodiscard]] static ContentPart Zero(uint64_t size)
	{
		return {.size = size, .sourceOffset = std::nullopt, .bytes = nullptr};
	}

	[[nodiscard]] static ContentPart Bytes(std::vector<std::byte> data)
	{
		const auto size = static_cast<uint64_t>(data.size());
		return {.size = size,
		        .sourceOffset = std::nullopt,
		        .bytes = std::make_shared<const std::vector<std::byte>>(std::move(data))};
	}
};

using NodeContent = std::vector<ContentPart>;

/// Give the size of the content.
[[nodiscard]] uint64_t ContentSize(const NodeContent& content);

/// Make the content in memory: read the copies from the original node. For tests and for small nodes.
[[nodiscard]] Result<std::vector<std::byte>> MaterializeContent(Bundle& bundle, const Node& original,
                                                                const NodeContent& content);

} // namespace moa::unityfs
