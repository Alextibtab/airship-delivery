add_executable(airship_app main.cpp)
set_target_properties(airship_app PROPERTIES OUTPUT_NAME airship-delivery)
target_link_libraries(airship_app PRIVATE airship::core airship::platform)

airship_target_warnings(airship_app)

if(BUILD_TESTING)
  # Starts the real executable without a display and lets it run for half a second.
  add_test(NAME app_smoke COMMAND airship_app --headless --frames 30)
  add_test(NAME app_rejects_unknown_option COMMAND airship_app --no-such-option)
  set_tests_properties(app_rejects_unknown_option PROPERTIES WILL_FAIL TRUE)
endif()
