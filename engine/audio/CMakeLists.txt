# Sound: ADPCM recordings, sound declarations, the mixer and the level's sound emitters.
# See sound_system.h for how the parts fit together.
add_library(rage_audio STATIC
  audio_clip.cpp echo.cpp mixer.cpp sound_decl.cpp sound_emitters.cpp sound_library.cpp sound_rooms.cpp sound_system.cpp)
target_link_libraries(rage_audio PUBLIC rage_formats rage_engine Threads::Threads)
rage_warnings(rage_audio)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
  add_executable(rage_sound cli/rage_sound.cpp)
  target_link_libraries(rage_sound PRIVATE rage_audio)
  rage_warnings(rage_sound)

  add_executable(rage_audio_tests tests/audio_tests.cpp tests/echo_tests.cpp)
  target_link_libraries(rage_audio_tests PRIVATE rage_audio)
  rage_warnings(rage_audio_tests)
  enable_testing()
  add_test(NAME audio COMMAND rage_audio_tests)
endif()
