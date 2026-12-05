cmake_minimum_required(VERSION 4.5)

project(airship-delivery VERSION 0.0.0 LANGUAGES CXX)

# CMake has no C++26 mode for MSVC yet. Asking for C++23 there selects MSVC's
# newest language mode, which includes the C++26 features it has implemented.
if(MSVC)
  set(CMAKE_CXX_STANDARD 23)
else()
  set(CMAKE_CXX_STANDARD 26)
endif()
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# Makes `import std;` available to every target.
set(CMAKE_CXX_MODULE_STD ON)

option(AIRSHIP_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)
option(AIRSHIP_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(Sanitizers)
include(Warnings)

add_subdirectory(src/core)

include(CTest)
if(BUILD_TESTING)
  find_package(Catch2 3 CONFIG REQUIRED)
  include(Catch)
  add_subdirectory(tests)
endif()
