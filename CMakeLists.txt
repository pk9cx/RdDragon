cmake_minimum_required(VERSION 3.22)
project(RdDragon VERSION 1.0 LANGUAGES C CXX)

if(NOT ANDROID OR NOT ANDROID_ABI STREQUAL "x86_64")
    message(FATAL_ERROR "Use the Android NDK with ANDROID_ABI=x86_64.")
endif()

add_library(RdDragon SHARED
    src/mod.cpp
    src/index.cpp
    src/import.cpp
    src/material.cpp
    src/rd26.cpp
    src/menu.cpp
    src/supervisor.cpp
    src/panel.cpp
    src/view.cpp
    src/gl.cpp
    src/portal.cpp
    src/restart.cpp
    third_party/yyjson/yyjson.c
    third_party/imgui/imgui.cpp
    third_party/imgui/imgui_draw.cpp
    third_party/imgui/imgui_widgets.cpp
    third_party/imgui/imgui_tables.cpp
)
target_compile_features(RdDragon PRIVATE cxx_std_17)
target_include_directories(RdDragon PRIVATE third_party/yyjson third_party/imgui "${CMAKE_CURRENT_BINARY_DIR}")
target_compile_definitions(RdDragon PRIVATE
    RDDRAGON_VERSION="${PROJECT_VERSION}"
    YYJSON_DISABLE_UTILS=1 YYJSON_DISABLE_FAST_FP_CONV=1
    IMGUI_IMPL_OPENGL_ES3 IMGUI_DISABLE_DEBUG_TOOLS IMGUI_DISABLE_DEMO_WINDOWS
)
target_compile_options(RdDragon PRIVATE
    -fvisibility=hidden -ffunction-sections -fdata-sections
    "$<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions;-fno-rtti;-Wall;-Wextra;-Wpedantic>"
)
target_link_options(RdDragon PRIVATE
    "-Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/exports.map"
    -Wl,--gc-sections -Wl,--no-undefined -Wl,--strip-debug
)
target_link_libraries(RdDragon PRIVATE android log dl z EGL)
set_property(TARGET RdDragon APPEND PROPERTY LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/exports.map")

# Embed the small, single-channel icon in the library. No extra runtime assets.
set(icon "${CMAKE_CURRENT_SOURCE_DIR}/assets/dragon.mask")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${icon}")
file(READ "${icon}" bytes HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${bytes}")
configure_file(src/icon.hpp.in icon.hpp @ONLY)

install(TARGETS RdDragon LIBRARY DESTINATION mods)
install(FILES third_party/imgui/LICENSE.txt DESTINATION licenses RENAME ImGui.txt)
install(FILES third_party/yyjson/LICENSE DESTINATION licenses RENAME yyjson.txt)
