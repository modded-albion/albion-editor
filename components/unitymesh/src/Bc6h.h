/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <span>
#include <vector>

namespace moa::unitymesh
{

/// Decode the blocks of a BC6H image in the unsigned format (BC6H_UF16, which Unity uses) to RGBA floats, row by row
/// in the order of the blocks. bimg and the GPU formats of bgfx read BC6H as signed, which gives wrong values for this
/// data. Return black pixels when the data is too short.
[[nodiscard]] std::vector<float> DecodeBc6hUnsigned(uint32_t width, uint32_t height, std::span<const std::byte> bytes);

} // namespace moa::unitymesh
