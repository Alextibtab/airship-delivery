# Dear ImGui: the immediate-mode UI library behind the debug panels.
#
# It comes from a pinned download and is built here, not from vcpkg. vcpkg's port
# builds the Vulkan backend against the Vulkan loader library, which would make
# the game refuse to start on a machine without Vulkan instead of reporting it.
# Built here, the backend can be told to look its functions up at run time
# (IMGUI_IMPL_VULKAN_NO_PROTOTYPES), the same way the rest of the game does.
#
# ImGui has no build system of its own; adding its source files to a target is
# how it is meant to be used. This is the "docking" branch, which adds dockable
# panels. To update: change the commit, then the hash (CMake prints the right
# one when it does not match).
include(FetchContent)

FetchContent_Declare(
  imgui
  # v1.93.1-docking
  URL https://github.com/ocornut/imgui/archive/144727fad6ded3055d388dadc4072c9c25ee1891.tar.gz
  URL_HASH SHA256=030bb83d923df2e51ab9ec0b899675ec677b7644caf93851f13994a0723b3ce5
)
FetchContent_MakeAvailable(imgui)

add_library(
  imgui
  STATIC
  "${imgui_SOURCE_DIR}/imgui.cpp"
  "${imgui_SOURCE_DIR}/imgui_draw.cpp"
  "${imgui_SOURCE_DIR}/imgui_tables.cpp"
  "${imgui_SOURCE_DIR}/imgui_widgets.cpp"
  "${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp"
  "${imgui_SOURCE_DIR}/backends/imgui_impl_vulkan.cpp"
)
add_library(imgui::imgui ALIAS imgui)

# SYSTEM keeps our warning flags away from code that is not ours.
target_include_directories(imgui SYSTEM PUBLIC "${imgui_SOURCE_DIR}" "${imgui_SOURCE_DIR}/backends")
target_compile_definitions(
  imgui
  PUBLIC IMGUI_IMPL_VULKAN_NO_PROTOTYPES IMGUI_DISABLE_OBSOLETE_FUNCTIONS
)
# The Vulkan backend's header includes Vulkan's, so users of imgui need them too.
# SDL is only needed to compile the SDL backend itself.
target_link_libraries(imgui PUBLIC Vulkan::Headers PRIVATE SDL3::SDL3)
# ImGui is ordinary C++ with headers: no modules to look for, no `import std`.
set_target_properties(imgui PROPERTIES CXX_SCAN_FOR_MODULES OFF CXX_MODULE_STD OFF)
