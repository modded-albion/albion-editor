# The mod zips: a zip reader and writer in memory (miniz), the checks of the entry names, and the file mod.json. The
# editor and the tests link this library. The sources use only the standard library, moa_common, nlohmann_json and miniz.
find_package(nlohmann_json CONFIG REQUIRED)
include(${PROJECT_SOURCE_DIR}/cmake/Miniz.cmake)

set(MOA_MODZIP_SOURCES
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ModInfo.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/Zip.cpp
    CACHE INTERNAL ""
)

# miniz is not our code: it gets no warning flags.
add_library(moa_miniz STATIC ${MOA_MINIZ_SOURCES})
target_include_directories(moa_miniz PUBLIC ${MOA_MINIZ_DIR} ${MOA_MINIZ_CONFIG_DIR})
target_compile_definitions(moa_miniz PUBLIC ${MOA_MINIZ_DEFINITIONS})
target_compile_options(moa_miniz PRIVATE $<IF:$<C_COMPILER_ID:MSVC>,/W0,-w>)

add_library(modzip STATIC include/moa/modzip/ModInfo.h include/moa/modzip/Zip.h ${MOA_MODZIP_SOURCES})
target_include_directories(modzip PUBLIC include)
target_link_libraries(modzip PUBLIC moa_common PRIVATE moa_miniz nlohmann_json::nlohmann_json)
moa_set_warnings(modzip)
