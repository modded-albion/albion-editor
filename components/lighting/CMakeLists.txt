add_library(
  lighting STATIC
  include/moa/lighting/LightingData.h
  include/moa/lighting/LightingMath.h
  src/LightingData.cpp
  src/LightingMath.cpp
)
target_include_directories(lighting PUBLIC include)
target_link_libraries(lighting PUBLIC moa_common unityfs)
moa_set_warnings(lighting)
