add_library(airship_demo)
add_library(airship::demo ALIAS airship_demo)

target_sources(
  airship_demo
  PUBLIC FILE_SET CXX_MODULES FILES demo.cppm surfaces.cppm
  PRIVATE demo.cpp surfaces.cpp
)
target_link_libraries(airship_demo PUBLIC airship::assets airship::gfx glm::module)

airship_target_warnings(airship_demo)
