add_executable(airship_app main.cpp)
set_target_properties(airship_app PROPERTIES OUTPUT_NAME airship-delivery)
target_link_libraries(
  airship_app
  PRIVATE airship::core airship::demo airship::gfx airship::platform airship::scene airship::ui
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
  # A scene is chosen by name, and each one is built even with nothing to draw it.
  add_test(
    NAME app_starts_in_a_named_scene
    COMMAND airship_app --headless --frames 1 --scene airship
  )
  add_test(NAME app_rejects_unknown_scene COMMAND airship_app --headless --scene no-such-scene)
  add_test(NAME app_lists_its_scenes COMMAND airship_app --list-scenes)
  set_tests_properties(
    app_lists_its_scenes
    PROPERTIES
      PASS_REGULAR_EXPRESSION
        "^clear-colour\ntriangle\n.*\nsunlight\nbright-light\nmaterials\nsurface-pictures\nshadows\nairship\n"
  )
  # Goes round every scene several times over, building each one again.
  add_test(
    NAME app_changes_scene
    COMMAND airship_app --headless --frames 20 --next-scene-every 3
  )
  # The window changes size several times and the game carries on.
  add_test(
    NAME app_resizes_its_window
    COMMAND airship_app --headless --frames 20 --resize-every 4
  )
  # Time counted by frames, stopped at one frame and the drawing at another.
  add_test(
    NAME app_counts_time_by_frames
    COMMAND airship_app --headless --frames 20 --scene shadows --still-after 5 --hold-after 10
  )
  set_tests_properties(app_rejects_unknown_scene PROPERTIES WILL_FAIL TRUE)
endif()
