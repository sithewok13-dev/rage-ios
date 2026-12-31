# Skeletal animation: clips, blending, skinning, and md6Def resolution. Needs rage_formats.
add_library(rage_anim STATIC pose.cpp md6_anim.cpp md6_def.cpp character.cpp foot_hold.cpp)
target_link_libraries(rage_anim PUBLIC rage_engine rage_formats)
rage_warnings(rage_anim)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
  add_executable(rage_anim_tests tests/anim_tests.cpp tests/foot_hold_tests.cpp)
  target_link_libraries(rage_anim_tests PRIVATE rage_anim)
  rage_warnings(rage_anim_tests)
  add_test(NAME anim COMMAND rage_anim_tests)

  # Renders frames of a clip, and checks every clip in a copy of the game.
  add_executable(rageanim cli/rageanim.cpp)
  target_link_libraries(rageanim PRIVATE rage_anim rage_software)
  rage_warnings(rageanim)
endif()
