enable_language(OBJCXX)

if(CMAKE_OSX_SYSROOT MATCHES "[Ss]imulator")
  set(METAL_SDK iphonesimulator)
  set(METAL_TARGET air64-apple-ios${CMAKE_OSX_DEPLOYMENT_TARGET}-simulator)
else()
  set(METAL_SDK iphoneos)
  set(METAL_TARGET air64-apple-ios${CMAKE_OSX_DEPLOYMENT_TARGET})
endif()
set(SRC ${CMAKE_CURRENT_SOURCE_DIR}/Sources)
set(METALLIB ${CMAKE_CURRENT_BINARY_DIR}/default.metallib)
add_custom_command(
  OUTPUT ${METALLIB}
  COMMAND xcrun -sdk ${METAL_SDK} metal -target ${METAL_TARGET} -std=ios-metal2.4 -Wall -Werror -O2
          -I ${SRC} -c ${SRC}/Shaders.metal -o ${CMAKE_CURRENT_BINARY_DIR}/Shaders.air
  COMMAND xcrun -sdk ${METAL_SDK} metallib ${CMAKE_CURRENT_BINARY_DIR}/Shaders.air -o ${METALLIB}
  DEPENDS ${SRC}/Shaders.metal ${SRC}/ShaderTypes.h
  VERBATIM)

file(GLOB APP_SOURCES CONFIGURE_DEPENDS ${SRC}/*.mm ${SRC}/*.h)
set(APP_ASSETS ${CMAKE_CURRENT_SOURCE_DIR}/Assets.xcassets)
set(NOTICES ${CMAKE_SOURCE_DIR}/THIRD_PARTY.md)  # also the page "Notices": engine/game/app/notices.h
add_executable(RageApp MACOSX_BUNDLE ${APP_SOURCES} ${APP_ASSETS} ${METALLIB} ${NOTICES})
set_source_files_properties(${APP_ASSETS} ${METALLIB} ${NOTICES} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)

target_link_libraries(RageApp PRIVATE rage_levels rage_formats rage_audio rage_game rage_app
  "-framework UIKit" "-framework Foundation" "-framework QuartzCore" "-framework CoreGraphics"
  "-framework Metal" "-framework MetalKit" "-framework AVFoundation" "-framework CoreMedia" "-framework GameController" "-framework CoreHaptics"
  "-framework UniformTypeIdentifiers" "-framework MediaAccessibility")
target_compile_options(RageApp PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
rage_warnings(RageApp)
target_compile_options(RageApp PRIVATE -Wno-unused-parameter)
# What the oldest iOS does not have is used behind @available, or it crashes there.
target_compile_options(RageApp PRIVATE -Werror=unguarded-availability -Werror=unguarded-availability-new)
include(version.cmake)
rage_version(${CMAKE_SOURCE_DIR})
if(EXISTS "${RAGE_HISTORY}")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${RAGE_HISTORY}")
endif()
message(STATUS "Build ${RAGE_BUILD}: ${RAGE_BUILT}")
# Its name is in one place, with the texts that use it.
set(NAME_FILE ${CMAKE_SOURCE_DIR}/engine/game/app/app_name.h)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${NAME_FILE}")
file(STRINGS ${NAME_FILE} RAGE_APP_NAME REGEX "kAppName\\[\\]")
string(REGEX REPLACE ".*\"(.*)\".*" "\\1" RAGE_APP_NAME "${RAGE_APP_NAME}")
if(NOT RAGE_APP_NAME)
  message(FATAL_ERROR "No name for the app in ${NAME_FILE}")
endif()
configure_file(Info.plist.in ${CMAKE_CURRENT_BINARY_DIR}/Info.plist @ONLY)
set_target_properties(RageApp PROPERTIES
  OUTPUT_NAME Rage
  MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_BINARY_DIR}/Info.plist
  XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER com.chihuahua2.rage
  XCODE_ATTRIBUTE_ASSETCATALOG_COMPILER_APPICON_NAME AppIcon
  XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2"
  XCODE_ATTRIBUTE_CLANG_ENABLE_OBJC_ARC YES
  XCODE_ATTRIBUTE_ENABLE_BITCODE NO
  XCODE_ATTRIBUTE_GCC_OPTIMIZATION_LEVEL[variant=Release] 3
  XCODE_GENERATE_SCHEME ON)

# UI tests that use the app with real touches in a simulator: xcodebuild test -scheme RageApp
option(RAGE_UI_TESTS "Add the UI test bundle" OFF)
if(RAGE_UI_TESTS)
  add_library(RageUITests MODULE ${CMAKE_CURRENT_SOURCE_DIR}/UITests/RageUITests.mm ${CMAKE_CURRENT_SOURCE_DIR}/UITests/UpdateUITests.mm)
  add_dependencies(RageUITests RageApp)
  target_link_libraries(RageUITests PRIVATE "-framework CoreGraphics" "-framework UIKit")
  target_include_directories(RageUITests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../engine/game)
  target_compile_options(RageUITests PRIVATE -fobjc-arc)
  set_target_properties(RageUITests PROPERTIES
    BUNDLE ON
    XCTEST ON
    XCTEST_TESTEE RageApp
    XCODE_PRODUCT_TYPE com.apple.product-type.bundle.ui-testing
    MACOSX_BUNDLE_BUNDLE_NAME RageUITests
    MACOSX_BUNDLE_GUI_IDENTIFIER com.chihuahua2.rage.uitests
    XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER com.chihuahua2.rage.uitests
    XCODE_ATTRIBUTE_TEST_TARGET_NAME RageApp
    XCODE_ATTRIBUTE_USES_XCTRUNNER YES
    XCODE_ATTRIBUTE_ENABLE_TESTING_SEARCH_PATHS YES
    XCODE_ATTRIBUTE_CODE_SIGN_IDENTITY "-"
    XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2")
endif()
