/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>

#include <functional>
#include <span>
#include <string_view>

#include <moa/common/Result.h>
#include <nlohmann/json.hpp>

#include "TypeDatabase.h"

namespace moa::managed
{

/// Read the serialized fields of a script from MonoBehaviour object data, with the field lists of the type database
/// and the serialization rules of Unity. The read must use all the bytes of the object; if it does not, the result
/// is an error and not a guess.
///
/// `data` is the whole object. `scriptDataOffset` is the position of the first script field (after the GameObject,
/// the enabled flag, the script and the name). `className` is the full name of the script class.
/// Optional: called before each field with its path and the byte position, to find where a layout goes wrong.
using FieldTrace = std::function<void(std::string_view path, std::string_view type, size_t position)>;

[[nodiscard]] Result<nlohmann::json> ReadScriptFields(std::span<const std::byte> data, size_t scriptDataOffset,
                                                      const TypeDatabase& types, std::string_view className,
                                                      const FieldTrace& trace = {});

} // namespace moa::managed
