# Compile bgfx shaders into C headers at build time, with exact dependency tracking.
#
# The bgfx_compile_shaders() function of the bgfx package knows only the .sc file and varying.def.sc. If a shader
# includes another file (a .sh file, or a .sc file that variants share), a change to that file does not rebuild the
# shader, and an old build folder keeps old shaders. This module prevents that:
#
# - Each shader for each renderer is its own build step, so the build runs them in parallel and rebuilds only the
#   steps that need it.
# - shaderc writes a depfile (--depends) with every file that it read: the includes, bgfx_shader.sh and
#   varying.def.sc. Ninja reads the depfile, so a change to any of these files rebuilds exactly the shaders that read
#   it, and a build with no change rebuilds nothing.
# - The module compiles only the renderers that the embedded shader table of the platform uses.
#
# moa_compile_shaders(
#   TYPE VERTEX|FRAGMENT|COMPUTE
#   SHADERS files...
#   VARYING_DEF file
#   OUTPUT_DIR directory
#   OUT_FILES_VAR variable          # gets the generated headers; add them to the sources of a target
#   [INCLUDE_DIRS directories...]
# )
#
# The output is <OUTPUT_DIR>/<renderer folder>/<shader>.sc.bin.h, which defines the array <shader>_<renderer>, as
# BGFX_EMBEDDED_SHADER() expects.

if (NOT CMAKE_GENERATOR MATCHES "Ninja")
  message(WARNING "Shaders need a Ninja generator for exact dependency tracking. "
                  "Other generators rebuild a shader only when its own file changes.")
endif ()

# The renderers of the embedded shader table (bgfx/embedded_shader.h), for each platform. Each entry is
# profile:folder:suffix:platform, where profile is the shaderc profile, folder the output folder, suffix the end of the
# array name, and platform the shaderc platform. SPIR-V always uses LINUX, as the bgfx package does. The targets of the
# project are Vulkan (spirv), Direct3D 11 and 12 (dx11) and WebGL 2 (essl 300).
function (_moa_shader_profiles out)
  if (EMSCRIPTEN)
    set(profiles "300_es:essl:essl:ASM_JS" "spirv:spirv:spv:LINUX")
  elseif (WIN32)
    set(profiles "150:glsl:glsl:WINDOWS" "300_es:essl:essl:WINDOWS" "spirv:spirv:spv:LINUX" "s_5_0:dx11:dx11:WINDOWS")
  elseif (APPLE)
    set(profiles "150:glsl:glsl:OSX" "300_es:essl:essl:OSX" "spirv:spirv:spv:LINUX" "metal:metal:mtl:OSX")
  elseif (ANDROID)
    set(profiles "300_es:essl:essl:ANDROID" "spirv:spirv:spv:LINUX")
  else ()
    set(profiles "150:glsl:glsl:LINUX" "300_es:essl:essl:LINUX" "spirv:spirv:spv:LINUX")
  endif ()
  set(${out} "${profiles}" PARENT_SCOPE)
endfunction ()

# On a Linux host that builds for Windows, copy the Windows shaderc of the vcpkg feature windows-shaderc and the HLSL
# compiler of the Windows SDK into one folder of the build. Give an empty value on other hosts.
function (_moa_windows_shaderc out)
  set(${out} "" PARENT_SCOPE)
  if (NOT (WIN32 AND CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_CROSSCOMPILING_EMULATOR))
    return()
  endif ()
  set(shaderc "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/tools/bgfx/shaderc.exe")
  file(GLOB compilers "${MOA_WINSYSROOT}/Windows Kits/10/bin/*/x64/d3dcompiler_47.dll")
  if (NOT EXISTS "${shaderc}" OR NOT compilers)
    message(FATAL_ERROR "The Direct3D shaders need ${shaderc} (vcpkg feature windows-shaderc) and d3dcompiler_47.dll of "
                        "the Windows SDK in MOA_WINSYSROOT.")
  endif ()
  list(SORT compilers)
  list(GET compilers -1 compiler)
  set(folder "${CMAKE_BINARY_DIR}/windows-shaderc")
  file(COPY "${shaderc}" "${compiler}" DESTINATION "${folder}")
  set(${out} "${folder}/shaderc.exe" PARENT_SCOPE)
endfunction ()

function (moa_compile_shaders)
  cmake_parse_arguments(ARGS "" "TYPE;VARYING_DEF;OUTPUT_DIR;OUT_FILES_VAR" "SHADERS;INCLUDE_DIRS" ${ARGN})
  if (ARGS_TYPE STREQUAL "VERTEX")
    set(type v)
  elseif (ARGS_TYPE STREQUAL "FRAGMENT")
    set(type f)
  elseif (ARGS_TYPE STREQUAL "COMPUTE")
    set(type c)
  else ()
    message(FATAL_ERROR "moa_compile_shaders: TYPE must be VERTEX, FRAGMENT or COMPUTE")
  endif ()

  set(includes "")
  foreach (directory ${BGFX_SHADER_INCLUDE_PATH} ${ARGS_INCLUDE_DIRS})
    list(APPEND includes -i "${directory}")
  endforeach ()
  get_filename_component(varying "${ARGS_VARYING_DEF}" ABSOLUTE)

  _moa_shader_profiles(profiles)
  _moa_windows_shaderc(windows_shaderc)
  # With the feature windows-shaderc, the target bgfx::shaderc is the Windows program. The other renderers use the
  # shaderc of the host.
  set(shaderc bgfx::shaderc)
  if (windows_shaderc)
    set(shaderc "${VCPKG_INSTALLED_DIR}/${VCPKG_HOST_TRIPLET}/tools/bgfx/shaderc")
  endif ()
  set(outputs "")
  foreach (shader ${ARGS_SHADERS})
    get_filename_component(source "${shader}" ABSOLUTE)
    get_filename_component(file_name "${shader}" NAME)
    get_filename_component(base_name "${shader}" NAME_WE)
    foreach (entry ${profiles})
      string(REPLACE ":" ";" fields "${entry}")
      list(GET fields 0 profile)
      list(GET fields 1 folder)
      list(GET fields 2 suffix)
      list(GET fields 3 platform)
      set(output "${ARGS_OUTPUT_DIR}/${folder}/${file_name}.bin.h")
      if (folder STREQUAL "dx11" AND windows_shaderc)
        # The shaderc of Linux has no HLSL compiler. Wine runs the Windows shaderc, which uses the compiler of the
        # Windows SDK. The depfile has the paths as the command gives them, so Ninja can read it.
        add_custom_command(
          OUTPUT "${output}"
          COMMAND ${CMAKE_COMMAND} -E make_directory "${ARGS_OUTPUT_DIR}/${folder}"
          COMMAND
            ${CMAKE_COMMAND} -E env WINEDLLOVERRIDES=d3dcompiler_47=n ${CMAKE_CROSSCOMPILING_EMULATOR} "${windows_shaderc}"
            -f "${source}" -o "${output}" --type ${type} --platform ${platform} -p ${profile} --varyingdef "${varying}"
            ${includes} --bin2c ${base_name}_${suffix} --depends --Werror "$<IF:$<CONFIG:Debug>,-O;0;--debug,-O;3>"
          MAIN_DEPENDENCY "${source}"
          DEPENDS "${varying}" "${windows_shaderc}"
          DEPFILE "${output}.d"
          COMMAND_EXPAND_LISTS
          COMMENT "Compile the shader ${file_name} for ${folder} with Wine"
          VERBATIM
        )
        list(APPEND outputs "${output}")
        continue()
      endif ()
      add_custom_command(
        OUTPUT "${output}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${ARGS_OUTPUT_DIR}/${folder}"
        COMMAND
          ${shaderc} -f "${source}" -o "${output}" --type ${type} --platform ${platform} -p ${profile} --varyingdef
          "${varying}" ${includes} --bin2c ${base_name}_${suffix} --depends --Werror
          "$<IF:$<CONFIG:Debug>,-O;0;--debug,-O;3>"
        MAIN_DEPENDENCY "${source}"
        DEPENDS "${varying}" ${shaderc}
        DEPFILE "${output}.d"
        COMMAND_EXPAND_LISTS
        COMMENT "Compile the shader ${file_name} for ${folder}"
        VERBATIM
      )
      list(APPEND outputs "${output}")
    endforeach ()
  endforeach ()
  set(${ARGS_OUT_FILES_VAR} "${outputs}" PARENT_SCOPE)
endfunction ()
