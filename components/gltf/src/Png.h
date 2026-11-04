/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>

#include <span>
#include <vector>

#include <moa/common/Result.h>
#include <moa/mesh/Model.h>

namespace moa::gltf
{

/// Encode an RGBA8 image as PNG bytes.
[[nodiscard]] Result<std::vector<std::byte>> EncodePngBytes(const mesh::Image& image);

/// Decode PNG (or JPEG) bytes to an RGBA8 image.
[[nodiscard]] Result<mesh::Image> DecodePng(std::span<const std::byte> bytes);

} // namespace moa::gltf
