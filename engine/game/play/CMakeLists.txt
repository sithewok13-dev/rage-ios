# A playable level: player, pistol, bandits and mission. See game.h.
add_library(rage_game STATIC
  assets.cpp bandit.cpp bandit_traits.cpp character_model.cpp game.cpp game_combat.cpp game_sound.cpp inventory.cpp loot.cpp projectile.cpp script_flights.cpp solids.cpp strings.cpp weapon.cpp)
target_link_libraries(rage_game PUBLIC rage_world rage_nav rage_anim rage_audio)
rage_warnings(rage_game)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
  add_executable(rage_game_tests tests/game_tests.cpp tests/combat_tests.cpp)
  target_link_libraries(rage_game_tests PRIVATE rage_game)
  rage_warnings(rage_game_tests)
  add_test(NAME game COMMAND rage_game_tests)
endif()
