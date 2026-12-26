add_library(ctrleda_drc STATIC
  src/Drc.cpp
)
add_library(ctrleda::drc ALIAS ctrleda_drc)

target_include_directories(ctrleda_drc PUBLIC include)
target_link_libraries(ctrleda_drc PUBLIC ctrleda::core)
