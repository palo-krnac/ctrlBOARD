add_library(ctrlboard_core STATIC
  src/Geometry.cpp
  src/Checked.cpp
  src/BoardShape.cpp
  src/PowerFlow.cpp
  src/PinMap.cpp
  src/Board.cpp
  src/Copper.cpp
  src/Zones.cpp
  src/Schematic.cpp
  src/SchEdit.cpp
  src/SheetObjects.cpp
  src/Length.cpp
  src/StrokeFont.cpp
  src/Arrange.cpp
  src/Teardrops.cpp
  src/Model3d.cpp
  src/BasicLibrary.cpp
  src/Pricing.cpp
  src/Ipc7351.cpp
  src/OutlineFont.cpp
  # Pictures read by stb_image and nanosvg (src/third_party).
  src/Logo.cpp
  # Polygons cut and grown for poured copper (Clipper2, Boost licence: src/third_party/clipper2/LICENSE).
  src/third_party/clipper2/clipper.engine.cpp
  src/third_party/clipper2/clipper.offset.cpp
  src/third_party/clipper2/clipper.rectclip.cpp
)
add_library(ctrlboard::core ALIAS ctrlboard_core)

# The lettering drawn as outlines that comes with ctrlBOARD (DejaVu Sans, see fonts/LICENSE-DejaVu.txt),
# built into the library so every board writes the same letters on every machine.
foreach(font IN ITEMS DejaVuSans DejaVuSans-Bold)
  string(REPLACE "-" "" symbol "k${font}")
  set(out "${CMAKE_CURRENT_BINARY_DIR}/fonts/${font}.cpp")
  add_custom_command(
    OUTPUT "${out}"
    COMMAND ${CMAKE_COMMAND} -DIN=${CMAKE_CURRENT_SOURCE_DIR}/fonts/${font}.ttf -DOUT=${out} -DNAME=${symbol}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/fonts/embed.cmake
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/fonts/${font}.ttf" "${CMAKE_CURRENT_SOURCE_DIR}/fonts/embed.cmake"
    COMMENT "Building in the font ${font}")
  target_sources(ctrlboard_core PRIVATE "${out}")
endforeach()

target_include_directories(ctrlboard_core PUBLIC include PRIVATE src/third_party/clipper2)
# Pours are worked out by several threads.
find_package(Threads REQUIRED)
target_link_libraries(ctrlboard_core PUBLIC Threads::Threads)
target_compile_definitions(ctrlboard_core PUBLIC
  CTRLBOARD_VERSION="${PROJECT_VERSION}"
)
