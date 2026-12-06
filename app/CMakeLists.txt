set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

# Everything of the window except main(), so the tests can use it too.
add_library(ctrlboard_ui STATIC
  src/MainWindow.h
  src/MainWindow.cpp
  src/BoardView.h
  src/BoardView.cpp
  src/SchematicView.h
  src/SchematicView.cpp
  src/McpHttpServer.h
  src/McpHttpServer.cpp
  src/Theme.h
  src/Theme.cpp
  src/Icons.h
  src/Icons.cpp
  src/Settings.h
  src/Settings.cpp
  src/Translator.h
  src/Translator.cpp
)
target_include_directories(ctrlboard_ui PUBLIC src)
target_link_libraries(ctrlboard_ui PUBLIC
  ctrlboard::core
  ctrlboard::io
  ctrlboard::drc
  ctrlboard::route
  ctrlboard::mcp
  Qt6::Widgets
  Qt6::Svg
  Qt6::Network
)

qt_add_executable(ctrlboard
  src/main.cpp
  resources/resources.qrc
)
target_link_libraries(ctrlboard PRIVATE ctrlboard_ui)

set_target_properties(ctrlboard PROPERTIES
  OUTPUT_NAME "ctrlBOARD"
  WIN32_EXECUTABLE ON
  MACOSX_BUNDLE ON
)

# Tests of the window: they click and type like a person would.
if(CTRLBOARD_BUILD_TESTS)
  find_package(Qt6 QUIET COMPONENTS Test)
  if(Qt6Test_FOUND)
    qt_add_executable(ctrlboard_ui_tests
      tests/test_ui.cpp
      resources/resources.qrc
    )
    target_link_libraries(ctrlboard_ui_tests PRIVATE ctrlboard_ui Qt6::Test)
    add_test(NAME ctrlboard_ui_tests COMMAND ctrlboard_ui_tests)
    # No screen is needed: Qt draws into memory.
    set_tests_properties(ctrlboard_ui_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  endif()
endif()
