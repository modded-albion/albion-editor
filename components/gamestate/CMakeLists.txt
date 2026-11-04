find_package(nlohmann_json CONFIG REQUIRED)

add_library(
  gamestate STATIC
  include/moa/gamestate/DecorationInfo.h
  include/moa/gamestate/DistrictsWriter.h
  include/moa/gamestate/GameState.h
  include/moa/gamestate/GameStateWriter.h
  include/moa/gamestate/HandPowers.h
  include/moa/gamestate/JsonText.h
  include/moa/gamestate/KnackTable.h
  include/moa/gamestate/MapCheck.h
  include/moa/gamestate/ObjectCatalogue.h
  include/moa/gamestate/QuestSave.h
  include/moa/gamestate/RegionTable.h
  include/moa/gamestate/SaveText.h
  src/DecorationInfo.cpp
  src/DistrictsWriter.cpp
  src/GameState.cpp
  src/GameStateWriter.cpp
  src/HandPowers.cpp
  src/JsonRecord.h
  src/JsonText.cpp
  src/KnackTable.cpp
  src/MapCheck.cpp
  src/ObjectCatalogue.cpp
  src/QuestSave.cpp
  src/RegionTable.cpp
  src/SaveText.cpp
)
target_include_directories(gamestate PUBLIC include)
target_link_libraries(gamestate PUBLIC moa_common PRIVATE nlohmann_json::nlohmann_json)
moa_set_warnings(gamestate)
