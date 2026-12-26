set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

# Everything of the window except main(), so the tests can use it too.
add_library(ctrleda_ui STATIC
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
  src/FarModels.h
  src/FarModels.cpp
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
target_include_directories(ctrleda_ui PUBLIC src)
target_link_libraries(ctrleda_ui PUBLIC
  ctrleda::core
  ctrleda::io
  ctrleda::drc
  ctrleda::route
  ctrleda::mcp
  Qt6::Widgets
  Qt6::Svg
  Qt6::Network
  Qt6::PrintSupport
  Qt6::OpenGL
  Qt6::OpenGLWidgets
)

if(Qt6PdfWidgets_FOUND)
  target_link_libraries(ctrleda_ui PUBLIC Qt6::Pdf Qt6::PdfWidgets)
  target_compile_definitions(ctrleda_ui PUBLIC CTRLEDA_PDF)
else()
  message(STATUS "Qt PDF was not found: PDF files of a project open in their own program")
endif()

# Fonts dropped into resources/fonts are built into the program.
file(GLOB CTRLEDA_FONTS CONFIGURE_DEPENDS resources/fonts/*.ttf resources/fonts/*.otf)
set(CTRLEDA_FONTS_QRC "")
if(CTRLEDA_FONTS)
  set(CTRLEDA_FONTS_QRC ${CMAKE_CURRENT_BINARY_DIR}/fonts.qrc)
  set(entries "")
  foreach(font ${CTRLEDA_FONTS})
    get_filename_component(name ${font} NAME)
    string(APPEND entries "    <file alias=\"${name}\">${font}</file>\n")
  endforeach()
  file(WRITE ${CTRLEDA_FONTS_QRC} "<RCC>\n  <qresource prefix=\"/fonts\">\n${entries}  </qresource>\n</RCC>\n")
endif()

qt_add_executable(ctrleda
  src/main.cpp
  resources/resources.qrc
  ${CTRLEDA_FONTS_QRC}
)
target_link_libraries(ctrleda PRIVATE ctrleda_ui)
ctrleda_utf8_paths(ctrleda)

# The libraries that come with the program sit in a folder beside it.
add_custom_command(TARGET ctrleda POST_BUILD
  COMMAND ${CMAKE_COMMAND} -DFROM=${CMAKE_SOURCE_DIR}/libraries -DTO=$<TARGET_FILE_DIR:ctrleda>/libraries -P ${CMAKE_SOURCE_DIR}/cmake/CopyData.cmake
  COMMAND ${CMAKE_COMMAND} -DFROM=${CMAKE_SOURCE_DIR}/examples -DTO=$<TARGET_FILE_DIR:ctrleda>/examples -P ${CMAKE_SOURCE_DIR}/cmake/CopyData.cmake)

set_target_properties(ctrleda PROPERTIES
  OUTPUT_NAME "ctrlEDA"
  WIN32_EXECUTABLE ON
  MACOSX_BUNDLE ON
)

# Tests of the window: they click and type like a person would.
if(CTRLEDA_BUILD_TESTS)
  find_package(Qt6 QUIET COMPONENTS Test)
  if(Qt6Test_FOUND)
    qt_add_executable(ctrleda_ui_tests
      tests/test_ui.cpp
      resources/resources.qrc
      ${CTRLEDA_FONTS_QRC}
    )
    target_link_libraries(ctrleda_ui_tests PRIVATE ctrleda_ui Qt6::Test)
    target_compile_definitions(ctrleda_ui_tests PRIVATE CTRLEDA_EXAMPLES="${PROJECT_SOURCE_DIR}/examples")
    ctrleda_utf8_paths(ctrleda_ui_tests)
    add_test(NAME ctrleda_ui_tests COMMAND ctrleda_ui_tests)
    # No screen is needed: Qt draws into memory.
    # The tests work with the built-in library only: the big ones take seconds to read.
    set_tests_properties(ctrleda_ui_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;CTRLEDA_LIBRARIES=none;CTRLEDA_USER_LIBRARY=${CMAKE_CURRENT_BINARY_DIR}/test_own.ctrllib")
  endif()
endif()
