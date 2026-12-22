cmake_minimum_required(VERSION 3.24)

project(ctrlBOARD VERSION 0.6.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# AUTO = build the application when Qt 6 is found, ON = require it, OFF = skip it.
set(CTRLBOARD_BUILD_APP "AUTO" CACHE STRING "Build the Qt 6 desktop application (AUTO, ON, OFF)")
option(CTRLBOARD_BUILD_TESTS "Build the unit tests" ON)

# Windows: every program gets the manifest that makes the narrow file functions take UTF-8 paths.
function(ctrlboard_utf8_paths target)
  if(WIN32)
    target_sources(${target} PRIVATE ${CMAKE_SOURCE_DIR}/cmake/utf8.manifest)
  endif()
endfunction()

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

if(CTRLBOARD_BUILD_TESTS)
  enable_testing()
endif()

# Layers, bottom up. A layer may only use the layers listed before it.
# None of them uses Qt: the desktop application sits on top of them.
add_subdirectory(core)   # board model, copper outlines, connectivity
add_subdirectory(io)     # .ctrlboard and .ctrllib files, KiCad import, pictures, BOM, placement
add_subdirectory(drc)    # design rule check
add_subdirectory(route)  # autorouter
add_subdirectory(step)   # 3D models of components from STEP files (Open CASCADE, when it is there)
add_subdirectory(mcp)    # Model Context Protocol server: lets AI agents drive a session
add_subdirectory(cli)    # headless command line tool, hosts the MCP server

if(NOT CTRLBOARD_BUILD_APP STREQUAL "OFF")
  if(CTRLBOARD_BUILD_APP STREQUAL "ON")
    find_package(Qt6 REQUIRED COMPONENTS Widgets Svg Network PrintSupport OpenGL OpenGLWidgets)
  else()
    find_package(Qt6 QUIET COMPONENTS Widgets Svg Network PrintSupport OpenGL OpenGLWidgets)
  endif()
  if(Qt6_FOUND)
    # PDF files of a project on a tab of the program; without this module they open in their own program.
    find_package(Qt6 QUIET COMPONENTS Pdf PdfWidgets)
    add_subdirectory(app)   # desktop application, also serves MCP on the open board
  else()
    message(STATUS "ctrlBOARD: Qt 6 not found, the desktop application is not built")
  endif()
endif()

if(CTRLBOARD_BUILD_TESTS)
  add_subdirectory(tests)
endif()
