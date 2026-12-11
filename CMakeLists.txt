cmake_minimum_required(VERSION 3.21)

project(Chess3D VERSION 0.1.0 DESCRIPTION "3D chess on an 8x8x8 cube (C++ / Qt6 / OpenGL 3.3)" LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)  # build/<dir>/compile_commands.json for clang-tidy and editors

option(CHESS3D_BUILD_APP "Build the Qt application (OFF: only the rules library and its tests, no Qt needed)" ON)
option(CHESS3D_WERROR "Treat compiler warnings as errors" OFF)
option(CHESS3D_SANITIZE "Build with AddressSanitizer (and UndefinedBehaviorSanitizer where the compiler has it)" OFF)
option(CHESS3D_CLANG_TIDY "Run clang-tidy (.clang-tidy) while compiling" OFF)

if(MSVC)
    add_compile_options(/W4 /permissive- /utf-8)
    if(CHESS3D_WERROR)
        add_compile_options(/WX)
    endif()
    if(CHESS3D_SANITIZE)
        add_compile_options(/fsanitize=address /Zi)
    endif()
else()
    add_compile_options(-Wall -Wextra -Wpedantic)
    if(CHESS3D_WERROR)
        add_compile_options(-Werror)
    endif()
    if(CHESS3D_SANITIZE)
        add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
        add_link_options(-fsanitize=address,undefined)
    endif()
endif()

if(CHESS3D_CLANG_TIDY)
    find_program(CLANG_TIDY_EXE NAMES clang-tidy REQUIRED)
    set(CMAKE_CXX_CLANG_TIDY "${CLANG_TIDY_EXE}")
endif()

# Rules and move generation: no Qt, testable on its own.
add_library(chess_logic STATIC src/board.cpp src/board.hpp)
target_include_directories(chess_logic PUBLIC src)
target_compile_features(chess_logic PUBLIC cxx_std_20)

if(CHESS3D_BUILD_APP)
    # Qt6 install with OpenGL and OpenGLWidgets. Override with -DQT_ROOT_PATH=... or the QT_ROOT_PATH env var.
    set(QT_ROOT_PATH "${CMAKE_CURRENT_SOURCE_DIR}/.tools/Qt/6.8.3/msvc2022_64" CACHE PATH "Qt 6 installation prefix")
    list(APPEND CMAKE_PREFIX_PATH "${QT_ROOT_PATH}")

    find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets OpenGL OpenGLWidgets)
    qt_standard_project_setup()

    # qt_add_executable also produces the HTML page and loader for the WebAssembly build.
    qt_add_executable(chess3d
        src/main.cpp
        src/main_window.cpp
        src/main_window.hpp
        src/chess_view.cpp
        src/chess_view.hpp
        src/move_text.cpp
        src/move_text.hpp
        src/ui_text.cpp
        src/ui_text.hpp
        src/piece_art.cpp
        src/piece_art.hpp
        src/piece_art_data.hpp)
    target_link_libraries(chess3d PRIVATE
        chess_logic
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        Qt6::OpenGL
        Qt6::OpenGLWidgets)
    if(CMAKE_SYSTEM_NAME STREQUAL "Emscripten")
        # Qt's RHI needs a WebGL 2 context; refuse WebGL 1 instead of failing later.
        target_link_options(chess3d PRIVATE "-sMIN_WEBGL_VERSION=2")
    endif()
endif()

# The rules tests are desktop-only; the browser build ships just the game.
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Emscripten")
    enable_testing()
    add_executable(board_tests tests/board_tests.cpp)
    target_link_libraries(board_tests PRIVATE chess_logic)
    add_test(NAME board_tests COMMAND board_tests)
endif()
