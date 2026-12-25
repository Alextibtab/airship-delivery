# Compiles shaders, written in Slang, to SPIR-V as part of the build.
# docs/notes/shaders.md explains the terms.
#
#   airship_compile_shaders(<target> OUTPUT_DIRECTORY <dir> SOURCES <files...>
#                           [TRACED_SOURCES <files...>])
#
# Each <name>.slang becomes <dir>/<name>.spv, and <target> is a target that other
# targets can depend on to have the shaders built first. Files are listed by
# name, like every other source file here.
#
# A file under TRACED_SOURCES is compiled a second time, to <name>-traced.spv,
# with TRACED_SHADOWS defined: the same shader for a GPU that follows rays
# (docs/notes/shadows.md, "Following a ray to the sun"). It is a second file
# and not a switch inside one because a GPU that does not follow rays refuses
# a shader that so much as mentions them.

# The compiler, slangc, comes from vcpkg's shader-slang package. It is a "host"
# dependency in vcpkg.json: a tool that runs on the build machine, as opposed to
# a library that goes into the game. vcpkg installs host tools under the "host
# triplet", which the presets name (VCPKG_HOST_TRIPLET).
find_program(
  AIRSHIP_SLANGC
  slangc
  PATHS "${VCPKG_INSTALLED_DIR}/${VCPKG_HOST_TRIPLET}/tools/shader-slang"
  NO_DEFAULT_PATH
  REQUIRED
)

# One shader file to one .spv file. Anything after the two paths is handed to
# the compiler as it is.
function(airship_compile_shader source output)
  cmake_path(GET output PARENT_PATH directory)
  cmake_path(GET output STEM name)
  add_custom_command(
    OUTPUT "${output}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${directory}"
    COMMAND
      "${AIRSHIP_SLANGC}" "${source}" ${ARGN}
      # SPIR-V 1.6 is the version that belongs to Vulkan 1.3 and later.
      -target spirv -profile spirv_1_6
      # Keeps each entry point's own name. Otherwise they are all renamed "main".
      -fvk-use-entrypoint-name -warnings-as-errors all
      # Stores matrices a column at a time, as GLM does on the C++ side, so a
      # matrix can be handed to a shader as it is. This is slangc's default;
      # it is spelled out because the C++ code depends on it.
      -matrix-layout-column-major
      # Writes the list of files this shader imports, so that changing one of
      # them recompiles it. DEPFILE below hands that list to Ninja.
      -depfile "${output}.d" -o "${output}"
    DEPENDS "${source}"
    DEPFILE "${output}.d"
    COMMENT "Compiling shader ${name}"
    VERBATIM
  )
endfunction()

function(airship_compile_shaders target)
  cmake_parse_arguments(PARSE_ARGV 1 arg "" "OUTPUT_DIRECTORY" "SOURCES;TRACED_SOURCES")
  set(outputs "")
  foreach(source IN LISTS arg_SOURCES)
    cmake_path(ABSOLUTE_PATH source BASE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    cmake_path(GET source STEM name)
    set(output "${arg_OUTPUT_DIRECTORY}/${name}.spv")
    airship_compile_shader("${source}" "${output}")
    list(APPEND outputs "${output}")
  endforeach()
  foreach(source IN LISTS arg_TRACED_SOURCES)
    cmake_path(ABSOLUTE_PATH source BASE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    cmake_path(GET source STEM name)
    set(output "${arg_OUTPUT_DIRECTORY}/${name}-traced.spv")
    # The compiler is told what a shader may use (the profile, in
    # airship_compile_shader), and stops at anything more unless it is
    # named: here, asking rays.
    airship_compile_shader("${source}" "${output}" -DTRACED_SHADOWS -capability spvRayQueryKHR)
    list(APPEND outputs "${output}")
  endforeach()
  add_custom_target(${target} ALL DEPENDS ${outputs})
  # Shipped next to the game, in the same place relative to it as in the build.
  install(FILES ${outputs} DESTINATION shaders)
endfunction()
