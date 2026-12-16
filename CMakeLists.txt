# ******************************************************************************
# Copyright (c) 2026 Masters of Albion Reforged developers
# ******************************************************************************

cmake_minimum_required(VERSION 3.25 FATAL_ERROR)

project(
  albion_editor
  VERSION 0.1.1
  LANGUAGES C CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if (VCPKG_TARGET_TRIPLET MATCHES "-static")
  # The libraries of a static triplet use the static C runtime, so the code of the project must use it too.
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif ()
set(CMAKE_CXX_EXTENSIONS OFF)

if (EMSCRIPTEN)
  set(moa_native OFF)
else ()
  set(moa_native ON)
endif ()
option(MOA_BUILD_TESTS "Build the unit tests" ${moa_native})
option(MOA_BUILD_TOOLS "Build the command-line tools" ${moa_native})
option(MOA_WARNINGS_AS_ERRORS "Make the compiler stop on a warning" ON)

include(cmake/CompilerWarnings.cmake)
include(cmake/CompilerCache.cmake)
include(cmake/PrecompiledHeaders.cmake)

find_package(SDL3 CONFIG REQUIRED)
find_package(bgfx CONFIG REQUIRED)
# The vcpkg port does not link bx to bgfx on Windows, so some bx headers are missing.
if (TARGET bgfx::bgfx AND TARGET bgfx::bx)
  target_link_libraries(bgfx::bgfx INTERFACE bgfx::bx)
endif ()
find_package(EnTT CONFIG REQUIRED)
include(cmake/ShaderCompile.cmake)
find_package(spdlog CONFIG REQUIRED)
find_package(glm CONFIG REQUIRED)
find_package(cxxopts CONFIG REQUIRED)
find_package(imgui CONFIG REQUIRED)
find_package(lz4 CONFIG REQUIRED)
if (MOA_BUILD_TOOLS OR MOA_BUILD_TESTS)
  # Only the custom content, the model tool and the tests use glTF. The browser build does not.
  find_package(fastgltf CONFIG REQUIRED)
endif ()

if (MOA_BUILD_TESTS)
  enable_testing()
endif ()

add_subdirectory(components/common)
add_subdirectory(components/unityfs)
add_subdirectory(components/gamestate)
add_subdirectory(components/maparser)
add_subdirectory(components/terrain)
add_subdirectory(components/mapoverride)
add_subdirectory(components/modzip)
# The editor draws the prefab models, so the mesh readers build on every target.
add_subdirectory(components/mesh)
add_subdirectory(components/unitymesh)
add_subdirectory(components/lighting)
if (MOA_BUILD_TOOLS OR MOA_BUILD_TESTS)
  add_subdirectory(components/gltf)
  add_subdirectory(components/managed)
  # The pack format of the custom objects, for the custom content, the model tool and the tests.
  add_subdirectory(components/modobjects)
endif ()
add_subdirectory(src)
add_subdirectory(apps/moa_editor)
if (MOA_BUILD_TOOLS)
  add_subdirectory(apps/moa_modeltool)
endif ()

if (MOA_BUILD_TESTS)
  add_subdirectory(test)
endif ()
