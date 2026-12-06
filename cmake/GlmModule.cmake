# Builds GLM's C++ module, so that code can write `import glm;`.
#
# GLM is a header-only maths library. It ships a module interface file
# (glm.cppm) that wraps those headers, but like Vulkan-Hpp's it is not built by
# the package, so it is compiled here as an ordinary library target.
find_package(glm CONFIG REQUIRED)
get_target_property(_glm_include_dir glm::glm-header-only INTERFACE_INCLUDE_DIRECTORIES)

add_library(glm_module)
add_library(glm::module ALIAS glm_module)

target_sources(
  glm_module
  PUBLIC
    FILE_SET CXX_MODULES BASE_DIRS "${_glm_include_dir}" FILES "${_glm_include_dir}/glm/glm.cppm"
)
target_link_libraries(glm_module PUBLIC glm::glm-header-only)
target_compile_definitions(
  glm_module
  PRIVATE
    # GLM keeps its later additions in the namespaces glm::gtc and glm::ext.
    # These make those namespaces transparent, so that everything is simply
    # glm::name, as it is when the headers are included.
    GLM_GTC_INLINE_NAMESPACE
    GLM_EXT_INLINE_NAMESPACE
    # GLM's own projection functions default to OpenGL's depth range, -1 to 1.
    # Vulkan's is 0 to 1. We write our projection by hand (airship.scene), but
    # this keeps GLM's right if one is ever used.
    GLM_FORCE_DEPTH_ZERO_TO_ONE
)

unset(_glm_include_dir)
