# A playable level: player, pistol, bandits and mission. See game.h.
file(GLOB RAGE_GAME_SOURCES CONFIGURE_DEPENDS *.cpp *.h ../cinematic/*.cpp ../cinematic/*.h ../town/*.cpp ../town/*.h ../opening/*.cpp ../opening/*.h ../race/*.cpp ../race/*.h)
add_library(rage_game STATIC ${RAGE_GAME_SOURCES})
target_link_libraries(rage_game PUBLIC rage_screens rage_story rage_cards rage_vehicle rage_world rage_nav rage_anim rage_audio)
rage_warnings(rage_game)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
  file(GLOB RAGE_GAME_TESTS CONFIGURE_DEPENDS tests/*.cpp ../cinematic/tests/*.cpp ../town/tests/*.cpp ../opening/tests/*.cpp ../race/tests/*.cpp)
  add_executable(rage_game_tests ${RAGE_GAME_TESTS})
  target_link_libraries(rage_game_tests PRIVATE rage_game)
  rage_warnings(rage_game_tests)
  add_test(NAME game COMMAND rage_game_tests)
endif()
