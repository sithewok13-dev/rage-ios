# The loop around the missions: settlers and what they say, jobs across levels, saving. See story.h and people.h.
add_library(rage_story STATIC
  anim_web.cpp interactions.cpp people.cpp save_file.cpp story.cpp voice_line.cpp)
target_link_libraries(rage_story PUBLIC rage_world rage_anim)
rage_warnings(rage_story)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
  add_executable(rage_story_run cli/rage_story.cpp)
  target_link_libraries(rage_story_run PRIVATE rage_story rage_game rage_software rage_levels)
  rage_warnings(rage_story_run)

  add_executable(rage_story_tests tests/story_tests.cpp)
  target_link_libraries(rage_story_tests PRIVATE rage_story)
  rage_warnings(rage_story_tests)
  enable_testing()
  add_test(NAME story COMMAND rage_story_tests)
endif()
