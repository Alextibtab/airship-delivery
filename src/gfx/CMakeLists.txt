add_library(airship_gfx)
add_library(airship::gfx ALIAS airship_gfx)

target_sources(
  airship_gfx
  PUBLIC
    FILE_SET CXX_MODULES
      FILES
        device.cppm
        gfx.cppm
        memory.cppm
        mesh.cppm
        pipeline.cppm
        renderer.cppm
        shader.cppm
        swapchain.cppm
  PRIVATE device.cpp memory.cpp mesh.cpp pipeline.cpp renderer.cpp shader.cpp swapchain.cpp
)
# Public because the module's interface imports `vulkan`, so anything importing
# airship.gfx needs the compiled Vulkan module too.
target_link_libraries(
  airship_gfx
  PUBLIC airship::core Vulkan::HppModule
  PRIVATE GPUOpen::VulkanMemoryAllocator
)

airship_target_warnings(airship_gfx)
