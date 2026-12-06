add_library(airship_gfx)
add_library(airship::gfx ALIAS airship_gfx)

target_sources(
  airship_gfx
  PUBLIC FILE_SET CXX_MODULES FILES device.cppm gfx.cppm
  PRIVATE device.cpp
)
# Public because the module's interface imports `vulkan`, so anything importing
# airship.gfx needs the compiled Vulkan module too.
target_link_libraries(airship_gfx PUBLIC Vulkan::HppModule)

airship_target_warnings(airship_gfx)
