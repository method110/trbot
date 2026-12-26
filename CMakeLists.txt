cmake_minimum_required(VERSION 3.29)
project(TRBot LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)

if(NOT DEFINED ENV{GEODE_SDK})
    message(FATAL_ERROR "Use build.ps1 or set GEODE_SDK to Geode 6.1.0.")
endif()
include(FetchContent)
if(WIN32 AND NOT CMAKE_CROSSCOMPILING AND NOT GEODE_BINDINGS_REPO_PATH
   AND NOT DEFINED ENV{GEODE_BINDINGS_REPO_PATH})
    FetchContent_Declare(trbot_bindings
        URL https://codeload.github.com/geode-sdk/bindings/tar.gz/c6ebc0888048bebfb55dabb91b9676604317208e
        URL_HASH SHA256=f0df936bb44c458e1150942dc5925da0d80efc21a57a0b56d29e92d2d5713aa6
        SOURCE_SUBDIR bindings)
    FetchContent_MakeAvailable(trbot_bindings)
    set(GEODE_BINDINGS_REPO_PATH "${trbot_bindings_SOURCE_DIR}")
endif()
add_subdirectory("$ENV{GEODE_SDK}" "${CMAKE_BINARY_DIR}/geode")

FetchContent_Declare(imgui
    URL https://codeload.github.com/ocornut/imgui/tar.gz/refs/tags/v1.92.8
    URL_HASH SHA256=fecb33d33930e12ff53a34064e9d3a06c8f7c3e04408f14cd36c80e3faac863b)
FetchContent_Declare(imgui_cocos
    URL https://codeload.github.com/matcool/gd-imgui-cocos/tar.gz/934958c68b1f050a8976d893584fa71368c1df1f
    URL_HASH SHA256=0499018b5d208eeeba88d084b702ab06dad73c8b64cfcd7854cadcf841d78d8a)
set(HAS_IMGUI ON CACHE BOOL "Use the pinned ImGui sources")
FetchContent_MakeAvailable(imgui imgui_cocos)

set(TRBOT_UI
    src/ui/recorder.cpp src/ui/record.cpp src/ui/library.cpp src/ui/dialogs.cpp
    src/ui/editor.cpp src/ui/edit_modes.cpp src/ui/cps.cpp src/ui/timeline.cpp src/ui/visuals.cpp src/ui/keybinds.cpp
    src/ui/render_page.cpp src/ui/render_options.cpp src/ui/settings.cpp src/ui/overlays.cpp)
set(TRBOT_MACROS src/macros/macro.cpp src/macros/library.cpp)
set(TRBOT_VIDEO src/render/encoder.cpp src/render/dependencies.cpp)
set(TRBOT_IMGUI
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp)
add_library(TRBot SHARED
    src/game/play_layer.cpp src/game/menu.cpp src/game/render.cpp
    src/visuals/trajectory_native.cpp
    src/render/capture.cpp
    ${TRBOT_MACROS} ${TRBOT_UI} ${TRBOT_VIDEO} ${TRBOT_IMGUI})
target_include_directories(TRBot PRIVATE ${imgui_SOURCE_DIR})
target_link_libraries(TRBot PRIVATE imgui-cocos ole32 uuid)
setup_geode_mod(TRBot DONT_INSTALL LINK_TYPE PRIVATE)

if(WIN32 AND NOT CMAKE_CROSSCOMPILING)
    enable_testing()
    add_library(trbot_test_core STATIC EXCLUDE_FROM_ALL ${TRBOT_MACROS})
    target_link_libraries(trbot_test_core PUBLIC ole32 uuid)
    add_custom_target(trbot_tests)
    foreach(test IN ITEMS macro slc studio import_ui render cps trajectory)
        set(target trbot_${test}_test)
        add_executable(${target} EXCLUDE_FROM_ALL tests/${test}_test.cpp)
        target_link_libraries(${target} PRIVATE trbot_test_core)
        add_dependencies(trbot_tests ${target})
        add_test(NAME ${target} COMMAND ${target})
    endforeach()
    target_sources(trbot_import_ui_test PRIVATE ${TRBOT_UI} ${TRBOT_IMGUI})
    target_include_directories(trbot_import_ui_test PRIVATE ${imgui_SOURCE_DIR})
    target_compile_definitions(trbot_import_ui_test PRIVATE IMGUI_ENABLE_TEST_ENGINE _CRT_SECURE_NO_WARNINGS)
    target_sources(trbot_render_test PRIVATE ${TRBOT_VIDEO})
endif()
