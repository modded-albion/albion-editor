add_executable(
  moa_editor
  ContentPreview.cpp
  ContentPreview.h
  CustomContentPanel.cpp
  CustomContentPanel.h
  EditPanels.cpp
  EditPanels.h
  ExportCheckDialog.cpp
  ExportCheckDialog.h
  HandPowerPanel.cpp
  HandPowerPanel.h
  InputScript.cpp
  InputScript.h
  LandSculpt.cpp
  LandSculpt.h
  LandView.cpp
  LandView.h
  LightingPanel.cpp
  LightingPanel.h
  MapLoader.cpp
  MapLoader.h
  MapPanel.cpp
  MapPanel.h
  PathLayer.cpp
  PathLayer.h
  PopulationLayer.cpp
  PopulationLayer.h
  PlacePanel.cpp
  PlacePanel.h
  QuestPanel.cpp
  QuestPanel.h
  RegionLayer.cpp
  RegionLayer.h
  RegionPanel.cpp
  RegionPanel.h
  ScriptPanel.cpp
  ScriptPanel.h
  ScriptWidgets.cpp
  ScriptWidgets.h
  TableStatementView.cpp
  TableStatementView.h
  main.cpp
)
target_link_libraries(moa_editor PRIVATE moa_engine unityfs cxxopts::cxxopts)
moa_set_warnings(moa_editor)
moa_precompile_headers(moa_editor ${MOA_PCH_ENGINE})

# A static triplet builds no DLLs, and the copy refuses an empty list.
if (WIN32 AND NOT VCPKG_TARGET_TRIPLET MATCHES "-static")
  # Put the DLLs that vcpkg built next to the program.
  add_custom_command(
    TARGET moa_editor
    POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_RUNTIME_DLLS:moa_editor> $<TARGET_FILE_DIR:moa_editor>
    COMMAND_EXPAND_LISTS
  )
endif ()

if (EMSCRIPTEN)
  # The browser build: an HTML page with the wasm module. Asyncify lets a read of the picked file wait for the
  # browser without a second thread. WebGL 2 is the renderer.
  set_target_properties(moa_editor PROPERTIES SUFFIX ".html")
  target_compile_options(moa_editor PRIVATE -fexceptions)
  target_link_options(
    moa_editor
    PRIVATE
    -fexceptions
    -sASYNCIFY
    -sASYNCIFY_STACK_SIZE=1048576
    -sALLOW_MEMORY_GROWTH
    -sMAX_WEBGL_VERSION=2
    -sMIN_WEBGL_VERSION=2
    -sSTACK_SIZE=2097152
  )
endif ()
