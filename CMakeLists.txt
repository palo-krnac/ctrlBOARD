cmake_minimum_required(VERSION 3.24)

project(ctrlBOARD VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(CTRLBOARD_BUILD_TESTS "Build the unit tests" ON)

if(MSVC)
  add_compile_options(/W4 /utf-8)
else()
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

# JSON for the file formats, the MCP server and the tests. Found here, at the
# top level, so the imported target is visible in every subdirectory.
find_package(nlohmann_json 3.11 CONFIG QUIET)
if(NOT nlohmann_json_FOUND)
  include(FetchContent)
  FetchContent_Declare(nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG v3.11.3
    GIT_SHALLOW TRUE)
  set(JSON_BuildTests OFF CACHE INTERNAL "")
  FetchContent_MakeAvailable(nlohmann_json)
endif()

# Layers, bottom up. A layer may only use the layers listed before it.
# None of them uses Qt: the desktop application will sit on top of them.
add_subdirectory(core)   # board model, copper outlines, connectivity
add_subdirectory(io)     # .ctrlboard and .ctrllib files, KiCad import, pictures, BOM, placement
add_subdirectory(drc)    # design rule check
add_subdirectory(route)  # autorouter
add_subdirectory(mcp)    # Model Context Protocol server: lets AI agents drive a session
add_subdirectory(cli)    # headless command line tool, hosts the MCP server

if(CTRLBOARD_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
