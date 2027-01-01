add_library(airship_demo)
add_library(airship::demo ALIAS airship_demo)

target_sources(
  airship_demo
  PUBLIC FILE_SET CXX_MODULES FILES afloat.cppm demo.cppm dropped.cppm ground.cppm note.cppm
  PRIVATE afloat.cpp demo.cpp dropped.cpp ground.cpp note.cpp
)
target_link_libraries(
  airship_demo
  PUBLIC airship::assets airship::gfx airship::sim airship::terrain glm::module
  PRIVATE airship::core
)

airship_target_warnings(airship_demo)
