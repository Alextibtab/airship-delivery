# Builds the Vulkan-Hpp C++ module, so that code can write `import vulkan;`.
#
# vcpkg's vulkan-headers port ships the module's source (vulkan.cppm) but does not
# build it, so it is compiled here as an ordinary library target.
find_package(VulkanHeaders CONFIG REQUIRED)
get_target_property(_vulkan_include_dir Vulkan::Headers INTERFACE_INCLUDE_DIRECTORIES)

add_library(vulkan_hpp_module)
add_library(Vulkan::HppModule ALIAS vulkan_hpp_module)

target_sources(
  vulkan_hpp_module
  PUBLIC
    FILE_SET CXX_MODULES
      BASE_DIRS "${_vulkan_include_dir}"
      FILES "${_vulkan_include_dir}/vulkan/vulkan.cppm"
)
target_link_libraries(vulkan_hpp_module PUBLIC Vulkan::Headers ${CMAKE_DL_LIBS})
target_compile_definitions(
  vulkan_hpp_module
  PRIVATE
    # Leaves the Vulkan structs as plain aggregates, so they can be filled in with
    # designated initialisers: vk::ApplicationInfo{.apiVersion = ...}.
    VULKAN_HPP_NO_STRUCT_CONSTRUCTORS
    # Looks every Vulkan function up at run time. The program then has no
    # link-time dependency on the Vulkan loader library.
    VULKAN_HPP_DISPATCH_LOADER_DYNAMIC=1
    # Defining this silences the notice that the module is still experimental.
    VULKAN_HPP_CXX_MODULE_EXPERIMENTAL_WARNING
)

unset(_vulkan_include_dir)
