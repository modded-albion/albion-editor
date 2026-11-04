add_library(
  terrain STATIC
  include/moa/terrain/GridRect.h
  include/moa/terrain/Heightfield.h
  include/moa/terrain/LandBrush.h
  include/moa/terrain/LandMaps.h
  include/moa/terrain/SceneTrees.h
  include/moa/terrain/SplatMaterial.h
  include/moa/terrain/TerrainData.h
  include/moa/terrain/TerrainWrite.h
  src/Heightfield.cpp
  src/LandBrush.cpp
  src/LandMaps.cpp
  src/SceneTrees.cpp
  src/SplatMaterial.cpp
  src/TerrainData.cpp
  src/TerrainWrite.cpp
)
target_include_directories(terrain PUBLIC include)
target_link_libraries(terrain PUBLIC moa_common unityfs)
moa_set_warnings(terrain)
