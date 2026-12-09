# What goes into the archive a player downloads, and how the archive is made.
#
# Two standard CMake mechanisms are used. install() rules say which files a
# finished build is made of and where each goes. CPack, which ships with CMake,
# runs those rules into an empty folder and archives the result:
#
#   cpack --preset release           (Linux, a .tar.gz)
#   cpack --preset windows-release   (Windows, a .zip)
#
# The archive is written to build/<preset>/packages/. tools/check-package.sh
# checks one.

# The archive holds a single folder, with the game at its top level.
install(TARGETS airship_app RUNTIME DESTINATION .)
install(FILES "${CMAKE_SOURCE_DIR}/packaging/README.txt" DESTINATION .)
# Our own licence (MIT). It asks that its text goes with every copy, and a copy
# of the game is one. Renamed so that it opens with a double-click on Windows.
install(FILES "${CMAKE_SOURCE_DIR}/LICENSE" DESTINATION . RENAME LICENSE.txt)

# Licences of the third-party code that is built into the executable. Each one
# asks for its text to accompany copies of the program. A library that only the
# tests use, such as Catch2, is not shipped and is not listed.
#
# vcpkg installs every package's licence as share/<package>/copyright.
function(airship_install_vcpkg_licence package)
  set(licence "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/share/${package}/copyright")
  if(NOT EXISTS "${licence}")
    message(FATAL_ERROR "No licence text for ${package}: ${licence} does not exist.")
  endif()
  install(FILES "${licence}" DESTINATION licenses RENAME "${package}.txt")
endfunction()
airship_install_vcpkg_licence(fastgltf)
airship_install_vcpkg_licence(glm)
airship_install_vcpkg_licence(sdl3)
# simdjson reads the JSON inside a glTF file for fastgltf.
airship_install_vcpkg_licence(simdjson)
airship_install_vcpkg_licence(stb)
airship_install_vcpkg_licence(vulkan-headers)
airship_install_vcpkg_licence(vulkan-memory-allocator)
# Dear ImGui does not come from vcpkg (see ImGui.cmake), so its licence is taken
# from its own source folder.
install(FILES "${imgui_SOURCE_DIR}/LICENSE.txt" DESTINATION licenses RENAME imgui.txt)

if(WIN32)
  # The Microsoft C++ runtime DLLs (vcruntime140.dll and friends) are not part of
  # Windows. This standard CMake module finds the copies that come with the
  # compiler, which Microsoft allows to be redistributed, and installs them next
  # to the executable, so the game starts on a machine that has never had Visual
  # Studio or its "redistributable" installer run on it.
  set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION .)
  include(InstallRequiredSystemLibraries)
  set(CPACK_GENERATOR ZIP)
  set(airship_package_system windows)
else()
  set(CPACK_GENERATOR TGZ)
  set(airship_package_system linux)
endif()

# x64 is the only processor type we build for.
set(CPACK_PACKAGE_FILE_NAME "airship-delivery-${PROJECT_VERSION}-${airship_package_system}-x64")
set(CPACK_PACKAGE_DIRECTORY "${CMAKE_BINARY_DIR}/packages")
# The archive extracts to one folder of the same name, not loose files.
set(CPACK_INCLUDE_TOPLEVEL_DIRECTORY ON)
include(CPack)
