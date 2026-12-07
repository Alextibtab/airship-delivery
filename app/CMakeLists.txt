add_executable(airship_app main.cpp)
set_target_properties(airship_app PROPERTIES OUTPUT_NAME airship-delivery)
target_link_libraries(
  airship_app
  PRIVATE airship::assets airship::core airship::gfx airship::platform airship::scene airship::ui
)

# Building the game also builds the shaders it loads.
add_dependencies(airship_app airship_shaders airship_assets_files)

airship_target_warnings(airship_app)

if(BUILD_TESTING)
  # Starts the real executable without a display and lets it run for half a second.
  add_test(NAME app_smoke COMMAND airship_app --headless --frames 30)
  # The same, with the environment asking SDL for a real display driver and no
  # display available. Headless mode has to win.
  add_test(
    NAME app_headless_ignores_video_driver_environment
    COMMAND airship_app --headless --frames 1
  )
  set_tests_properties(
    app_headless_ignores_video_driver_environment
    PROPERTIES ENVIRONMENT "SDL_VIDEO_DRIVER=x11;SDL_VIDEODRIVER=x11;DISPLAY=;WAYLAND_DISPLAY="
  )
  add_test(NAME app_rejects_unknown_option COMMAND airship_app --no-such-option)
  set_tests_properties(app_rejects_unknown_option PROPERTIES WILL_FAIL TRUE)
endif()
