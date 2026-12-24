cmake_minimum_required(VERSION 3.28)
project(ttymd VERSION 0.2.0 LANGUAGES C CXX)
include(GNUInstallDirs)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Documents are untrusted: turn a memory mistake into a crash rather than a foothold. Set
# before the dependencies, so they are built the same way.
include(CheckPIESupported)
check_pie_supported()
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
add_compile_options(-fstack-protector-strong)
add_compile_definitions(_GLIBCXX_ASSERTIONS)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_link_options(-Wl,-z,relro,-z,now)
endif()

# MD4C would otherwise switch every library in the project to shared.
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)

include(FetchContent)
FetchContent_Declare(stb
  GIT_REPOSITORY https://github.com/nothings/stb
  GIT_TAG 21866938dc8288aec83f31bb02e655a0d3847cd7)
FetchContent_Declare(ftxui
  GIT_REPOSITORY https://github.com/ArthurSonzogni/FTXUI
  GIT_TAG f921fad208912747c17d129a8ef75ec7624b6eec  # v7.0.3
  EXCLUDE_FROM_ALL)
# MicroTeX, openmath branch: we use its core and compile its Cairo backend ourselves.
set(CAIRO ON)
set(BUILD_STATIC ON)
set(HAVE_LOG OFF)
set(GRAPHICS_DEBUG OFF)
FetchContent_Declare(microtex
  GIT_REPOSITORY https://github.com/NanoMichael/MicroTeX
  GIT_TAG 086f4eb740270b28bd0c61a0a359aea9300d61ae
  EXCLUDE_FROM_ALL)
FetchContent_Declare(md4c
  GIT_REPOSITORY https://github.com/mity/md4c
  GIT_TAG 7fc1815a5eeba2af7d6120a76202bf59f3b6e6e4  # v0.6.0
  EXCLUDE_FROM_ALL)
set(LUNASVG_BUILD_EXAMPLES OFF)
FetchContent_Declare(lunasvg
  GIT_REPOSITORY https://github.com/sammycage/lunasvg
  GIT_TAG 83c58df8103dc7dca423dfd824992af94d49bed6  # v3.5.0
  PATCH_COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/no_svg_file_links.cmake
  EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(stb ftxui microtex md4c lunasvg)

find_package(Fontconfig REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(CAIRO_LIBS REQUIRED IMPORTED_TARGET cairo pango pangocairo freetype2)

add_library(render src/render.cpp)
target_include_directories(render PUBLIC src)

add_library(terminal src/terminal.cpp)
target_link_libraries(terminal PUBLIC render)

pkg_check_modules(IMAGE_LIBS REQUIRED IMPORTED_TARGET libwebp libwebpdemux libtiff-4)
# AVIF is optional until libavif's headers are installed (Ubuntu: libavif-dev).
find_path(AVIF_INCLUDE_DIR avif/avif.h)
find_library(AVIF_LIBRARY NAMES avif)

add_library(child src/child.cpp)
target_link_libraries(child PUBLIC render)

add_library(images src/images.cpp)
target_link_libraries(images PUBLIC render PRIVATE child lunasvg::lunasvg PkgConfig::IMAGE_LIBS)
target_include_directories(images SYSTEM PRIVATE ${stb_SOURCE_DIR})
if(AVIF_INCLUDE_DIR AND AVIF_LIBRARY)
  target_compile_definitions(images PUBLIC HAVE_AVIF)
  target_include_directories(images SYSTEM PRIVATE ${AVIF_INCLUDE_DIR})
  target_link_libraries(images PRIVATE ${AVIF_LIBRARY})
else()
  message(WARNING "libavif headers not found: AVIF images will not be shown")
endif()

# entity.c: MD4C's table of named HTML entities.
add_library(markdown src/markdown.cpp src/unicode_math.cpp src/math_layout.cpp src/highlight.cpp
  ${md4c_SOURCE_DIR}/src/entity.c)
target_include_directories(markdown PUBLIC src)
target_include_directories(markdown SYSTEM PRIVATE ${md4c_SOURCE_DIR}/src)
target_link_libraries(markdown PUBLIC render PRIVATE md4c ftxui::screen)

add_library(viewer src/viewer.cpp)
target_link_libraries(viewer PUBLIC render ftxui::dom ftxui::screen)

add_library(formula src/formula.cpp ${microtex_SOURCE_DIR}/platform/cairo/graphic_cairo.cpp)
set_source_files_properties(${microtex_SOURCE_DIR}/platform/cairo/graphic_cairo.cpp PROPERTIES
  COMPILE_OPTIONS "-include;${CMAKE_CURRENT_SOURCE_DIR}/cmake/fontconfig_compat.h")
target_include_directories(formula PUBLIC src)
target_include_directories(formula SYSTEM PRIVATE
  ${microtex_SOURCE_DIR}/lib ${microtex_SOURCE_DIR}/platform/cairo)
target_link_libraries(formula PRIVATE child microtex PkgConfig::CAIRO_LIBS Fontconfig::Fontconfig)
target_compile_definitions(formula PRIVATE
  MATH_FONT_DIR="${microtex_SOURCE_DIR}/res/lm-math"
  MATH_FONT_INSTALL_DIR="${CMAKE_INSTALL_FULL_DATADIR}/ttymd/fonts")

add_library(diagram src/diagram.cpp src/flowchart.cpp src/flowchart_picture.cpp)
target_link_libraries(diagram PUBLIC render PRIVATE child images ftxui::screen PkgConfig::CAIRO_LIBS)

add_executable(mdshow src/main.cpp)
target_link_libraries(mdshow terminal images formula markdown)

add_executable(ttymd src/preview_main.cpp)
target_compile_definitions(ttymd PRIVATE TTYMD_VERSION="${PROJECT_VERSION}")
target_link_libraries(ttymd markdown terminal images viewer formula diagram ftxui::component ftxui::dom ftxui::screen)

add_executable(mdscroll src/scroll_main.cpp)
target_link_libraries(mdscroll terminal images viewer ftxui::component)

enable_testing()
add_executable(test_render tests/test_render.cpp)
target_link_libraries(test_render render)
add_test(NAME render COMMAND test_render)

add_executable(test_viewer tests/test_viewer.cpp)
target_link_libraries(test_viewer viewer)
add_test(NAME viewer COMMAND test_viewer)

add_executable(test_formula tests/test_formula.cpp)
target_link_libraries(test_formula formula)
add_test(NAME formula COMMAND test_formula)

add_executable(test_markdown tests/test_markdown.cpp)
target_link_libraries(test_markdown markdown ftxui::screen)
add_test(NAME markdown COMMAND test_markdown)

add_executable(test_highlight tests/test_highlight.cpp)
target_link_libraries(test_highlight markdown)
add_test(NAME highlight COMMAND test_highlight)
set_tests_properties(highlight PROPERTIES TIMEOUT 30)

add_executable(test_math_layout tests/test_math_layout.cpp)
target_link_libraries(test_math_layout markdown ftxui::screen)
add_test(NAME math_layout COMMAND test_math_layout)
set_tests_properties(math_layout PROPERTIES TIMEOUT 20)
set_tests_properties(markdown PROPERTIES TIMEOUT 30)

find_program(NVIM nvim)
if(NVIM)
  add_test(NAME plugin COMMAND ${NVIM} -u NONE -i NONE -l ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_plugin.lua)
  set_tests_properties(plugin PROPERTIES TIMEOUT 30)
endif()

find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
  add_test(NAME app COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_app.py
    $<TARGET_FILE:ttymd> ${CMAKE_CURRENT_SOURCE_DIR}/sample/images)
  set_tests_properties(app PROPERTIES TIMEOUT 60)
endif()

add_executable(test_images tests/test_images.cpp)
target_link_libraries(test_images images)
target_compile_definitions(test_images PRIVATE SAMPLE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/sample/images")
add_test(NAME images COMMAND test_images)

add_executable(test_flowchart tests/test_flowchart.cpp)
target_link_libraries(test_flowchart diagram ftxui::screen)
add_test(NAME flowchart COMMAND test_flowchart)
set_tests_properties(flowchart PROPERTIES TIMEOUT 60)

add_executable(test_flowchart_picture tests/test_flowchart_picture.cpp)
target_link_libraries(test_flowchart_picture diagram)
add_test(NAME flowchart_picture COMMAND test_flowchart_picture)
set_tests_properties(flowchart_picture PROPERTIES TIMEOUT 60)

add_executable(test_diagram tests/test_diagram.cpp)
target_link_libraries(test_diagram diagram)
target_compile_definitions(test_diagram PRIVATE SAMPLE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/sample/images")
add_test(NAME diagram COMMAND test_diagram)

# The font path is fixed at configure time, so choose the prefix then:
#   cmake -S . -B build -DCMAKE_INSTALL_PREFIX=$HOME/.local && cmake --build build && cmake --install build
install(TARGETS ttymd RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES ${microtex_SOURCE_DIR}/res/lm-math/latinmodern-math.clm2
              ${microtex_SOURCE_DIR}/res/lm-math/latinmodern-math.otf
              ${microtex_SOURCE_DIR}/res/lm-math/README
        DESTINATION ${CMAKE_INSTALL_DATADIR}/ttymd/fonts)
install(DIRECTORY plugin ftplugin DESTINATION ${CMAKE_INSTALL_DATADIR}/nvim/site)

# A .deb for Ubuntu 24.04 and its kin: configure with -DCMAKE_INSTALL_PREFIX=/usr, then `cpack -G DEB`.
set(CPACK_PACKAGE_NAME ttymd)
set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Markdown, images, math and diagrams in the terminal")
set(CPACK_PACKAGE_CONTACT "rohanakode490 <rohanakode490@users.noreply.github.com>")
set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/rohanakode490/ttymd")
set(CPACK_DEBIAN_PACKAGE_SECTION utils)
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
set(CPACK_DEBIAN_PACKAGE_SUGGESTS "neovim")
include(CPack)
