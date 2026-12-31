add_library(airship_ui)
add_library(airship::ui ALIAS airship_ui)

target_sources(airship_ui PUBLIC FILE_SET CXX_MODULES FILES theme.cppm ui.cppm PRIVATE ui.cpp)
target_link_libraries(
  airship_ui
  PUBLIC airship::gfx airship::platform airship::sim
  PRIVATE imgui::imgui
)

airship_target_warnings(airship_ui)
