# ******************************************************************************
# Copyright (c) 2026 Masters of Albion Reforged developers
# ******************************************************************************

# Build the Windows DLLs of the mods on Linux: clang-cl, lld-link and llvm-ml64 of LLVM, with the headers and the
# libraries of MSVC and the Windows SDK. No Windows program runs during the build. Only the tests use Wine.
#
#   MOA_LLVM_ROOT     the folder of LLVM (has bin/clang-cl)
#   MOA_WINSYSROOT    the folder with `VC/Tools/MSVC/<version>` and `Windows Kits/10`
#
# Each value is a CMake variable or an environment variable. The presets for Linux give the environment variables.

include_guard(GLOBAL)

set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_VERSION 10.0)
set(CMAKE_SYSTEM_PROCESSOR AMD64)

foreach (_name MOA_LLVM_ROOT MOA_WINSYSROOT)
  if (NOT ${_name} AND DEFINED ENV{${_name}})
    set(${_name} "$ENV{${_name}}")
  endif ()
  if (NOT ${_name} OR NOT IS_DIRECTORY "${${_name}}")
    message(FATAL_ERROR "${_name} is not a folder: '${${_name}}'. Use a preset for Linux, or tools/preset.sh.")
  endif ()
endforeach ()
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES MOA_LLVM_ROOT MOA_WINSYSROOT)

set(CMAKE_C_COMPILER "${MOA_LLVM_ROOT}/bin/clang-cl" CACHE FILEPATH "")
set(CMAKE_CXX_COMPILER "${MOA_LLVM_ROOT}/bin/clang-cl" CACHE FILEPATH "")
set(CMAKE_ASM_MASM_COMPILER "${MOA_LLVM_ROOT}/bin/llvm-ml64" CACHE FILEPATH "")
set(CMAKE_LINKER "${MOA_LLVM_ROOT}/bin/lld-link" CACHE FILEPATH "")
set(CMAKE_AR "${MOA_LLVM_ROOT}/bin/llvm-lib" CACHE FILEPATH "")
set(CMAKE_RC_COMPILER "${MOA_LLVM_ROOT}/bin/llvm-rc" CACHE FILEPATH "")
set(CMAKE_MT "${MOA_LLVM_ROOT}/bin/llvm-mt" CACHE FILEPATH "")

# The headers of the SDK use names with different letter cases. Linux sees those names as different files. The overlay
# tells clang-cl and lld-link to ignore the letter case, and the files of the SDK do not change.
set(_moa_overlay "${CMAKE_BINARY_DIR}/winsysroot-overlay.json")
if (DEFINED ENV{MOA_WINSYSROOT_OVERLAY})
  set(_moa_overlay "$ENV{MOA_WINSYSROOT_OVERLAY}")
else ()
  set(ENV{MOA_WINSYSROOT_OVERLAY} "${_moa_overlay}")
endif ()
if (NOT EXISTS "${_moa_overlay}")
  find_program(MOA_PYTHON NAMES python3 REQUIRED NO_CMAKE_FIND_ROOT_PATH)
  execute_process(
    COMMAND "${MOA_PYTHON}" "${CMAKE_CURRENT_LIST_DIR}/make_overlay.py" "${MOA_WINSYSROOT}" "${_moa_overlay}"
            COMMAND_ERROR_IS_FATAL ANY
  )
endif ()

set(_moa_compile "--target=x86_64-pc-windows-msvc /winsysroot \"${MOA_WINSYSROOT}\" -Xclang -ivfsoverlay -Xclang \"${_moa_overlay}\"")
foreach (_language C CXX)
  set(CMAKE_${_language}_FLAGS_INIT "${_moa_compile} ${VCPKG_${_language}_FLAGS}")
  set(CMAKE_${_language}_FLAGS_DEBUG_INIT "${VCPKG_${_language}_FLAGS_DEBUG}")
  set(CMAKE_${_language}_FLAGS_RELEASE_INIT "${VCPKG_${_language}_FLAGS_RELEASE}")
endforeach ()
string(APPEND CMAKE_CXX_FLAGS_INIT " /EHsc")
foreach (_kind EXE SHARED MODULE)
  set(CMAKE_${_kind}_LINKER_FLAGS_INIT
      "/winsysroot:\"${MOA_WINSYSROOT}\" /vfsoverlay:\"${_moa_overlay}\" /machine:x64 ${VCPKG_LINKER_FLAGS}"
  )
endforeach ()
set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT Embedded)

# The packages of vcpkg use the C runtime of the triplet. The projects set the same static C runtime themselves.
set(CMAKE_POLICY_DEFAULT_CMP0091 NEW)
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES VCPKG_CRT_LINKAGE)
if (VCPKG_CRT_LINKAGE STREQUAL "static")
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>" CACHE STRING "")
  # A project with an old cmake_minimum_required (bgfx) ignores CMAKE_MSVC_RUNTIME_LIBRARY and gets /MD from the
  # default flags. Put the static runtime in the flags of each configuration, as the Windows toolchain of vcpkg does.
  foreach (_language C CXX)
    set(CMAKE_${_language}_FLAGS_DEBUG "/MTd /Z7 /Ob0 /Od /RTC1 ${VCPKG_${_language}_FLAGS_DEBUG}" CACHE STRING "")
    set(CMAKE_${_language}_FLAGS_RELEASE "/MT /O2 /Oi /Gy /DNDEBUG /Z7 ${VCPKG_${_language}_FLAGS_RELEASE}" CACHE STRING "")
    set(CMAKE_${_language}_FLAGS_RELWITHDEBINFO "/MT /Z7 /O2 /Ob1 /DNDEBUG" CACHE STRING "")
    set(CMAKE_${_language}_FLAGS_MINSIZEREL "/MT /O1 /Ob1 /DNDEBUG" CACHE STRING "")
  endforeach ()
endif ()

# The tests are Windows programs. Wine runs them in a prefix of the project.
set(CMAKE_CROSSCOMPILING_EMULATOR "${CMAKE_CURRENT_LIST_DIR}/wine-run.sh")

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
