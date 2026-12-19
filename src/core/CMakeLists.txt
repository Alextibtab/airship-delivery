add_library(airship_core)
add_library(airship::core ALIAS airship_core)

target_sources(
  airship_core
  PUBLIC FILE_SET CXX_MODULES FILES core.cppm extent.cppm overloaded.cppm recent.cppm time.cppm
)

airship_target_warnings(airship_core)
