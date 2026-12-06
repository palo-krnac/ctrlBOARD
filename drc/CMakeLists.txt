add_library(ctrlboard_drc STATIC
  src/Drc.cpp
)
add_library(ctrlboard::drc ALIAS ctrlboard_drc)

target_include_directories(ctrlboard_drc PUBLIC include)
target_link_libraries(ctrlboard_drc PUBLIC ctrlboard::core)
