add_library(ctrleda_route STATIC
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
add_library(ctrleda::route ALIAS ctrleda_route)

target_include_directories(ctrleda_route PUBLIC include)
target_link_libraries(ctrleda_route PUBLIC ctrleda::core)
