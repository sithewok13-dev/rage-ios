# The logic of a level: entities, activation, missions. See world.h. Needs rage_formats.
add_library(rage_world STATIC
  decl_library.cpp entities.cpp fields.cpp game_level.cpp jobs.cpp world.cpp)
target_link_libraries(rage_world PUBLIC rage_formats)
rage_warnings(rage_world)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
  add_executable(rage_world_run cli/world_run.cpp)
  target_link_libraries(rage_world_run PRIVATE rage_world)
  rage_warnings(rage_world_run)

  add_executable(rage_world_tests tests/world_tests.cpp)
  target_link_libraries(rage_world_tests PRIVATE rage_world)
  rage_warnings(rage_world_tests)
  enable_testing()
  add_test(NAME world COMMAND rage_world_tests)
endif()
