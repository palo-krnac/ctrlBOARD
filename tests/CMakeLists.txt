find_package(Catch2 3 CONFIG QUIET)
if(NOT Catch2_FOUND)
  include(FetchContent)
  FetchContent_Declare(Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG v3.5.4
    GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(Catch2)
  list(APPEND CMAKE_MODULE_PATH ${catch2_SOURCE_DIR}/extras)
endif()

add_executable(ctrlboard_tests
  test_geometry.cpp
  test_board.cpp
  test_shape.cpp
  test_power.cpp
  test_logo.cpp
  test_pins.cpp
  test_easyeda.cpp
  test_io.cpp
  test_drc.cpp
  test_fabrication.cpp
  test_router.cpp
  test_schematic.cpp
  test_zones.cpp
  test_3d.cpp
  test_mcp.cpp
  test_consistency.cpp
)
target_link_libraries(ctrlboard_tests PRIVATE ctrlboard::core ctrlboard::io ctrlboard::drc ctrlboard::route
  ctrlboard::mcp nlohmann_json::nlohmann_json Catch2::Catch2WithMain)

ctrlboard_utf8_paths(ctrlboard_tests)
target_compile_definitions(ctrlboard_tests PRIVATE CTRLBOARD_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")

include(Catch)
catch_discover_tests(ctrlboard_tests)
