cmake_minimum_required(VERSION 4.5)

# The version number lives in version.txt, which the release tooling rewrites
# (docs/RELEASING.md). Reading it here keeps a single copy. The second line makes
# CMake configure again when the file changes.
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/version.txt" airship_version LIMIT_COUNT 1)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS version.txt)

project(airship-delivery VERSION ${airship_version} LANGUAGES CXX)

# CMake has no C++26 flag for MSVC yet and would reject the request below. Until it
# gains one, map C++26 to MSVC's newest language mode, which enables the C++26
# features MSVC has implemented so far. The check makes this a no-op once CMake
# defines the flag itself.
if(MSVC AND NOT DEFINED CMAKE_CXX26_STANDARD_COMPILE_OPTION)
  set(CMAKE_CXX26_STANDARD_COMPILE_OPTION "-std:c++latest")
  set(CMAKE_CXX26_EXTENSION_COMPILE_OPTION "-std:c++latest")
  # Some packages test the compiler with a small build of their own while they
  # are being found (simdjson looks for the threads library this way). CMake
  # runs such a test as a separate project, which is told to use C++26 but
  # knows nothing of the two settings above unless they are named here.
  list(
    APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES
    CMAKE_CXX26_STANDARD_COMPILE_OPTION
    CMAKE_CXX26_EXTENSION_COMPILE_OPTION
  )
endif()
set(CMAKE_CXX_STANDARD 26)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# Makes `import std;` available to every target.
set(CMAKE_CXX_MODULE_STD ON)

option(AIRSHIP_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)
option(AIRSHIP_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(
  AIRSHIP_TESTS_REQUIRE_VULKAN
  "Fail the GPU tests on a machine with no Vulkan driver, instead of skipping them"
  OFF
)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(Sanitizers)
include(Warnings)

find_package(fastgltf CONFIG REQUIRED)
find_package(SDL3 CONFIG REQUIRED)
# stb has no CMake package of its own; vcpkg supplies this module, which sets
# Stb_INCLUDE_DIR.
find_package(Stb REQUIRED)
find_package(VulkanMemoryAllocator CONFIG REQUIRED)
include(VulkanModule)
include(GlmModule)
include(ImGui)
include(CompileShaders)
include(CopyAssets)

# Defines BUILD_TESTING and enables add_test() for the directories below.
include(CTest)

add_subdirectory(src/core)
add_subdirectory(src/sim)
add_subdirectory(src/assets)
add_subdirectory(src/scene)
add_subdirectory(src/terrain)
add_subdirectory(src/platform)
add_subdirectory(src/gfx)
add_subdirectory(src/demo)
add_subdirectory(src/ui)
add_subdirectory(shaders)
add_subdirectory(assets)
add_subdirectory(app)

include(Packaging)

if(BUILD_TESTING)
  find_package(Catch2 3 CONFIG REQUIRED)
  include(Catch)
  add_subdirectory(tests)
endif()
