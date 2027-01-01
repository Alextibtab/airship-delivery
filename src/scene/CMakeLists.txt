add_library(airship_scene)
add_library(airship::scene ALIAS airship_scene)

target_sources(
  airship_scene
  PUBLIC FILE_SET CXX_MODULES FILES camera.cppm chase_camera.cppm fly_camera.cppm scene.cppm
  PRIVATE camera.cpp chase_camera.cpp fly_camera.cpp
)
# Public because the module's interface imports `glm`, so anything importing
# airship.scene needs the compiled GLM module too.
target_link_libraries(airship_scene PUBLIC glm::module)

airship_target_warnings(airship_scene)
