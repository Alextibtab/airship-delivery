add_library(airship_gfx)
add_library(airship::gfx ALIAS airship_gfx)

target_sources(
  airship_gfx
  PUBLIC
    FILE_SET CXX_MODULES
      FILES
        air_in_front.cppm
        atmosphere.cppm
        capture.cppm
        cloud_noise.cppm
        clouds.cppm
        commands.cppm
        compute.cppm
        day.cppm
        device.cppm
        environment.cppm
        frame.cppm
        gathered_light.cppm
        gfx.cppm
        history.cppm
        jitter.cppm
        light_cube.cppm
        material.cppm
        memory.cppm
        mesh.cppm
        model.cppm
        movement.cppm
        pipeline.cppm
        renderer.cppm
        retire.cppm
        scene.cppm
        screen.cppm
        shader.cppm
        shadow.cppm
        sky.cppm
        sky_light.cppm
        sky_picture.cppm
        sun_map.cppm
        swapchain.cppm
        texture.cppm
        timing.cppm
  PRIVATE
    air_in_front.cpp
    atmosphere.cpp
    capture.cpp
    cloud_noise.cpp
    clouds.cpp
    commands.cpp
    compute.cpp
    day.cpp
    device.cpp
    environment.cpp
    frame.cpp
    gathered_light.cpp
    history.cpp
    jitter.cpp
    light_cube.cpp
    material.cpp
    memory.cpp
    mesh.cpp
    model.cpp
    movement.cpp
    pipeline.cpp
    renderer.cpp
    scene.cpp
    screen.cpp
    shader.cpp
    shadow.cpp
    sky.cpp
    sky_light.cpp
    sky_picture.cpp
    sun_map.cpp
    swapchain.cpp
    texture.cpp
    timing.cpp
)
# Public because the module's interface imports `vulkan` and `glm`, so anything
# importing airship.gfx needs those compiled modules too.
target_link_libraries(
  airship_gfx
  PUBLIC airship::core glm::module Vulkan::HppModule
  PRIVATE GPUOpen::VulkanMemoryAllocator
)

airship_target_warnings(airship_gfx)
