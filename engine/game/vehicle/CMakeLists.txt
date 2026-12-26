# Driving: tuning data, physics, camera, model, sounds and roads. See vehicle.h. Needs rage_world, rage_nav,
# rage_anim and rage_audio.
add_library(rage_vehicle STATIC
  chase_camera.cpp curve_table.cpp roads.cpp vehicle.cpp vehicle_ai.cpp vehicle_combat.cpp vehicle_ground.cpp vehicle_model.cpp vehicle_sound.cpp
  vehicle_spec.cpp)
target_link_libraries(rage_vehicle PUBLIC rage_world rage_nav rage_anim rage_audio)
rage_warnings(rage_vehicle)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
  add_executable(rage_vehicle_tests tests/vehicle_tests.cpp tests/vehicle_combat_tests.cpp)
  target_link_libraries(rage_vehicle_tests PRIVATE rage_vehicle)
  rage_warnings(rage_vehicle_tests)
  add_test(NAME vehicle COMMAND rage_vehicle_tests)

  # Needs targets that the top-level file defines later; they are looked up when linking.
  add_executable(rage_drive cli/rage_drive.cpp)
  target_link_libraries(rage_drive PRIVATE rage_vehicle rage_software rage_levels)
  rage_warnings(rage_drive)
endif()
