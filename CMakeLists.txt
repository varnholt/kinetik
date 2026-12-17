cmake_minimum_required(VERSION 3.25)
project(pixelpuppet LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

option(PIXELPUPPET_BUILD_TESTS "Build the unit tests" ON)
option(PIXELPUPPET_BUILD_EDITOR "Build the editor (needs OpenGL)" ON)

include(FetchContent)
set(FETCHCONTENT_QUIET ON)

FetchContent_Declare(tinyik
   GIT_REPOSITORY https://github.com/varnholt/tinyik.git
   GIT_TAG main
   GIT_SHALLOW TRUE)
FetchContent_Declare(nlohmann_json
   URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz)
FetchContent_Declare(glfw
   GIT_REPOSITORY https://github.com/glfw/glfw.git
   GIT_TAG 3.4
   GIT_SHALLOW TRUE)
FetchContent_Declare(imgui
   GIT_REPOSITORY https://github.com/ocornut/imgui.git
   GIT_TAG v1.91.9b-docking
   GIT_SHALLOW TRUE)
FetchContent_Declare(stb
   GIT_REPOSITORY https://github.com/nothings/stb.git
   GIT_TAG master
   GIT_SHALLOW TRUE)
FetchContent_Declare(gifh
   GIT_REPOSITORY https://github.com/charlietangora/gif-h.git
   GIT_TAG master
   GIT_SHALLOW TRUE)

set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
set(JSON_BuildTests OFF CACHE BOOL "" FORCE)

FetchContent_MakeAvailable(nlohmann_json tinyik stb gifh)

# Core: rig, animation, IK, rendering, pixel conversion and exporters. No UI, so tests and
# command line tools can use it.
add_library(puppet_core STATIC
   src/core/affine.h
   src/core/image.h
   src/core/image.cpp
   src/core/rig.h
   src/core/rig.cpp
   src/core/animation.h
   src/core/animation.cpp
   src/core/pose.h
   src/core/pose.cpp
   src/core/rasterizer.h
   src/core/rasterizer.cpp
   src/core/project.h
   src/core/project.cpp
   src/core/cycle_tools.h
   src/core/cycle_tools.cpp
   src/io/spine_json.h
   src/io/spine_json.cpp
   src/io/project_settings.h
   src/io/project_settings.cpp
   src/pixel/palette.h
   src/pixel/palette.cpp
   src/pixel/shrinker.h
   src/pixel/shrinker.cpp
   src/pixel/frame_renderer.h
   src/pixel/frame_renderer.cpp
   src/exporters/frame_strip.h
   src/exporters/frame_strip.cpp
   src/exporters/engine_spriteset.h
   src/exporters/engine_spriteset.cpp
   src/exporters/aseprite_sheet.h
   src/exporters/aseprite_sheet.cpp
   src/exporters/gif_export.h
   src/exporters/gif_export.cpp
   src/exporters/export_all.h
   src/exporters/export_all.cpp
   src/exporters/stb_impl.cpp
)
target_include_directories(puppet_core PUBLIC
   src
   ${tinyik_SOURCE_DIR}/include
   ${stb_SOURCE_DIR}
   ${gifh_SOURCE_DIR})
target_link_libraries(puppet_core PUBLIC nlohmann_json::nlohmann_json)
if(MSVC)
   target_compile_options(puppet_core PUBLIC /W4 /permissive- /utf-8 /wd4100)
   target_compile_definitions(puppet_core PUBLIC _CRT_SECURE_NO_WARNINGS NOMINMAX)
else()
   target_compile_options(puppet_core PUBLIC -Wall -Wextra)
endif()

if(PIXELPUPPET_BUILD_EDITOR)
FetchContent_MakeAvailable(glfw imgui)
find_package(OpenGL REQUIRED)

add_library(imgui_lib STATIC
   ${imgui_SOURCE_DIR}/imgui.cpp
   ${imgui_SOURCE_DIR}/imgui_draw.cpp
   ${imgui_SOURCE_DIR}/imgui_tables.cpp
   ${imgui_SOURCE_DIR}/imgui_widgets.cpp
   ${imgui_SOURCE_DIR}/imgui_demo.cpp
   ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
   ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp)
target_include_directories(imgui_lib PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
target_link_libraries(imgui_lib PUBLIC glfw OpenGL::GL)

add_executable(pixelpuppet WIN32
   src/main.cpp
   src/editor/editor.h
   src/editor/editor.cpp
   src/editor/editor_state.h
   src/editor/history.h
   src/editor/history.cpp
   src/editor/texture.h
   src/editor/texture.cpp
   src/editor/viewport_panel.h
   src/editor/viewport_panel.cpp
   src/editor/timeline_panel.h
   src/editor/timeline_panel.cpp
   src/editor/pixel_panel.h
   src/editor/pixel_panel.cpp
   src/editor/inspector_panel.h
   src/editor/inspector_panel.cpp
   src/editor/pose_library_panel.h
   src/editor/export_panel.h
   src/editor/command_palette.h
   src/editor/command_palette.cpp
   src/editor/reference_sheet.h
   src/editor/reference_sheet.cpp
)
target_link_libraries(pixelpuppet PRIVATE puppet_core imgui_lib)
if(MSVC)
   set_target_properties(pixelpuppet PROPERTIES LINK_FLAGS "/ENTRY:mainCRTStartup")
endif()
endif()

# Command line exporter: renders and exports a project without opening a window.
add_executable(pixelpuppet_cli src/cli.cpp)
target_link_libraries(pixelpuppet_cli PRIVATE puppet_core)

if(PIXELPUPPET_BUILD_TESTS)
   enable_testing()
   add_executable(puppet_tests tests/test_main.cpp)
   target_link_libraries(puppet_tests PRIVATE puppet_core)
   add_test(NAME puppet_tests COMMAND puppet_tests)
endif()
