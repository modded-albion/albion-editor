# Precompiled headers for the targets that include large libraries in many files. The headers in the lists change
# only when vcpkg changes, so the compiler parses them one time for each target and not one time for each file.
# The pure components in components/ do not use them: they are small and must stay quick to build alone.

set(MOA_PCH_STANDARD <algorithm> <array> <cstdint> <filesystem> <functional> <memory> <optional> <span> <string>
                     <string_view> <unordered_map> <utility> <vector>)

set(MOA_PCH_ENGINE ${MOA_PCH_STANDARD} <bgfx/bgfx.h> <entt/core/hashed_string.hpp> <entt/entity/registry.hpp>
                   <entt/resource/cache.hpp> <glm/glm.hpp> <imgui.h> <spdlog/spdlog.h>)

set(MOA_PCH_TESTS ${MOA_PCH_STANDARD} <gtest/gtest.h>)

# Off by default (measured 2026-10-19): the code base is still small, so the
# headers save almost no time, and MSVC compiles that use a precompiled header do not go into the compiler cache.
option(MOA_USE_PCH "Use precompiled headers" OFF)

# Give a target a precompiled header made from the list of headers.
function (moa_precompile_headers target)
  if (MOA_USE_PCH)
    target_precompile_headers(${target} PRIVATE ${ARGN})
  endif ()
endfunction ()
