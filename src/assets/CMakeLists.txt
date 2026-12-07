add_library(airship_assets)
add_library(airship::assets ALIAS airship_assets)

target_sources(
  airship_assets
  PUBLIC FILE_SET CXX_MODULES FILES assets.cppm image.cppm
  PRIVATE image.cpp stb_image_allocator.h
)
target_link_libraries(airship_assets PUBLIC airship::core)
# stb is a set of single-header libraries with no CMake target, only a folder.
# SYSTEM tells the compiler it is not our code, so its warnings are not reported.
target_include_directories(airship_assets SYSTEM PRIVATE "${Stb_INCLUDE_DIR}")

airship_target_warnings(airship_assets)
