find_package(Threads REQUIRED)

add_library(ctrleda_mcp STATIC
  src/Server.cpp
)
add_library(ctrleda::mcp ALIAS ctrleda_mcp)

target_include_directories(ctrleda_mcp PUBLIC include)
target_link_libraries(ctrleda_mcp
  PUBLIC ctrleda::core ctrleda::io ctrleda::drc ctrleda::route ctrleda::step
  PRIVATE nlohmann_json::nlohmann_json Threads::Threads)
