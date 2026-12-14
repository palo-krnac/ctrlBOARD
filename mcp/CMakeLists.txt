find_package(Threads REQUIRED)

add_library(ctrlboard_mcp STATIC
  src/Server.cpp
)
add_library(ctrlboard::mcp ALIAS ctrlboard_mcp)

target_include_directories(ctrlboard_mcp PUBLIC include)
target_link_libraries(ctrlboard_mcp
  PUBLIC ctrlboard::core ctrlboard::io ctrlboard::drc ctrlboard::route ctrlboard::step
  PRIVATE nlohmann_json::nlohmann_json Threads::Threads)
