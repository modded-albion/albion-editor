set(shader_folder ${CMAKE_CURRENT_SOURCE_DIR}/Graphics/Shaders)
set(generated_folder ${CMAKE_CURRENT_BINARY_DIR}/Shaders/generated)
moa_compile_shaders(
  TYPE VERTEX
  SHADERS ${shader_folder}/vs_imgui.sc
  VARYING_DEF ${shader_folder}/varying.def.sc
  OUTPUT_DIR ${generated_folder}
  OUT_FILES_VAR vertex_shaders
  INCLUDE_DIRS ${shader_folder}
)
moa_compile_shaders(
  TYPE FRAGMENT
  SHADERS ${shader_folder}/fs_imgui.sc
  VARYING_DEF ${shader_folder}/varying.def.sc
  OUTPUT_DIR ${generated_folder}
  OUT_FILES_VAR fragment_shaders
  INCLUDE_DIRS ${shader_folder}
)

# The shaders of the 3D view: the land and the boxes of the map objects.
moa_compile_shaders(
  TYPE VERTEX
  SHADERS ${shader_folder}/vs_land.sc ${shader_folder}/vs_marker.sc ${shader_folder}/vs_sea.sc
  VARYING_DEF ${shader_folder}/varying_scene.def.sc
  OUTPUT_DIR ${generated_folder}
  OUT_FILES_VAR scene_vertex_shaders
  INCLUDE_DIRS ${shader_folder}
)
moa_compile_shaders(
  TYPE FRAGMENT
  SHADERS ${shader_folder}/fs_land.sc ${shader_folder}/fs_marker.sc ${shader_folder}/fs_sea.sc ${shader_folder}/fs_shadow_land.sc
  VARYING_DEF ${shader_folder}/varying_scene.def.sc
  OUTPUT_DIR ${generated_folder}
  OUT_FILES_VAR scene_fragment_shaders
  INCLUDE_DIRS ${shader_folder}
)

# The shaders of the lines in the 3D view: the paths.
moa_compile_shaders(
  TYPE VERTEX
  SHADERS ${shader_folder}/vs_line.sc
  VARYING_DEF ${shader_folder}/varying_line.def.sc
  OUTPUT_DIR ${generated_folder}
  OUT_FILES_VAR line_vertex_shaders
  INCLUDE_DIRS ${shader_folder}
)
moa_compile_shaders(
  TYPE FRAGMENT
  SHADERS ${shader_folder}/fs_line.sc
  VARYING_DEF ${shader_folder}/varying_line.def.sc
  OUTPUT_DIR ${generated_folder}
  OUT_FILES_VAR line_fragment_shaders
  INCLUDE_DIRS ${shader_folder}
)

# The shaders of the prefab models in the 3D view.
moa_compile_shaders(
  TYPE VERTEX
  SHADERS ${shader_folder}/vs_model.sc
  VARYING_DEF ${shader_folder}/varying_model.def.sc
  OUTPUT_DIR ${generated_folder}
  OUT_FILES_VAR model_vertex_shaders
  INCLUDE_DIRS ${shader_folder}
)
moa_compile_shaders(
  TYPE FRAGMENT
  SHADERS ${shader_folder}/fs_model.sc ${shader_folder}/fs_shadow_model.sc ${shader_folder}/fs_water.sc
  VARYING_DEF ${shader_folder}/varying_model.def.sc
  OUTPUT_DIR ${generated_folder}
  OUT_FILES_VAR model_fragment_shaders
  INCLUDE_DIRS ${shader_folder}
)

# The shaders that draw the whole screen: the skybox and the post-processing of the 3D view.
moa_compile_shaders(
  TYPE VERTEX
  SHADERS ${shader_folder}/vs_screen.sc
  VARYING_DEF ${shader_folder}/varying_screen.def.sc
  OUTPUT_DIR ${generated_folder}
  OUT_FILES_VAR screen_vertex_shaders
  INCLUDE_DIRS ${shader_folder}
)
moa_compile_shaders(
  TYPE FRAGMENT
  SHADERS ${shader_folder}/fs_sky.sc ${shader_folder}/fs_bloom_prefilter.sc ${shader_folder}/fs_bloom_blur.sc
          ${shader_folder}/fs_bloom_upsample.sc ${shader_folder}/fs_post.sc
  VARYING_DEF ${shader_folder}/varying_screen.def.sc
  OUTPUT_DIR ${generated_folder}
  OUT_FILES_VAR screen_fragment_shaders
  INCLUDE_DIRS ${shader_folder}
)

add_library(
  moa_engine STATIC
  ECS/Archetypes/DistrictArchetypes.cpp
  ECS/Archetypes/DistrictArchetypes.h
  ECS/Archetypes/HandPowerArchetypes.cpp
  ECS/Archetypes/HandPowerArchetypes.h
  ECS/Archetypes/MapObjectArchetypes.cpp
  ECS/Archetypes/MapObjectArchetypes.h
  ECS/Archetypes/PathArchetypes.cpp
  ECS/Archetypes/PathArchetypes.h
  ECS/Archetypes/PopulationArchetypes.cpp
  ECS/Archetypes/PopulationArchetypes.h
  ECS/Archetypes/QuestArchetypes.cpp
  ECS/Archetypes/QuestArchetypes.h
  ECS/Archetypes/RegionArchetypes.cpp
  ECS/Archetypes/RegionArchetypes.h
  ECS/Archetypes/ScriptArchetypes.cpp
  ECS/Archetypes/ScriptArchetypes.h
  ECS/Archetypes/TableStatementArchetypes.cpp
  ECS/Archetypes/TableStatementArchetypes.h
  ECS/Commands/Commands.cpp
  ECS/Commands/CustomContentCommands.cpp
  ECS/Commands/CustomContentCommands.h
  ECS/Commands/DistrictCommands.cpp
  ECS/Commands/DistrictCommands.h
  ECS/Commands/HandPowerCommands.cpp
  ECS/Commands/HandPowerCommands.h
  ECS/Commands/LandCommands.cpp
  ECS/Commands/LandCommands.h
  ECS/Commands/PathCommands.cpp
  ECS/Commands/PathCommands.h
  ECS/Commands/QuestCommands.cpp
  ECS/Commands/QuestCommands.h
  ECS/Commands/ScriptCommands.cpp
  ECS/Commands/ScriptCommands.h
  ECS/Commands/TableStatementCommands.cpp
  ECS/Commands/TableStatementCommands.h
  ECS/Commands/Commands.h
  ECS/Components/Camera.h
  ECS/Components/CustomContent.h
  ECS/Components/DistrictEntities.h
  ECS/Components/Districts.h
  ECS/Components/Editing.h
  ECS/Components/FrameTimings.h
  ECS/Components/HandPowers.h
  ECS/Components/Land.h
  ECS/Components/Lighting.h
  ECS/Components/MapObject.h
  ECS/Components/MapObjects.h
  ECS/Components/MapPaths.h
  ECS/Components/ObjectModel.h
  ECS/Components/Placement.h
  ECS/Components/Population.h
  ECS/Components/Quests.h
  ECS/Components/Regions.h
  ECS/Components/ScriptTargets.h
  ECS/Components/Scripts.h
  ECS/Components/TableStatements.h
  ECS/Components/Transform.h
  ECS/Registry.h
  ECS/Systems/CommandSystemInterface.h
  ECS/Systems/Implementations/CommandSystem.cpp
  ECS/Systems/Implementations/CommandSystem.h
  ECS/Systems/Implementations/LightingSystem.cpp
  ECS/Systems/Implementations/LightingSystem.h
  ECS/Systems/Implementations/ObjectModelSystem.cpp
  ECS/Systems/Implementations/ObjectModelSystem.h
  ECS/Systems/Implementations/PathShapeSystem.cpp
  ECS/Systems/Implementations/PathShapeSystem.h
  ECS/Systems/LightingRules.cpp
  ECS/Systems/LightingRules.h
  ECS/Systems/LightingSystemInterface.h
  ECS/Systems/ObjectModelRules.cpp
  ECS/Systems/ObjectModelRules.h
  ECS/Systems/ObjectModelSystemInterface.h
  ECS/Systems/PathShapeSystemInterface.h
  Editor/CameraControl.cpp
  Editor/CustomContent.cpp
  Editor/CustomContent.h
  Editor/DistrictGeometry.cpp
  Editor/DistrictGeometry.h
  Editor/Gizmo.cpp
  Editor/Gizmo.h
  Editor/CameraControl.h
  Editor/ExportCheck.cpp
  Editor/ExportCheck.h
  Editor/FrameStats.cpp
  Editor/FrameStats.h
  Editor/GameDataCopy.cpp
  Editor/GameDataCopy.h
  Editor/MapSaver.cpp
  Editor/MapSaver.h
  Editor/PathGeometry.cpp
  Editor/PathGeometry.h
  Editor/PathSpline.cpp
  Editor/PathSpline.h
  Editor/Placing.cpp
  Editor/Placing.h
  Editor/RegionReferences.cpp
  Editor/RegionReferences.h
  Editor/TableStatements.cpp
  Editor/TableStatements.h
  Graphics/ImGuiRenderer.cpp
  Graphics/ImGuiRenderer.h
  Graphics/LandMaterial.cpp
  Graphics/LandMaterial.h
  Graphics/LineRenderer.cpp
  Graphics/LineRenderer.h
  Graphics/ModelGpu.cpp
  Graphics/ModelGpu.h
  Graphics/ModelMaterialBinding.cpp
  Graphics/ModelMaterialBinding.h
  Graphics/ModelRenderer.cpp
  Graphics/ModelRenderer.h
  Graphics/RenderTarget.cpp
  Graphics/RenderTarget.h
  Graphics/PostProcess.cpp
  Graphics/PostProcess.h
  Graphics/SkyRenderer.cpp
  Graphics/SkyRenderer.h
  Graphics/Renderer.cpp
  Graphics/Renderer.h
  Graphics/ScreenShots.cpp
  Graphics/ScreenShots.h
  Graphics/SceneRenderers.cpp
  Graphics/SceneryCulling.cpp
  Graphics/ShadowMap.cpp
  Graphics/ShadowMap.h
  Graphics/SceneryCulling.h
  Graphics/SceneRenderers.h
  Graphics/Shaders/fs_imgui.sc
  Graphics/Shaders/fs_land.sc
  Graphics/Shaders/fs_line.sc
  Graphics/Shaders/fs_marker.sc
  Graphics/Shaders/fs_model.sc
  Graphics/Shaders/fs_sea.sc
  Graphics/Shaders/scene_lighting.sh
  Graphics/Shaders/varying_scene.def.sc
  Graphics/Shaders/vs_land.sc
  Graphics/Shaders/vs_line.sc
  Graphics/Shaders/varying_line.def.sc
  Graphics/Shaders/varying_model.def.sc
  Graphics/Shaders/vs_marker.sc
  Graphics/Shaders/vs_model.sc
  Graphics/Shaders/vs_sea.sc
  Graphics/Shaders/varying.def.sc
  Graphics/Shaders/vs_imgui.sc
  Locator.cpp
  Locator.h
  Resources/FlowScriptLoader.cpp
  Resources/CustomPack.cpp
  Resources/CustomPack.h
  Resources/GameDataChanges.cpp
  Resources/GameDataChanges.h
  Resources/GameDataExport.cpp
  Resources/GameDataExport.h
  Resources/GameDataExportInterface.h
  Resources/LandMaterialLoader.cpp
  Resources/LightingLoader.cpp
  Resources/MapOverrideExport.cpp
  Resources/Loaders.cpp
  Resources/Loaders.h
  Resources/MergeModel.cpp
  Resources/ModelQueue.cpp
  Resources/ModelQueue.h
  Resources/RoadSetsLoader.cpp
  Resources/Scenery.cpp
  Resources/Scenery.h
  Resources/Resources.h
  Resources/ResourcesInterface.h
  Resources/ResourceTypes.h
  Window/Window.cpp
  Window/Window.h
  ${vertex_shaders}
  ${fragment_shaders}
  ${scene_vertex_shaders}
  ${scene_fragment_shaders}
  ${model_vertex_shaders}
  ${model_fragment_shaders}
  ${screen_vertex_shaders}
  ${screen_fragment_shaders}
  ${line_vertex_shaders}
  ${line_fragment_shaders}
)
target_include_directories(moa_engine PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(
  moa_engine
  PUBLIC SDL3::SDL3
         bgfx::bgfx
         EnTT::EnTT
         gamestate
         maparser
         terrain
         mapoverride
         modzip
         unityfs
         unitymesh
         lighting
         imgui::imgui
         spdlog::spdlog
         glm::glm
)
moa_set_warnings(moa_engine)
# The custom content (spells, weapons, throwables) needs the glTF reader and the pack format of the custom objects. Only
# the desktop builds have them.
if (TARGET gltf AND TARGET unitymesh_runtime AND TARGET moa_mod_objects)
  target_compile_definitions(moa_engine PUBLIC MOA_CUSTOM_CONTENT=1)
  target_link_libraries(moa_engine PUBLIC gltf unitymesh_runtime PRIVATE moa_mod_objects)
  target_include_directories(moa_engine PUBLIC ${PROJECT_SOURCE_DIR}/components/modobjects/include)
  find_package(nlohmann_json CONFIG REQUIRED)
  target_link_libraries(moa_engine PUBLIC nlohmann_json::nlohmann_json)
endif ()
moa_precompile_headers(moa_engine ${MOA_PCH_ENGINE})

if (MOA_BUILD_TESTS AND CMAKE_GENERATOR MATCHES "Ninja")
  # Each shader must rebuild when a file that it includes changes.
  string(REPLACE ";" "|" shader_outputs
                 "${vertex_shaders};${fragment_shaders};${scene_vertex_shaders};${scene_fragment_shaders};${model_vertex_shaders};${model_fragment_shaders};${screen_vertex_shaders};${screen_fragment_shaders};${line_vertex_shaders};${line_fragment_shaders}")
  add_test(
    NAME Shaders.TrackIncludes
    COMMAND ${CMAKE_COMMAND} -DNINJA=${CMAKE_MAKE_PROGRAM} -DBUILD_DIR=${CMAKE_BINARY_DIR} -DOUTPUTS=${shader_outputs} -P
            ${PROJECT_SOURCE_DIR}/cmake/CheckShaderDeps.cmake
  )
endif ()
