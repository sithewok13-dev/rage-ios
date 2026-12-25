# A playable level: player, pistol, bandits and mission. See game.h.
add_library(rage_game STATIC
  assets.cpp bandit.cpp bandit_traits.cpp character_model.cpp game.cpp game_combat.cpp game_sound.cpp game_story.cpp campaign.cpp inventory.cpp loot.cpp projectile.cpp script_flights.cpp solids.cpp strings.cpp weapon.cpp)
target_link_libraries(rage_game PUBLIC rage_story rage_vehicle rage_world rage_nav rage_anim rage_audio)
rage_warnings(rage_game)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
  add_executable(rage_game_tests tests/game_tests.cpp tests/combat_tests.cpp tests/campaign_tests.cpp)
  target_link_libraries(rage_game_tests PRIVATE rage_game)
  rage_warnings(rage_game_tests)
  add_test(NAME game COMMAND rage_game_tests)
endif()
