# Navigation for characters: the game's own walkable areas, path finding and line of sight.
# Needs rage_formats, so add this directory after engine/formats.
add_library(rage_nav STATIC aas.cpp nav_mesh.cpp world_trace.cpp)
target_link_libraries(rage_nav PUBLIC rage_formats)
rage_warnings(rage_nav)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
  add_executable(rage_nav_tests nav_test.cpp)
  target_link_libraries(rage_nav_tests PRIVATE rage_nav)
  rage_warnings(rage_nav_tests)
  add_test(NAME nav COMMAND rage_nav_tests)
endif()
