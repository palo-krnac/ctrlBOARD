add_library(ctrlboard_core STATIC
  src/Geometry.cpp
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
)
add_library(ctrlboard::core ALIAS ctrlboard_core)

target_include_directories(ctrlboard_core PUBLIC include)
target_compile_definitions(ctrlboard_core PUBLIC
  CTRLBOARD_VERSION="${PROJECT_VERSION}"
)
