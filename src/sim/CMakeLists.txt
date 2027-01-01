add_library(airship_sim)
add_library(airship::sim ALIAS airship_sim)

target_sources(
  airship_sim
  PUBLIC FILE_SET CXX_MODULES FILES sim.cppm flight.cppm floating.cppm waves.cppm
  PRIVATE flight.cpp floating.cpp waves.cpp
)
# Public because the module's interface imports `glm`, so anything importing
# airship.sim needs the compiled GLM module too.
target_link_libraries(airship_sim PUBLIC glm::module)

airship_target_warnings(airship_sim)
