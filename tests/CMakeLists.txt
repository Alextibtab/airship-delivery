# airship_add_test(<name> [LOADS_GPU_DRIVER] SOURCES <files...> LIBRARIES <targets...>)
# Builds one Catch2 test executable and registers each of its test cases with CTest.
function(airship_add_test name)
  cmake_parse_arguments(PARSE_ARGV 1 arg "LOADS_GPU_DRIVER" "" "SOURCES;LIBRARIES")
  add_executable(${name} ${arg_SOURCES})
  target_link_libraries(${name} PRIVATE ${arg_LIBRARIES} Catch2::Catch2WithMain)
  airship_target_warnings(${name})
  if(arg_LOADS_GPU_DRIVER)
    # GPU drivers leave memory allocated when they are unloaded, and the sanitizer
    # cannot name code that is no longer loaded, so those reports can be neither
    # attributed nor suppressed one by one. Leak checking is therefore off for
    # these tests. Every other sanitizer check stays on.
    catch_discover_tests(${name} PROPERTIES ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")
  else()
    catch_discover_tests(${name})
  endif()
endfunction()

airship_add_test(
  core_tests
  SOURCES core/language_mode.test.cpp core/recent.test.cpp core/time.test.cpp core/values.test.cpp
  LIBRARIES airship::core
)
airship_add_test(
  sim_tests
  SOURCES sim/flight.test.cpp sim/floating.test.cpp sim/waves.test.cpp
  LIBRARIES airship::sim
)
airship_add_test(
  assets_tests
  SOURCES assets/airship.test.cpp assets/image.test.cpp assets/model.test.cpp
  LIBRARIES airship::assets
)
target_compile_definitions(
  assets_tests
  PRIVATE AIRSHIP_ASSET_DIRECTORY="${AIRSHIP_ASSET_DIRECTORY}"
)
# The tests load the copies the build puts next to the game.
add_dependencies(assets_tests airship_assets_files)

airship_add_test(
  demo_tests
  SOURCES
    demo/afloat.test.cpp
    demo/demo.test.cpp
    demo/dropped.test.cpp
    demo/ground.test.cpp
    demo/note.test.cpp
  LIBRARIES airship::demo
)
target_compile_definitions(demo_tests PRIVATE AIRSHIP_ASSET_DIRECTORY="${AIRSHIP_ASSET_DIRECTORY}")
add_dependencies(demo_tests airship_assets_files)

airship_add_test(
  scene_tests
  SOURCES scene/camera.test.cpp scene/chase_camera.test.cpp scene/fly_camera.test.cpp
  LIBRARIES airship::scene
)
airship_add_test(
  terrain_tests
  SOURCES terrain/archipelago.test.cpp terrain/island.test.cpp terrain/noise.test.cpp
  LIBRARIES airship::terrain
)
airship_add_test(
  platform_tests
  SOURCES platform/window.test.cpp
  LIBRARIES airship::core airship::platform
)

# Helpers shared by the tests that need a GPU. A module of its own, so, like
# every module in the project, a library of its own.
add_library(airship_tests_gpu)
add_library(airship::tests_gpu ALIAS airship_tests_gpu)
target_sources(airship_tests_gpu PUBLIC FILE_SET CXX_MODULES FILES gfx/gpu.cppm)
target_link_libraries(airship_tests_gpu PUBLIC airship::gfx PRIVATE Catch2::Catch2)
target_compile_definitions(
  airship_tests_gpu
  PRIVATE AIRSHIP_TESTS_REQUIRE_VULKAN=$<BOOL:${AIRSHIP_TESTS_REQUIRE_VULKAN}>
)
airship_target_warnings(airship_tests_gpu)

airship_add_test(
  gfx_tests
  LOADS_GPU_DRIVER
  SOURCES
    gfx/atmosphere.test.cpp
    gfx/capture.test.cpp
    gfx/colour.test.cpp
    gfx/cloud_cover.test.cpp
    gfx/cloud_noise.test.cpp
    gfx/cloud_shade.test.cpp
    gfx/clouds.test.cpp
    gfx/commands.test.cpp
    gfx/compute.test.cpp
    gfx/day.test.cpp
    gfx/device.test.cpp
    gfx/environment.test.cpp
    gfx/frame.test.cpp
    gfx/gathered_light.test.cpp
    gfx/history.test.cpp
    gfx/jitter.test.cpp
    gfx/light_cube.test.cpp
    gfx/material.test.cpp
    gfx/memory.test.cpp
    gfx/mesh.test.cpp
    gfx/model.test.cpp
    gfx/movement.test.cpp
    gfx/pipeline.test.cpp
    gfx/retire.test.cpp
    gfx/scene.test.cpp
    gfx/screen.test.cpp
    gfx/sea.test.cpp
    gfx/sea_bed.test.cpp
    gfx/shader.test.cpp
    gfx/shadow.test.cpp
    gfx/shading.test.cpp
    gfx/sky.test.cpp
    gfx/sky_light.test.cpp
    gfx/solid.test.cpp
    gfx/sun_map.test.cpp
    gfx/texture.test.cpp
    gfx/timing.test.cpp
  LIBRARIES airship::gfx airship::sim airship::tests_gpu
)
target_compile_definitions(gfx_tests PRIVATE AIRSHIP_SHADER_DIRECTORY="${AIRSHIP_SHADER_DIRECTORY}")
# The shader tests load what the build compiled.
add_dependencies(gfx_tests airship_shaders)
