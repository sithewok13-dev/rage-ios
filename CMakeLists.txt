cmake_minimum_required(VERSION 3.22)

# Linux/macOS: engine library, tests and the rage_preview tool.
# iOS (-DCMAKE_SYSTEM_NAME=iOS -G Xcode): engine library and the app in apple/.
project(rage_ios LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "" FORCE)
endif()
option(RAGE_SANITIZE "Build with address and undefined-behaviour sanitizers" OFF)
option(RAGE_WERROR "Treat warnings in platform code as errors" OFF)
if(RAGE_SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
  add_compile_definitions(_GLIBCXX_ASSERTIONS)  # an index past the end, also where it is still in the memory of the list
  add_link_options(-fsanitize=address,undefined)
endif()
find_package(Threads REQUIRED)

function(rage_warnings target)
  # Xcode asks for the last one by itself: so it is found here, before the Macs.
  target_compile_options(${target} PRIVATE -Wall -Wextra $<$<CXX_COMPILER_ID:Clang>:-Wshorten-64-to-32> $<$<BOOL:${RAGE_WERROR}>:-Werror>)
endfunction()

file(GLOB RAGE_ENGINE_SOURCES CONFIGURE_DEPENDS
  engine/core/*.cpp engine/core/*.h engine/scene/*.cpp engine/scene/*.h engine/render/*.cpp engine/render/*.h)
add_library(rage_engine STATIC ${RAGE_ENGINE_SOURCES})
target_include_directories(rage_engine PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
rage_warnings(rage_engine)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
  enable_testing()
endif()

# Game data readers, once they exist. See engine/scene/level_provider.h.
add_library(rage_levels INTERFACE)
target_link_libraries(rage_levels INTERFACE rage_engine)
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/engine/formats/CMakeLists.txt)
  add_subdirectory(engine/formats)
  add_subdirectory(engine/swf)
  add_subdirectory(engine/anim)
  add_subdirectory(engine/audio)
  add_subdirectory(engine/ai/nav)
  add_subdirectory(engine/game/world)
  add_subdirectory(engine/game/story)
  add_subdirectory(engine/game/cards)
  add_subdirectory(engine/game/vehicle)
  add_subdirectory(engine/game/play)
  add_subdirectory(engine/game/app)
  if(TARGET rage_formats)
    target_link_libraries(rage_levels INTERFACE rage_formats rage_engine)
    target_compile_definitions(rage_levels INTERFACE RAGE_HAVE_FORMATS=1)
  endif()
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
  add_subdirectory(apple)
  return()
endif()

add_library(rage_software STATIC engine/render/preview/software_renderer.cpp engine/render/preview/flash_meter.cpp engine/render/preview/flicker_meter.cpp)
target_link_libraries(rage_software PUBLIC rage_engine Threads::Threads)
rage_warnings(rage_software)

add_executable(rage_preview engine/render/preview/main.cpp)
target_link_libraries(rage_preview PRIVATE rage_software rage_levels)
rage_warnings(rage_preview)

add_executable(rage_play engine/game/play/cli/rage_play.cpp engine/game/play/cli/bot.cpp engine/game/play/cli/monkey.cpp engine/game/play/cli/race_life.cpp engine/game/play/cli/watcher.cpp engine/game/play/cli/gait.cpp engine/game/play/cli/gun_table.cpp)
target_link_libraries(rage_play PRIVATE rage_app rage_game rage_software rage_levels)
rage_warnings(rage_play)
add_executable(rage_load engine/game/play/cli/rage_load.cpp)
target_link_libraries(rage_load PRIVATE rage_app rage_game rage_levels)
rage_warnings(rage_load)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_executable(rage_memory engine/game/play/cli/rage_memory.cpp)
  target_link_libraries(rage_memory PRIVATE rage_app rage_game rage_levels)
  rage_warnings(rage_memory)
endif()
add_executable(rage_town engine/game/town/cli/rage_town.cpp)
target_link_libraries(rage_town PRIVATE rage_game)
rage_warnings(rage_town)

if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tools/CMakeLists.txt)
  add_subdirectory(tools)
endif()
add_subdirectory(tests)
