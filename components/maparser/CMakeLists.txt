find_package(nlohmann_json CONFIG REQUIRED)

# The function table of the game build goes into the library as bytes, so the editor and the tests need no file.
set(MAPARSER_FUNCTIONS_JSON "${CMAKE_CURRENT_SOURCE_DIR}/data/maparser_functions.json")
set(MAPARSER_FUNCTIONS_CPP "${CMAKE_CURRENT_BINARY_DIR}/BuiltInFunctions.cpp")
add_custom_command(
  OUTPUT "${MAPARSER_FUNCTIONS_CPP}"
  COMMAND ${CMAKE_COMMAND} -DINPUT=${MAPARSER_FUNCTIONS_JSON} -DOUTPUT=${MAPARSER_FUNCTIONS_CPP} -P
          "${CMAKE_CURRENT_SOURCE_DIR}/EmbedFunctionTable.cmake"
  DEPENDS "${MAPARSER_FUNCTIONS_JSON}" "${CMAKE_CURRENT_SOURCE_DIR}/EmbedFunctionTable.cmake"
  COMMENT "Embedding the MAParser function table"
  VERBATIM
)

add_library(
  maparser STATIC
  include/moa/maparser/Functions.h
  include/moa/maparser/Script.h
  include/moa/maparser/ScriptEdit.h
  include/moa/maparser/TableStatement.h
  src/Functions.cpp
  src/Script.cpp
  src/ScriptEdit.cpp
  src/TableStatement.cpp
  "${MAPARSER_FUNCTIONS_CPP}"
)
target_include_directories(maparser PUBLIC include)
target_link_libraries(maparser PUBLIC moa_common PRIVATE nlohmann_json::nlohmann_json)
moa_set_warnings(maparser)
