# airship_copy_assets(<target> OUTPUT_DIRECTORY <dir> FILES <files...>)
#
# Copies each file, keeping its folder, into <dir> whenever it changes, and
# installs it under assets/ in a package. Building <target> copies them all.
# Files are listed one by one, like source files, so that adding an asset is a
# visible change and nothing is shipped by accident.
function(airship_copy_assets target)
  cmake_parse_arguments(PARSE_ARGV 1 arg "" "OUTPUT_DIRECTORY" "FILES")
  set(outputs "")
  foreach(file IN LISTS arg_FILES)
    set(source "${CMAKE_CURRENT_SOURCE_DIR}/${file}")
    set(output "${arg_OUTPUT_DIRECTORY}/${file}")
    cmake_path(GET output PARENT_PATH output_folder)
    cmake_path(GET file PARENT_PATH folder)
    add_custom_command(
      OUTPUT "${output}"
      COMMAND "${CMAKE_COMMAND}" -E make_directory "${output_folder}"
      COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${source}" "${output}"
      DEPENDS "${source}"
      COMMENT "Copying asset ${file}"
      VERBATIM
    )
    list(APPEND outputs "${output}")
    install(FILES "${source}" DESTINATION "assets/${folder}")
  endforeach()
  add_custom_target(${target} ALL DEPENDS ${outputs})
endfunction()
