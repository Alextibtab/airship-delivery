add_library(airship_platform)
add_library(airship::platform ALIAS airship_platform)

target_sources(
  airship_platform
  PUBLIC FILE_SET CXX_MODULES FILES platform.cppm
  PRIVATE platform.cpp
)
target_link_libraries(airship_platform PUBLIC airship::core PRIVATE SDL3::SDL3)

airship_target_warnings(airship_platform)
