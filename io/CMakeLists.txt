add_library(ctrlboard_io STATIC
  src/BoardFile.cpp
  src/Fabrication.cpp
  src/KicadImport.cpp
  src/Outputs.cpp
  src/Style.cpp
)
add_library(ctrlboard::io ALIAS ctrlboard_io)

target_include_directories(ctrlboard_io PUBLIC include)
target_link_libraries(ctrlboard_io
  PUBLIC ctrlboard::core
  PRIVATE nlohmann_json::nlohmann_json)
