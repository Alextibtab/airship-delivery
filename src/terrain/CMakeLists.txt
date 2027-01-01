add_library(airship_terrain)
add_library(airship::terrain ALIAS airship_terrain)

target_sources(
  airship_terrain
  PUBLIC
    FILE_SET CXX_MODULES
      FILES archipelago.cppm height_field.cppm island.cppm noise.cppm terrain.cppm
  PRIVATE archipelago.cpp island.cpp noise.cpp
)
# Public because the module's interface imports `glm`, so anything importing
# airship.terrain needs the compiled GLM module too.
target_link_libraries(airship_terrain PUBLIC glm::module)

airship_target_warnings(airship_terrain)
