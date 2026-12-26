set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

# Everything of the window except main(), so the tests can use it too.
add_library(ctrlboard_ui STATIC
  src/MainWindow.h
  src/MainWindow.cpp
  src/BoardView.h
  src/BoardView.cpp
  src/BoardRouting.cpp
  src/DrawingList.cpp
  src/Application.cpp
  src/SchematicView.h
  src/SchematicView.cpp
  src/BoardSetup.h
  src/BoardSetup.cpp
  src/LengthBox.cpp
  src/GerberViewer.h
  src/GerberViewer.cpp
  src/DocumentPage.h
  src/DocumentPage.cpp
  src/SimulationWindow.h
  src/SimulationWindow.cpp
  src/TransistorLoss.cpp
  src/BomCost.cpp
  src/CadImport.cpp
  src/Paper.cpp
  src/LibraryPacks.h
  src/LibraryPacks.cpp
  src/Plugins.h
  src/Plugins.cpp
  src/FrameEditor.h
  src/FrameEditor.cpp
  src/LibraryEditor.h
  src/LibraryEditor.cpp
  src/PartPreview.cpp
  src/View3dGl.h
  src/View3dGl.cpp
  src/Properties.h
  src/SettingsDialog.h
  src/SettingsDialog.cpp
  src/Properties.cpp
  src/Shapes.h
  src/Shapes.cpp
  src/PowerWindow.h
  src/PowerWindow.cpp
  src/Findings.h
  src/Findings.cpp
  src/LineWidths.h
  src/LineWidths.cpp
  src/LogoDialog.h
  src/LogoDialog.cpp
  src/PinDialog.cpp
  src/AgentDialog.h
  src/AgentDialog.cpp
  src/McpHttpServer.h
  src/McpHttpServer.cpp
  src/IconChoice.h
  src/IconChoice.cpp
  src/Git.h
  src/Git.cpp
  src/View3dBar.h
  src/View3dBar.cpp
  src/TearOff.h
  src/TearOff.cpp
  src/Enclosures.h
  src/Enclosures.cpp
  src/LayerBar.h
  src/LayerBar.cpp
  src/Theme.h
  src/Theme.cpp
  src/Icons.h
  src/Icons.cpp
  src/Settings.h
  src/Settings.cpp
  src/Recovery.cpp
  src/Appearance.h
  src/Appearance.cpp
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
  Qt6::PrintSupport
  Qt6::OpenGL
  Qt6::OpenGLWidgets
)

if(Qt6PdfWidgets_FOUND)
  target_link_libraries(ctrlboard_ui PUBLIC Qt6::Pdf Qt6::PdfWidgets)
  target_compile_definitions(ctrlboard_ui PUBLIC CTRLBOARD_PDF)
else()
  message(STATUS "Qt PDF was not found: PDF files of a project open in their own program")
endif()

# Fonts dropped into resources/fonts are built into the program.
file(GLOB CTRLBOARD_FONTS CONFIGURE_DEPENDS resources/fonts/*.ttf resources/fonts/*.otf)
set(CTRLBOARD_FONTS_QRC "")
if(CTRLBOARD_FONTS)
  set(CTRLBOARD_FONTS_QRC ${CMAKE_CURRENT_BINARY_DIR}/fonts.qrc)
  set(entries "")
  foreach(font ${CTRLBOARD_FONTS})
    get_filename_component(name ${font} NAME)
    string(APPEND entries "    <file alias=\"${name}\">${font}</file>\n")
  endforeach()
  file(WRITE ${CTRLBOARD_FONTS_QRC} "<RCC>\n  <qresource prefix=\"/fonts\">\n${entries}  </qresource>\n</RCC>\n")
endif()

qt_add_executable(ctrlboard
  src/main.cpp
  resources/resources.qrc
  ${CTRLBOARD_FONTS_QRC}
)
target_link_libraries(ctrlboard PRIVATE ctrlboard_ui)
ctrlboard_utf8_paths(ctrlboard)

# The libraries that come with the program sit in a folder beside it.
add_custom_command(TARGET ctrlboard POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/libraries $<TARGET_FILE_DIR:ctrlboard>/libraries
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/examples $<TARGET_FILE_DIR:ctrlboard>/examples)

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
      ${CTRLBOARD_FONTS_QRC}
    )
    target_link_libraries(ctrlboard_ui_tests PRIVATE ctrlboard_ui Qt6::Test)
    target_compile_definitions(ctrlboard_ui_tests PRIVATE CTRLBOARD_EXAMPLES="${PROJECT_SOURCE_DIR}/examples")
    ctrlboard_utf8_paths(ctrlboard_ui_tests)
    add_test(NAME ctrlboard_ui_tests COMMAND ctrlboard_ui_tests)
    # No screen is needed: Qt draws into memory.
    # The tests work with the built-in library only: the big ones take seconds to read.
    set_tests_properties(ctrlboard_ui_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;CTRLBOARD_LIBRARIES=none;CTRLBOARD_USER_LIBRARY=${CMAKE_CURRENT_BINARY_DIR}/test_own.ctrllib")
  endif()
endif()
