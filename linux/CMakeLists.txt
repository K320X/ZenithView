cmake_minimum_required(VERSION 3.16)
project(ZenithView VERSION 1.0.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(PkgConfig REQUIRED)
find_package(Threads REQUIRED)
pkg_check_modules(DEPS REQUIRED IMPORTED_TARGET
  sdl3 freetype2 libpng libturbojpeg libwebp libwebpdemux libtiff-4 libheif libexif)
# libmpv and FFmpeg: headers only. They are loaded when the first video (or video thumbnail) needs them,
# so opening photos never loads the video libraries.
pkg_check_modules(VIDEO REQUIRED mpv libavformat libavcodec libswscale libavutil)
# giflib does not ship a pkg-config file on most distributions
find_path(GIF_INCLUDE_DIR gif_lib.h REQUIRED)
find_library(GIF_LIBRARY gif REQUIRED)

set(SOURCES
  src/app.cpp src/render.cpp src/image_decode.cpp src/platform.cpp src/details.cpp
  src/thumbs.cpp src/video.cpp src/edit.cpp src/dynload.cpp)

add_executable(zenithview ${SOURCES})
target_include_directories(zenithview PRIVATE src third_party/stb ${GIF_INCLUDE_DIR} ${VIDEO_INCLUDE_DIRS})
target_link_libraries(zenithview PRIVATE PkgConfig::DEPS ${GIF_LIBRARY} Threads::Threads ${CMAKE_DL_LIBS})
target_compile_options(zenithview PRIVATE -Wall -Wno-unused-function -Wno-missing-field-initializers)

# Run from the build folder: fonts and the window icon next to the executable
add_custom_command(TARGET zenithview POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/fonts $<TARGET_FILE_DIR:zenithview>/fonts
  COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/../res/icons/hicolor/64x64/apps/zenithview.png $<TARGET_FILE_DIR:zenithview>/zenithview.png)

# Renderer test (draws every icon and text style to a PNG)
add_executable(test_render EXCLUDE_FROM_ALL tools/test_render.cpp src/render.cpp)
target_include_directories(test_render PRIVATE src)
target_link_libraries(test_render PRIVATE PkgConfig::DEPS)

include(GNUInstallDirs)
install(TARGETS zenithview RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(DIRECTORY fonts/ DESTINATION ${CMAKE_INSTALL_DATADIR}/zenithview/fonts)
install(DIRECTORY ../res/icons/hicolor DESTINATION ${CMAKE_INSTALL_DATADIR}/icons)
install(FILES packaging/zenithview.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES packaging/io.github.k320x.ZenithView.metainfo.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
