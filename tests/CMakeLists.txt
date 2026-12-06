# airship_add_test(<name> [LOADS_GPU_DRIVER]
#                  SOURCES <files...> [MODULES <files...>] LIBRARIES <targets...>)
# Builds one Catch2 test executable and registers each of its test cases with CTest.
# MODULES are module interface files holding helpers the test files share.
function(airship_add_test name)
  cmake_parse_arguments(PARSE_ARGV 1 arg "LOADS_GPU_DRIVER" "" "SOURCES;MODULES;LIBRARIES")
  add_executable(${name} ${arg_SOURCES})
  if(arg_MODULES)
    target_sources(${name} PRIVATE FILE_SET CXX_MODULES FILES ${arg_MODULES})
  endif()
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
  SOURCES core/language_mode.test.cpp core/time.test.cpp
  LIBRARIES airship::core
)
airship_add_test(assets_tests SOURCES assets/image.test.cpp LIBRARIES airship::assets)
target_compile_definitions(
  assets_tests
  PRIVATE AIRSHIP_ASSET_DIRECTORY="${AIRSHIP_ASSET_DIRECTORY}"
)
# The tests load the copies the build puts next to the game.
add_dependencies(assets_tests airship_assets_files)

airship_add_test(
  scene_tests
  SOURCES scene/camera.test.cpp scene/fly_camera.test.cpp
  LIBRARIES airship::scene
)
airship_add_test(
  platform_tests
  SOURCES platform/window.test.cpp
  LIBRARIES airship::core airship::platform
)

airship_add_test(
  gfx_tests
  LOADS_GPU_DRIVER
  SOURCES
    gfx/colour.test.cpp
    gfx/commands.test.cpp
    gfx/device.test.cpp
    gfx/material.test.cpp
    gfx/memory.test.cpp
    gfx/mesh.test.cpp
    gfx/pipeline.test.cpp
    gfx/shader.test.cpp
    gfx/texture.test.cpp
  MODULES gfx/gpu.cppm
  LIBRARIES airship::gfx
)
target_compile_definitions(
  gfx_tests
  PRIVATE
    AIRSHIP_TESTS_REQUIRE_VULKAN=$<BOOL:${AIRSHIP_TESTS_REQUIRE_VULKAN}>
    AIRSHIP_SHADER_DIRECTORY="${AIRSHIP_SHADER_DIRECTORY}"
)
# The shader tests load what the build compiled.
add_dependencies(gfx_tests airship_shaders)
