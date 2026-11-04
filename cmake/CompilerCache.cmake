# Use sccache as the compiler launcher if MOA_USE_SCCACHE is ON. sccache reads its folder and server port from the
# environment variables SCCACHE_DIR and SCCACHE_SERVER_PORT. MSVC can put a compile into the cache only with debug
# information in the object file (/Z7), so the Windows presets set CMAKE_MSVC_DEBUG_INFORMATION_FORMAT to Embedded.
#
# Without sccache, the build continues with no launcher.

option(MOA_USE_SCCACHE "Use sccache as the compiler launcher" OFF)

if (MOA_USE_SCCACHE AND NOT EMSCRIPTEN AND NOT CMAKE_CXX_COMPILER_LAUNCHER)
  find_program(MOA_SCCACHE sccache)
  if (MOA_SCCACHE)
    set(CMAKE_C_COMPILER_LAUNCHER "${MOA_SCCACHE}")
    set(CMAKE_CXX_COMPILER_LAUNCHER "${MOA_SCCACHE}")
    message(STATUS "Compiler cache: ${MOA_SCCACHE}, folder $ENV{SCCACHE_DIR}, port $ENV{SCCACHE_SERVER_PORT}")
  else ()
    message(STATUS "Compiler cache: sccache is not on the PATH; the build continues without it")
  endif ()
endif ()
