find_package(nlohmann_json CONFIG REQUIRED)

add_library(
  managed STATIC
  include/moa/managed/MonoBehaviourReader.h
  include/moa/managed/TypeDatabase.h
  src/MonoBehaviourReader.cpp
  src/TypeDatabase.cpp
)
target_include_directories(managed PUBLIC include)
target_link_libraries(managed PUBLIC moa_common nlohmann_json::nlohmann_json)
moa_set_warnings(managed)
