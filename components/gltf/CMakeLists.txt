find_package(Stb REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)

add_library(gltf STATIC include/moa/gltf/Gltf.h src/AssetInfo.cpp src/Gltf.cpp src/Png.cpp src/Png.h)
target_include_directories(gltf PUBLIC include PRIVATE ${Stb_INCLUDE_DIR})
target_link_libraries(gltf PUBLIC moa_common moa_mesh PRIVATE fastgltf::fastgltf nlohmann_json::nlohmann_json)
moa_set_warnings(gltf)
