# The pure parts of the custom objects: the pack format, the table merge, the resource paths and the plan of the
# template builder. The editor, the model tool and the tests use them. Each target compiles these sources itself. The
# sources use only the standard library, moa_common, nlohmann_json and the header of the runtime mesh.
find_package(nlohmann_json CONFIG REQUIRED)

set(MOA_MOD_OBJECTS ${CMAKE_CURRENT_SOURCE_DIR})
add_library(moa_mod_objects INTERFACE)
target_sources(
  moa_mod_objects
  INTERFACE ${MOA_MOD_OBJECTS}/include/moa_mod/objects/CarriableMerge.h
            ${MOA_MOD_OBJECTS}/include/moa_mod/objects/KnackMerge.h
            ${MOA_MOD_OBJECTS}/include/moa_mod/objects/Pack.h
            ${MOA_MOD_OBJECTS}/include/moa_mod/objects/PackTables.h
            ${MOA_MOD_OBJECTS}/include/moa_mod/objects/PackWriter.h
            ${MOA_MOD_OBJECTS}/include/moa_mod/objects/TemplatePlan.h
            ${MOA_MOD_OBJECTS}/include/moa_mod/objects/TypedMerge.h
            ${MOA_MOD_OBJECTS}/src/moa_mod/objects/CarriableMerge.cpp
            ${MOA_MOD_OBJECTS}/src/moa_mod/objects/KnackMerge.cpp
            ${MOA_MOD_OBJECTS}/src/moa_mod/objects/Pack.cpp
            ${MOA_MOD_OBJECTS}/src/moa_mod/objects/PackTables.cpp
            ${MOA_MOD_OBJECTS}/src/moa_mod/objects/PackWriter.cpp
            ${MOA_MOD_OBJECTS}/src/moa_mod/objects/TemplatePlan.cpp
            ${MOA_MOD_OBJECTS}/src/moa_mod/objects/TypedMerge.cpp
)
# TemplatePlan uses the RuntimeMesh type. A consumer links unitymesh or compiles RuntimeMesh.cpp itself.
target_include_directories(moa_mod_objects INTERFACE include ${PROJECT_SOURCE_DIR}/components/unitymesh/include)
target_link_libraries(moa_mod_objects INTERFACE moa_common nlohmann_json::nlohmann_json)
