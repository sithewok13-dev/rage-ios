# The logic of a level: entities, activation, missions. See world.h. Needs rage_formats.
file(GLOB RAGE_WORLD_SOURCES CONFIGURE_DEPENDS *.cpp *.h)
add_library(rage_world STATIC ${RAGE_WORLD_SOURCES})
target_link_libraries(rage_world PUBLIC rage_formats)
rage_warnings(rage_world)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
  add_executable(rage_world_run cli/world_run.cpp)
  target_link_libraries(rage_world_run PRIVATE rage_world)
  rage_warnings(rage_world_run)

  file(GLOB RAGE_WORLD_TESTS CONFIGURE_DEPENDS tests/*.cpp)
  add_executable(rage_world_tests ${RAGE_WORLD_TESTS})
  target_link_libraries(rage_world_tests PRIVATE rage_world)
  rage_warnings(rage_world_tests)
  enable_testing()
  add_test(NAME world COMMAND rage_world_tests)
endif()
