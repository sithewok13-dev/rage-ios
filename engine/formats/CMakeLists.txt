# Readers for the game's data files; see rage_level.h for how a level becomes a Scene.
add_library(rage_formats STATIC
  bcm.cpp bimage.cpp bmodel.cpp cutout.cpp decl.cpp environment.cpp foliage.cpp inflate.cpp installation.cpp level.cpp material.cpp material_motion.cpp page_atlas.cpp particle_decl.cpp fx_decl.cpp plain_image.cpp
  rage_level.cpp resources.cpp screen_video.cpp vt.cpp texture_packer.cpp wrong_folder.cpp zip_unpack.cpp game_files.cpp)
target_link_libraries(rage_formats PUBLIC rage_engine Threads::Threads)
rage_warnings(rage_formats)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
  add_executable(ragels cli/ragels.cpp)
  target_link_libraries(ragels PRIVATE rage_formats)
  rage_warnings(ragels)
  add_executable(rage_pages cli/rage_pages.cpp)
  target_link_libraries(rage_pages PRIVATE rage_formats)
  rage_warnings(rage_pages)
  add_executable(rage_copy cli/rage_copy.cpp)
  target_link_libraries(rage_copy PRIVATE rage_formats)
  rage_warnings(rage_copy)
endif()
