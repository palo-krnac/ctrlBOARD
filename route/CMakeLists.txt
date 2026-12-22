add_library(ctrlboard_route STATIC
  src/Router.cpp
  src/Walk.cpp
  src/PairRoute.cpp
  src/Fanout.cpp
  src/Tune.cpp
  src/Shove.cpp
  src/Corners.cpp
  src/Hand.cpp
  src/Bundle.cpp
  src/Follow.cpp
)
add_library(ctrlboard::route ALIAS ctrlboard_route)

target_include_directories(ctrlboard_route PUBLIC include)
target_link_libraries(ctrlboard_route PUBLIC ctrlboard::core)
