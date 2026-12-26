# The rules of the card game, without any screen. See card_match.h.
file(GLOB RAGE_CARDS_SOURCES CONFIGURE_DEPENDS *.cpp *.h)
add_library(rage_cards STATIC ${RAGE_CARDS_SOURCES})
target_link_libraries(rage_cards PUBLIC rage_world)
rage_warnings(rage_cards)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
  add_executable(rage_card_table cli/card_table.cpp)
  target_link_libraries(rage_card_table PRIVATE rage_cards)
  rage_warnings(rage_card_table)

  file(GLOB RAGE_CARDS_TESTS CONFIGURE_DEPENDS tests/*.cpp)
  add_executable(rage_cards_tests ${RAGE_CARDS_TESTS})
  target_link_libraries(rage_cards_tests PRIVATE rage_cards)
  rage_warnings(rage_cards_tests)
  add_test(NAME cards COMMAND rage_cards_tests)
endif()
