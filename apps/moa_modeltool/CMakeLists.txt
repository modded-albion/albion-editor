add_executable(moa_modeltool main.cpp NewObject.cpp NewObject.h)
target_link_libraries(moa_modeltool PRIVATE unitymesh unitymesh_runtime moa_mod_objects gltf managed cxxopts::cxxopts spdlog::spdlog)
moa_set_warnings(moa_modeltool)

# A static triplet builds no DLLs, and the copy refuses an empty list.
if (WIN32 AND NOT VCPKG_TARGET_TRIPLET MATCHES "-static")
  add_custom_command(
    TARGET moa_modeltool
    POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_RUNTIME_DLLS:moa_modeltool> $<TARGET_FILE_DIR:moa_modeltool>
    COMMAND_EXPAND_LISTS
  )
endif ()
