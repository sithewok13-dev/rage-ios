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
add_executable(RageApp MACOSX_BUNDLE ${APP_SOURCES} ${APP_ASSETS} ${METALLIB})
set_source_files_properties(${APP_ASSETS} ${METALLIB} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)

target_link_libraries(RageApp PRIVATE rage_levels
  "-framework UIKit" "-framework Foundation" "-framework QuartzCore" "-framework CoreGraphics"
  "-framework Metal" "-framework MetalKit" "-framework GameController")
target_compile_options(RageApp PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
rage_warnings(RageApp)
target_compile_options(RageApp PRIVATE -Wno-unused-parameter)
set_target_properties(RageApp PROPERTIES
  OUTPUT_NAME Rage
  MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in
  XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER com.chihuahua2.rage
  XCODE_ATTRIBUTE_ASSETCATALOG_COMPILER_APPICON_NAME AppIcon
  XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2"
  XCODE_ATTRIBUTE_CLANG_ENABLE_OBJC_ARC YES
  XCODE_ATTRIBUTE_ENABLE_BITCODE NO
  XCODE_ATTRIBUTE_GCC_OPTIMIZATION_LEVEL[variant=Release] 3
  XCODE_GENERATE_SCHEME ON)
