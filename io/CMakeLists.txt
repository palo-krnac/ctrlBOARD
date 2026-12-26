add_library(ctrlboard_io STATIC
  src/BoardFile.cpp
  src/Fabrication.cpp
  src/Ipc2581.cpp
  src/Odb.cpp
  src/KicadImport.cpp
  src/KicadLegacy.cpp
  src/EagleImport.cpp
  src/EasyEdaImport.cpp
  src/AltiumImport.cpp
  src/Outputs.cpp
  src/Simulation.cpp
  src/GerberView.cpp
  src/Specctra.cpp
  src/CadDrawing.cpp
  src/Dwg.cpp
  src/Style.cpp
  src/Stl.cpp
  src/ModelFile.cpp
  src/View3d.cpp
  src/View3dCut.cpp
  src/Neighbours.cpp
  src/PowerMap.cpp
)
add_library(ctrlboard::io ALIAS ctrlboard_io)

target_include_directories(ctrlboard_io PUBLIC include)
target_link_libraries(ctrlboard_io
  PUBLIC ctrlboard::core
  PRIVATE nlohmann_json::nlohmann_json)
