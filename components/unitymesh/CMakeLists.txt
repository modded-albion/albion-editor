add_library(
  unitymesh STATIC
  include/moa/unitymesh/BuildingDesign.h
  include/moa/unitymesh/BuiltinMesh.h
  include/moa/unitymesh/PrefabTree.h
  include/moa/unitymesh/RoadSet.h
  include/moa/unitymesh/RuntimeMesh.h
  include/moa/unitymesh/SceneScan.h
  include/moa/unitymesh/UnityMaterial.h
  include/moa/unitymesh/UnityMesh.h
  include/moa/unitymesh/UnityMeshWriter.h
  include/moa/unitymesh/UnityModel.h
  include/moa/unitymesh/UnityTexture.h
  src/Bc6h.cpp
  src/Bc6h.h
  src/BuildingDesign.cpp
  src/BuiltinMesh.cpp
  src/PrefabTree.cpp
  src/RoadSet.cpp
  src/RuntimeMesh.cpp
  src/SceneScan.cpp
  src/UnityMaterial.cpp
  src/UnityMesh.cpp
  src/UnityMeshWriter.cpp
  src/UnityModel.cpp
  src/UnityTexture.cpp
)
target_include_directories(unitymesh PUBLIC include)
target_link_libraries(unitymesh PUBLIC moa_common moa_mesh unityfs PRIVATE bgfx::bimg_decode bgfx::bimg bgfx::bx glm::glm)
moa_set_warnings(unitymesh)

# The runtime mesh from a model encodes PNG images with the gltf component. Only the tools and the tests build the
# gltf component, thus this part is a different library.
if (MOA_BUILD_TOOLS OR MOA_BUILD_TESTS)
  add_library(unitymesh_runtime STATIC include/moa/unitymesh/RuntimeMeshFromModel.h src/RuntimeMeshFromModel.cpp)
  target_link_libraries(unitymesh_runtime PUBLIC unitymesh moa_common moa_mesh PRIVATE gltf glm::glm)
  moa_set_warnings(unitymesh_runtime)
endif ()
