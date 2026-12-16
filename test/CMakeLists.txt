find_package(GTest CONFIG REQUIRED)
include(GoogleTest)

add_executable(
  moa_tests
  test_BinaryReader.cpp
  test_BuildingDesign.cpp
  test_BundleStreamWriter.cpp
  test_ByteSource.cpp
  test_CameraControl.cpp
  test_CustomContentEditing.cpp
  test_Districts.cpp
  test_GameState.cpp
  test_HandPowerEditing.cpp
  test_HandPowers.cpp
  test_JsonText.cpp
  test_Lighting.cpp
  test_MaParser.cpp
  test_FrameStats.cpp
  test_Gizmo.cpp
  test_ManagedReader.cpp
  test_MapOverride.cpp
  test_ModZip.cpp
  test_Gltf.cpp
  test_MapEditing.cpp
  test_ObjectModel.cpp
  test_ObjectPlacing.cpp
  test_PathShapes.cpp
  test_Paths.cpp
  test_PrefabTree.cpp
  test_QuestEditing.cpp
  test_QuestSave.cpp
  test_Regions.cpp
  test_Renderer.cpp
  test_Resources.cpp
  test_RuntimeMesh.cpp
  test_SceneScan.cpp
  test_ScriptEditing.cpp
  test_SerializedFile.cpp
  test_SplatMaterial.cpp
  test_TableStatementEditing.cpp
  test_TableStatements.cpp
  test_SerializedFileWriter.cpp
  test_TextAssetPatch.cpp
  test_Terrain.cpp
  test_LandCommands.cpp
  test_LandEdit.cpp
  test_LandMaps.cpp
  test_UnityFsBundle.cpp
  test_UnityMesh.cpp
  test_UnityTexture.cpp
  test_Window.cpp
)
target_link_libraries(moa_tests PRIVATE moa_engine unityfs gamestate unitymesh unitymesh_runtime lighting gltf managed terrain mapoverride modzip maparser GTest::gtest_main)
# The pure parts of the custom objects have tests.
target_sources(
  moa_tests
  PRIVATE moa_mod/objects/test_CarriableMerge.cpp
          moa_mod/objects/test_KnackMerge.cpp
          moa_mod/objects/test_Pack.cpp
          moa_mod/objects/test_PackTables.cpp
          moa_mod/objects/test_PackWriter.cpp
          moa_mod/objects/test_TemplatePlan.cpp
          moa_mod/objects/test_TypedMerge.cpp
)
target_link_libraries(moa_tests PRIVATE moa_mod_objects)
moa_set_warnings(moa_tests)
moa_precompile_headers(moa_tests ${MOA_PCH_TESTS})
# A static triplet builds no DLLs, and the copy refuses an empty list.
if (WIN32 AND NOT VCPKG_TARGET_TRIPLET MATCHES "-static")
  add_custom_command(
    TARGET moa_tests
    POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_RUNTIME_DLLS:moa_tests> $<TARGET_FILE_DIR:moa_tests>
    COMMAND_EXPAND_LISTS
  )
endif ()
# Test discovery runs the test program; under load it can need more than the 5 s default.
gtest_discover_tests(moa_tests DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60)
