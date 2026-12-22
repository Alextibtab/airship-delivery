add_library(airship_demo)
add_library(airship::demo ALIAS airship_demo)

target_sources(
  airship_demo
  PUBLIC FILE_SET CXX_MODULES FILES demo.cppm note.cppm surfaces.cppm
  PRIVATE demo.cpp note.cpp surfaces.cpp
)
target_link_libraries(
  airship_demo
  PUBLIC airship::assets airship::gfx glm::module
  PRIVATE airship::core
)

airship_target_warnings(airship_demo)
