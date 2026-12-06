# airship_add_test(<name> SOURCES <files...> LIBRARIES <targets...>)
# Builds one Catch2 test executable and registers each of its test cases with CTest.
function(airship_add_test name)
  cmake_parse_arguments(PARSE_ARGV 1 arg "" "" "SOURCES;LIBRARIES")
  add_executable(${name} ${arg_SOURCES})
  target_link_libraries(${name} PRIVATE ${arg_LIBRARIES} Catch2::Catch2WithMain)
  airship_target_warnings(${name})
  catch_discover_tests(${name})
endfunction()

airship_add_test(
  core_tests
  SOURCES core/language_mode.test.cpp core/time.test.cpp
  LIBRARIES airship::core
)
airship_add_test(platform_tests SOURCES platform/window.test.cpp LIBRARIES airship::platform)
