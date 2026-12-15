cmake_minimum_required(VERSION 3.28)
project(mdpreview C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# MD4C would otherwise switch every library in the project to shared.
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)

include(FetchContent)
FetchContent_Declare(stb
  GIT_REPOSITORY https://github.com/nothings/stb
  GIT_TAG 21866938dc8288aec83f31bb02e655a0d3847cd7)
FetchContent_Declare(ftxui
  GIT_REPOSITORY https://github.com/ArthurSonzogni/FTXUI
  GIT_TAG f921fad208912747c17d129a8ef75ec7624b6eec)  # v7.0.3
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
FetchContent_MakeAvailable(stb ftxui microtex md4c)

find_package(Fontconfig REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(CAIRO_LIBS REQUIRED IMPORTED_TARGET cairo pango pangocairo)

add_library(render src/render.cpp)
target_include_directories(render PUBLIC src)

add_library(terminal src/terminal.cpp)
target_link_libraries(terminal PUBLIC render)
target_include_directories(terminal SYSTEM PRIVATE ${stb_SOURCE_DIR})

# entity.c: MD4C's table of named HTML entities.
add_library(markdown src/markdown.cpp ${md4c_SOURCE_DIR}/src/entity.c)
target_include_directories(markdown PUBLIC src)
target_include_directories(markdown SYSTEM PRIVATE ${md4c_SOURCE_DIR}/src)
target_link_libraries(markdown PRIVATE md4c ftxui::screen)

add_library(viewer src/viewer.cpp)
target_link_libraries(viewer PUBLIC render ftxui::dom ftxui::screen)

add_library(formula src/formula.cpp ${microtex_SOURCE_DIR}/platform/cairo/graphic_cairo.cpp)
target_include_directories(formula PUBLIC src)
target_include_directories(formula SYSTEM PRIVATE
  ${microtex_SOURCE_DIR}/lib ${microtex_SOURCE_DIR}/platform/cairo)
target_link_libraries(formula PRIVATE microtex PkgConfig::CAIRO_LIBS Fontconfig::Fontconfig)
# shortcut: the math font is read from the build tree; embed or install it before a release.
target_compile_definitions(formula PRIVATE
  MATH_FONT_DIR="${microtex_SOURCE_DIR}/res/lm-math")

add_executable(mdshow src/main.cpp)
target_link_libraries(mdshow terminal formula)

add_executable(mdpreview src/preview_main.cpp)
target_link_libraries(mdpreview markdown terminal ftxui::component ftxui::dom ftxui::screen)

add_executable(mdscroll src/scroll_main.cpp)
target_link_libraries(mdscroll terminal viewer ftxui::component)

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
