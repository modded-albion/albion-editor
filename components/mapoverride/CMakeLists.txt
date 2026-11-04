# The map overrides: the files of edited map data that the mod loader gives to the game, and their checks. The
# editor and the tests link this library. The sources use only the standard library, moa_common and nlohmann_json.
find_package(nlohmann_json CONFIG REQUIRED)

add_library(
  mapoverride STATIC
  include/moa/mapoverride/MapOverride.h
  include/moa/mapoverride/Sha1.h
  src/MapOverride.cpp
  src/Sha1.cpp
)
target_include_directories(mapoverride PUBLIC include)
target_link_libraries(mapoverride PUBLIC moa_common PRIVATE nlohmann_json::nlohmann_json)
moa_set_warnings(mapoverride)
