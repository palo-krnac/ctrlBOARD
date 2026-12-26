add_library(ctrleda_io STATIC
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
add_library(ctrleda::io ALIAS ctrleda_io)

target_include_directories(ctrleda_io PUBLIC include)
target_link_libraries(ctrleda_io
  PUBLIC ctrleda::core
  PRIVATE nlohmann_json::nlohmann_json)
