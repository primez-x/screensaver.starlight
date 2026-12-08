cmake_minimum_required(VERSION 3.20)
project(screensaver.starlight LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
option(STARLIGHT_BUILD_ADDON "Build the Kodi GLES add-on" ON)
option(STARLIGHT_DEV "Development build: frame pacing log and /tmp/starlight-dev.txt time control" OFF)
include(CTest)

# The scene model has no Kodi or GL dependency, so host tests link the same code as the add-on.
add_library(starlight_scene STATIC src/Scene.cpp)
set_target_properties(starlight_scene PROPERTIES POSITION_INDEPENDENT_CODE ON
  CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN YES)
target_include_directories(starlight_scene PUBLIC src)
target_compile_options(starlight_scene PRIVATE -Wall -Wextra -Werror)

if(STARLIGHT_BUILD_ADDON)
  find_path(KODI_INCLUDE_DIR kodi/addon-instance/Screensaver.h REQUIRED)
  find_path(GLES_INCLUDE_DIR GLES3/gl3.h REQUIRED)
  find_library(GLES_LIBRARY GLESv2 REQUIRED)
  file(READ "${CMAKE_CURRENT_SOURCE_DIR}/resources/shaders/common.glsl" COMMON_GLSL)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/shaders/common.glsl")
  foreach(shader sky star disk jet glyph present)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
      "${CMAKE_CURRENT_SOURCE_DIR}/resources/shaders/${shader}.vert"
      "${CMAKE_CURRENT_SOURCE_DIR}/resources/shaders/${shader}.frag")
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/resources/shaders/${shader}.vert" ${shader}_VERT)
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/resources/shaders/${shader}.frag" ${shader}_FRAG)
    string(REPLACE "// STARLIGHT_COMMON" "${COMMON_GLSL}" ${shader}_FRAG "${${shader}_FRAG}")
  endforeach()
  configure_file(src/Shaders.h.in ${CMAKE_CURRENT_BINARY_DIR}/Shaders.h @ONLY)
  add_library(screensaver.starlight MODULE src/Starlight.cpp src/Renderer.cpp)
  set_target_properties(screensaver.starlight PROPERTIES PREFIX "" CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN YES)
  target_include_directories(screensaver.starlight SYSTEM PRIVATE ${KODI_INCLUDE_DIR} ${GLES_INCLUDE_DIR})
  target_include_directories(screensaver.starlight PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
  target_compile_definitions(screensaver.starlight PRIVATE BUILD_KODI_ADDON TARGET_POSIX TARGET_LINUX
    ADDON_INSTANCE_VERSION_SCREENSAVER_USED ADDON_GLOBAL_VERSION_GUI_USED
    $<$<BOOL:${STARLIGHT_DEV}>:STARLIGHT_DEV>)
  target_compile_options(screensaver.starlight PRIVATE -Wall -Wextra -Werror)
  target_link_libraries(screensaver.starlight PRIVATE starlight_scene ${GLES_LIBRARY})
  target_link_options(screensaver.starlight PRIVATE -Wl,--no-undefined)
  install(TARGETS screensaver.starlight LIBRARY DESTINATION screensaver.starlight)
  install(FILES addon.xml LICENSE.txt icon.png fanart.jpg DESTINATION screensaver.starlight)
  install(DIRECTORY resources DESTINATION screensaver.starlight PATTERN shaders EXCLUDE)
endif()

if(BUILD_TESTING)
  add_executable(scene_test tests/scene_test.cpp)
  target_link_libraries(scene_test PRIVATE starlight_scene)
  target_compile_options(scene_test PRIVATE -Wall -Wextra -Werror)
  add_test(NAME scene COMMAND scene_test)
endif()
