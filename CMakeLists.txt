cmake_minimum_required(VERSION 3.25)
project(
    kinetik
    VERSION 1.6.0
    LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

# A WebAssembly build (emcmake cmake) makes the editor a browser page drawn with WebGL 2, and runs
# the tests in Node.js (issue #99). Tracking people in videos needs ONNX Runtime, which has no
# browser build here; the AI agent server is a desktop program.
if(EMSCRIPTEN)
    set(KINETIK_IS_DESKTOP OFF)
else()
    set(KINETIK_IS_DESKTOP ON)
endif()

option(KINETIK_BUILD_TESTS "Build the unit tests" ON)
option(KINETIK_BUILD_EDITOR "Build the editor (needs OpenGL)" ON)
option(KINETIK_POSE_TRACKING
       "Motion from video: track people in videos (downloads ONNX Runtime and a pose model)"
       ${KINETIK_IS_DESKTOP})
option(KINETIK_SPINE_RUNTIME_CHECK
       "Check the Spine exports of the examples in the official Spine runtimes (tests only)" OFF)

include(FetchContent)
set(FETCHCONTENT_QUIET ON)

if(EMSCRIPTEN)
    # Rendering and smoothing run on threads (Web Workers); Lua script errors and broken project
    # files unwind as exceptions. Long frame renders need more than the default heap and stack.
    add_compile_options(-pthread -fwasm-exceptions)
    add_link_options(-pthread -fwasm-exceptions -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=8MB)
endif()

FetchContent_Declare(
    tinyik
    GIT_REPOSITORY https://github.com/varnholt/tinyik.git
    GIT_TAG main
    GIT_SHALLOW TRUE)
FetchContent_Declare(nlohmann_json
                     URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz)
FetchContent_Declare(
    glfw
    GIT_REPOSITORY https://github.com/glfw/glfw.git
    GIT_TAG 3.4
    GIT_SHALLOW TRUE)
FetchContent_Declare(
    imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG v1.92.9b-docking
    GIT_SHALLOW TRUE)
FetchContent_Declare(
    stb
    GIT_REPOSITORY https://github.com/nothings/stb.git
    GIT_TAG master
    GIT_SHALLOW TRUE)
FetchContent_Declare(
    gifh
    GIT_REPOSITORY https://github.com/charlietangora/gif-h.git
    GIT_TAG master
    GIT_SHALLOW TRUE)
# Reading and playing the sounds of events (public domain or MIT-0), one header; OGG files go
# through stb_vorbis of stb.
FetchContent_Declare(
    miniaudio
    URL https://raw.githubusercontent.com/mackron/miniaudio/0.11.26/miniaudio.h
    URL_HASH SHA256=6b376c7fbb1352ba1e0e432ab66069b335ea9405e45cb6c30b97ef0f3c9c3e0e
    DOWNLOAD_NO_EXTRACT TRUE)

# Editor fonts: Inter (SIL OFL 1.1) for text, Font Awesome 6 Free Solid (SIL OFL 1.1) for icons,
# IconFontCppHeaders (zlib) for the icon code point names. The font files are embedded into the
# editor, so it runs without them when copied elsewhere. The icon font, its names and the dialog
# header below are kept in the repository (external/), so a build does not depend on their hosts.
FetchContent_Declare(
    inter_font
    URL https://github.com/rsms/inter/releases/download/v4.1/Inter-4.1.zip
    URL_HASH SHA256=9883fdd4a49d4fb66bd8177ba6625ef9a64aa45899767dde3d36aa425756b11e)
set(ICON_FONT_DIR ${CMAKE_SOURCE_DIR}/external/font-awesome)
set(ICON_FONT_HEADERS_DIR ${CMAKE_SOURCE_DIR}/external/icon-font-cpp-headers)
# Native open and save dialogs on macOS and Linux (WTFPL), one header
set(PORTABLE_FILE_DIALOGS_DIR ${CMAKE_SOURCE_DIR}/external/portable-file-dialogs)

set(GLFW_BUILD_DOCS
    OFF
    CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS
    OFF
    CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES
    OFF
    CACHE BOOL "" FORCE)
set(GLFW_INSTALL
    OFF
    CACHE BOOL "" FORCE)
set(JSON_BuildTests
    OFF
    CACHE BOOL "" FORCE)

FetchContent_MakeAvailable(nlohmann_json tinyik stb gifh miniaudio)

# On Windows, programs get their arguments and turn file paths into text in the system's code page,
# which has no letters of other scripts. This runs a program in UTF-8 instead, so files named in any
# script open.
function(use_utf8_code_page target)
    if(MSVC)
        target_sources(${target} PRIVATE ${CMAKE_SOURCE_DIR}/resources/utf8.manifest)
    endif()
endfunction()

# Turns a data file (font, icon, page) into a generated source file holding its bytes and adds it to
# `target` (see cmake/embed_file.cmake).
function(embed_file target input symbol)
    set(output ${CMAKE_BINARY_DIR}/embedded/${symbol}.cpp)
    add_custom_command(
        OUTPUT ${output}
        COMMAND ${CMAKE_COMMAND} -DINPUT=${input} -DOUTPUT=${output} -DSYMBOL=${symbol} -P
                ${CMAKE_SOURCE_DIR}/cmake/embed_file.cmake
        DEPENDS ${input} ${CMAKE_SOURCE_DIR}/cmake/embed_file.cmake
        COMMENT "Embedding ${symbol}")
    target_sources(${target} PRIVATE ${output})
endfunction()

# Core: rig, animation, IK, rendering, pixel conversion and exporters. No UI, so tests and command
# line tools can use it.
add_library(
    kinetik_core STATIC
    src/core/affine.h
    src/core/animation.cpp
    src/core/animation.h
    src/core/animation_mixer.cpp
    src/core/animation_mixer.h
    src/core/background_job.h
    src/core/bone_transform.cpp
    src/core/bone_transform.h
    src/core/clipping.cpp
    src/core/clipping.h
    src/core/curves.cpp
    src/core/curves.h
    src/core/cycle_tools.cpp
    src/core/cycle_tools.h
    src/core/frame_metadata.cpp
    src/core/frame_metadata.h
    src/core/hitboxes.cpp
    src/core/hitboxes.h
    src/core/image.cpp
    src/core/image.h
    src/core/key_edits.cpp
    src/core/key_edits.h
    src/core/layer_import.cpp
    src/core/layer_import.h
    src/core/layered_image.h
    src/core/masks.cpp
    src/core/masks.h
    src/core/mesh.cpp
    src/core/mesh.h
    src/core/mesh_binding.cpp
    src/core/mesh_binding.h
    src/core/mesh_edits.cpp
    src/core/mesh_edits.h
    src/core/mesh_generation.cpp
    src/core/mesh_generation.h
    src/core/mesh_weights.cpp
    src/core/mesh_weights.h
    src/core/motion_path.cpp
    src/core/motion_path.h
    src/core/parallel.cpp
    src/core/parallel.h
    src/core/path_attachments.cpp
    src/core/path_attachments.h
    src/core/path_constraint.cpp
    src/core/path_constraint.h
    src/core/path_edits.cpp
    src/core/path_edits.h
    src/core/paths.cpp
    src/core/paths.h
    src/core/physics.cpp
    src/core/physics.h
    src/core/placed_outline.h
    src/core/pose.cpp
    src/core/pose.h
    src/core/project.cpp
    src/core/project.h
    src/core/rasterizer.cpp
    src/core/rasterizer.h
    src/core/retarget.cpp
    src/core/retarget.h
    src/core/rig.cpp
    src/core/rig.h
    src/core/rig_building.cpp
    src/core/rig_building.h
    src/core/sequence.cpp
    src/core/sequence.h
    src/core/sequence_building.cpp
    src/core/sequence_building.h
    src/core/skins.cpp
    src/core/skins.h
    src/core/slider.cpp
    src/core/slider.h
    src/core/slider_edits.cpp
    src/core/slider_edits.h
    src/core/slot_edits.cpp
    src/core/slot_edits.h
    src/core/slot_values.cpp
    src/core/slot_values.h
    src/core/smooth_frames.cpp
    src/core/smooth_frames.h
    src/core/sound.cpp
    src/core/sound.h
    src/core/stale_frames.cpp
    src/core/stale_frames.h
    src/core/sway.cpp
    src/core/sway.h
    src/core/thread_count.cpp
    src/core/thread_count.h
    src/core/transform_constraint.cpp
    src/core/transform_constraint.h
    src/core/transform_constraint_edits.cpp
    src/core/transform_constraint_edits.h
    src/exporters/animated_png.cpp
    src/exporters/animated_png.h
    src/exporters/animation_exporters.cpp
    src/exporters/animation_exporters.h
    src/exporters/aseprite_sheet.cpp
    src/exporters/aseprite_sheet.h
    src/exporters/engine_spriteset.cpp
    src/exporters/engine_spriteset.h
    src/exporters/export_all.cpp
    src/exporters/export_all.h
    src/exporters/exporter.cpp
    src/exporters/exporter.h
    src/exporters/exporter_registry.cpp
    src/exporters/exporter_registry.h
    src/exporters/frame_metadata_json.cpp
    src/exporters/frame_metadata_json.h
    src/exporters/frame_strip.cpp
    src/exporters/frame_strip.h
    src/exporters/gif_export.cpp
    src/exporters/gif_export.h
    src/exporters/sheet_exporters.cpp
    src/exporters/sheet_exporters.h
    src/exporters/smooth_exporters.cpp
    src/exporters/smooth_exporters.h
    src/exporters/spine_runtime_exporter.cpp
    src/exporters/spine_runtime_exporter.h
    src/exporters/stb_impl.cpp
    src/exporters/texture_atlas.cpp
    src/exporters/texture_atlas.h
    src/exporters/video_export.cpp
    src/exporters/video_export.h
    src/exporters/web_page_data.cpp
    src/exporters/web_page_data.h
    src/exporters/web_page_exporter.cpp
    src/exporters/web_page_exporter.h
    src/io/aseprite_reader.cpp
    src/io/aseprite_reader.h
    src/io/byte_reader.h
    src/io/crc32.cpp
    src/io/crc32.h
    src/io/examples.cpp
    src/io/examples.h
    src/io/executable_folder.cpp
    src/io/executable_folder.h
    src/io/file_bytes.cpp
    src/io/file_bytes.h
    src/io/file_kinds.cpp
    src/io/file_kinds.h
    src/io/json_fields.h
    src/io/json_member.h
    src/io/layer_stack.cpp
    src/io/layer_stack.h
    src/io/layered_file.cpp
    src/io/layered_file.h
    src/io/mix_setup_json.cpp
    src/io/mix_setup_json.h
    src/io/program_pipe.cpp
    src/io/program_pipe.h
    src/io/project_settings.cpp
    src/io/project_settings.h
    src/io/psd_reader.cpp
    src/io/psd_reader.h
    src/io/sound_file.cpp
    src/io/sound_file.h
    src/io/spine_43.cpp
    src/io/spine_43.h
    src/io/spine_binary.cpp
    src/io/spine_binary.h
    src/io/spine_json.cpp
    src/io/spine_json.h
    src/io/spine_mesh_json.cpp
    src/io/spine_mesh_json.h
    src/io/spine_paths.cpp
    src/io/spine_paths.h
    src/io/spine_skeleton_file.cpp
    src/io/spine_skeleton_file.h
    src/io/spine_sliders.cpp
    src/io/spine_transform_constraints.cpp
    src/io/spine_transform_constraints.h
    src/io/utf8_path.h
    src/io/zip_archive.cpp
    src/io/zip_archive.h
    src/pixel/frame_renderer.cpp
    src/pixel/frame_renderer.h
    src/pixel/palette.cpp
    src/pixel/palette.h
    src/pixel/shrinker.cpp
    src/pixel/shrinker.h)
embed_file(kinetik_core ${CMAKE_SOURCE_DIR}/resources/web_player.html webPlayerPage)
target_include_directories(kinetik_core PUBLIC src ${tinyik_SOURCE_DIR}/include ${stb_SOURCE_DIR}
                                               ${gifh_SOURCE_DIR})
target_include_directories(kinetik_core SYSTEM PRIVATE ${miniaudio_SOURCE_DIR})
target_link_libraries(kinetik_core PUBLIC nlohmann_json::nlohmann_json)
# the version shown in the editor comes from project(VERSION) above, so a release changes one line
target_compile_definitions(kinetik_core PUBLIC KINETIK_VERSION="${PROJECT_VERSION}")
if(MSVC)
    target_compile_options(kinetik_core PUBLIC /W4 /permissive- /utf-8 /wd4100)
    target_compile_definitions(kinetik_core PUBLIC _CRT_SECURE_NO_WARNINGS NOMINMAX)
else()
    target_compile_options(kinetik_core PUBLIC -Wall -Wextra)
endif()

# Live link: sends the character to running games (link/PROTOCOL.md).
add_library(
    kinetik_link STATIC
    src/link/link_protocol.cpp
    src/link/link_protocol.h
    src/link/link_snapshot.cpp
    src/link/link_snapshot.h
    src/link/live_link_server.cpp
    src/link/live_link_server.h
    src/link/tcp_socket.cpp
    src/link/tcp_socket.h)
target_link_libraries(kinetik_link PUBLIC kinetik_core)
if(WIN32)
    target_link_libraries(kinetik_link PUBLIC ws2_32)
endif()

# Plugins: Lua scripts and compiled add-ons that bring export formats, importers, panels and
# commands from outside (see plugins/README.md).
include(cmake/lua.cmake)
add_library(
    kinetik_plugins STATIC
    src/plugins/native_plugin.cpp
    src/plugins/native_plugin.h
    src/plugins/plugin.cpp
    src/plugins/plugin.h
    src/plugins/plugin_api.h
    src/plugins/plugin_edits.cpp
    src/plugins/plugin_edits.h
    src/plugins/plugin_exporter.cpp
    src/plugins/plugin_exporter.h
    src/plugins/plugin_manager.cpp
    src/plugins/plugin_manager.h
    src/plugins/script_plugin.cpp
    src/plugins/script_plugin.h)
target_link_libraries(
    kinetik_plugins
    PUBLIC kinetik_core
    PRIVATE lua_lib ${CMAKE_DL_LIBS})

# Motion from video: turning a filmed person into keys. Retargeting and key reduction always build;
# reading videos and tracking poses depend on the system and on KINETIK_POSE_TRACKING.
if(KINETIK_POSE_TRACKING)
    include(cmake/pose_tracking.cmake)
endif()
add_library(
    kinetik_motion STATIC
    src/motion/auto_rig.cpp
    src/motion/auto_rig.h
    src/motion/body_mapping.cpp
    src/motion/body_mapping.h
    src/motion/body_measures.cpp
    src/motion/body_measures.h
    src/motion/body_track.cpp
    src/motion/body_track.h
    src/motion/camera.h
    src/motion/camera_pan.cpp
    src/motion/camera_pan.h
    src/motion/figure_outline.cpp
    src/motion/figure_outline.h
    src/motion/hand_crop.cpp
    src/motion/hand_crop.h
    src/motion/key_reduction.cpp
    src/motion/key_reduction.h
    src/motion/live_follow.cpp
    src/motion/live_follow.h
    src/motion/live_tracking.cpp
    src/motion/live_tracking.h
    src/motion/motion_bake.cpp
    src/motion/motion_bake.h
    src/motion/motion_retarget.cpp
    src/motion/motion_retarget.h
    src/motion/motion_smoothing.cpp
    src/motion/motion_smoothing.h
    src/motion/motion_tracking.cpp
    src/motion/motion_tracking.h
    src/motion/performance_take.cpp
    src/motion/performance_take.h
    src/motion/pose_detector.h
    src/motion/tracking_job.cpp
    src/motion/tracking_job.h
    src/motion/video_reader.cpp
    src/motion/video_reader.h
    src/motion/video_reader_ffmpeg.cpp)
target_link_libraries(kinetik_motion PUBLIC kinetik_core)
if(WIN32)
    target_sources(
        kinetik_motion PRIVATE src/motion/media_foundation.cpp src/motion/media_foundation.h
                               src/motion/video_reader_media_foundation.cpp)
    target_link_libraries(kinetik_motion PRIVATE mfplat mfreadwrite mfuuid ole32)
elseif(APPLE)
    # Reading videos and the camera are Objective-C++ (.mm); GLFW uses Objective-C (.m).
    enable_language(OBJC OBJCXX)
    set_property(TARGET kinetik_motion PROPERTY OBJCXX_STANDARD 23)
    target_compile_options(kinetik_motion PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
    target_sources(kinetik_motion PRIVATE src/motion/video_reader_avfoundation.mm)
    target_link_libraries(kinetik_motion PRIVATE "-framework AVFoundation" "-framework Foundation"
                                                 "-framework CoreMedia" "-framework CoreVideo")
else()
    target_sources(kinetik_motion PRIVATE src/motion/video_reader_no_system.cpp)
endif()
# The live camera: one module per system, built with pose tracking only.
if(KINETIK_POSE_TRACKING AND WIN32)
    target_sources(kinetik_motion PRIVATE src/motion/camera_media_foundation.cpp)
    target_link_libraries(kinetik_motion PRIVATE mf)
elseif(KINETIK_POSE_TRACKING AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_sources(kinetik_motion PRIVATE src/motion/camera_v4l2.cpp)
elseif(KINETIK_POSE_TRACKING AND APPLE)
    target_sources(kinetik_motion PRIVATE src/motion/camera_avfoundation.mm)
    target_link_options(
        kinetik_motion INTERFACE
        "LINKER:-sectcreate,__TEXT,__info_plist,${CMAKE_CURRENT_SOURCE_DIR}/resources/camera.plist")
else()
    target_sources(kinetik_motion PRIVATE src/motion/camera_unavailable.cpp)
endif()
if(KINETIK_POSE_TRACKING)
    target_sources(kinetik_motion PRIVATE src/motion/pose_detector_onnx.cpp)
    target_link_libraries(kinetik_motion PRIVATE onnxruntime)
    target_compile_definitions(
        kinetik_motion PRIVATE POSE_MODEL_FILE_NAME="${POSE_MODEL_FILE_NAME}"
                               HAND_MODEL_FILE_NAME="${HAND_MODEL_FILE_NAME}")
    target_compile_definitions(kinetik_motion PUBLIC KINETIK_HAS_POSE_TRACKING)
else()
    target_sources(kinetik_motion PRIVATE src/motion/pose_detector_unavailable.cpp)
endif()

if(KINETIK_BUILD_EDITOR)
    FetchContent_MakeAvailable(imgui inter_font)
    if(EMSCRIPTEN)
        # GLFW and WebGL 2 come with Emscripten.
        add_library(glfw INTERFACE)
        target_compile_options(glfw INTERFACE --use-port=contrib.glfw3)
        target_link_options(glfw INTERFACE --use-port=contrib.glfw3)
        add_library(OpenGL::GL INTERFACE IMPORTED)
        target_link_options(OpenGL::GL INTERFACE -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2)
    else()
        FetchContent_MakeAvailable(glfw)
        find_package(OpenGL REQUIRED)
    endif()

    add_library(
        imgui_lib STATIC
        ${imgui_SOURCE_DIR}/imgui.cpp
        ${imgui_SOURCE_DIR}/imgui_draw.cpp
        ${imgui_SOURCE_DIR}/imgui_tables.cpp
        ${imgui_SOURCE_DIR}/imgui_widgets.cpp
        ${imgui_SOURCE_DIR}/imgui_demo.cpp
        ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
        ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp)
    target_include_directories(imgui_lib PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
    target_link_libraries(imgui_lib PUBLIC glfw OpenGL::GL)
    if(EMSCRIPTEN)
        # ImGui would pick WebGL 1 for Emscripten by itself.
        target_compile_definitions(imgui_lib PUBLIC IMGUI_IMPL_OPENGL_ES3)
    endif()

    # The editor without its window, so the tests can check its commands and importers.
    add_library(
        kinetik_editor STATIC
        src/agent/agent_arguments.cpp
        src/agent/agent_arguments.h
        src/agent/agent_key_tools.cpp
        src/agent/agent_look_tools.cpp
        src/agent/agent_mask_tools.cpp
        src/agent/agent_motion_tools.cpp
        src/agent/agent_rig_tools.cpp
        src/agent/agent_slider_tools.cpp
        src/agent/agent_tools.cpp
        src/agent/agent_tools.h
        src/editor/act_out_panel.cpp
        src/editor/act_out_panel.h
        src/editor/animations_panel.cpp
        src/editor/animations_panel.h
        src/editor/appearance.cpp
        src/editor/appearance.h
        src/editor/appearance_controls.cpp
        src/editor/appearance_controls.h
        src/editor/auto_rig_commands.cpp
        src/editor/auto_rig_dialog.cpp
        src/editor/auto_rig_dialog.h
        src/editor/character_pane.cpp
        src/editor/character_pane.h
        src/editor/command_palette.cpp
        src/editor/command_palette.h
        src/editor/commands.cpp
        src/editor/commands.h
        src/editor/copy_animations_dialog.cpp
        src/editor/copy_animations_dialog.h
        src/editor/curve_panel.cpp
        src/editor/curve_panel.h
        src/editor/deform_overlay.cpp
        src/editor/deform_overlay.h
        src/editor/dock_layout.cpp
        src/editor/document.cpp
        src/editor/editor.cpp
        src/editor/editor.h
        src/editor/editor_commands.cpp
        src/editor/editor_plugins.cpp
        src/editor/editor_plugins.h
        src/editor/editor_state.h
        src/editor/event_popup.cpp
        src/editor/event_popup.h
        src/editor/example_gallery.cpp
        src/editor/example_gallery.h
        src/editor/export_dialog.cpp
        src/editor/export_dialog.h
        src/editor/export_task.cpp
        src/editor/export_task.h
        src/editor/fallback_letters.cpp
        src/editor/fallback_letters.h
        src/editor/file_dialog.cpp
        src/editor/file_dialog.h
        src/editor/filmstrip.cpp
        src/editor/filmstrip.h
        src/editor/frame_cache.cpp
        src/editor/guide_card.cpp
        src/editor/guide_card.h
        src/editor/guide_commands.cpp
        src/editor/guide_gallery.cpp
        src/editor/guide_gallery.h
        src/editor/guide_marks.cpp
        src/editor/guide_marks.h
        src/editor/guides.cpp
        src/editor/guides.h
        src/editor/help_pages.cpp
        src/editor/help_pages.h
        src/editor/history.cpp
        src/editor/history.h
        src/editor/hitbox_overlay.cpp
        src/editor/hitbox_overlay.h
        src/editor/ik_bend_button.cpp
        src/editor/ik_bend_button.h
        src/editor/import_commands.cpp
        src/editor/importers.cpp
        src/editor/importers.h
        src/editor/key_commands.cpp
        src/editor/live_camera_panel.cpp
        src/editor/live_camera_panel.h
        src/editor/live_link_panel.cpp
        src/editor/live_link_panel.h
        src/editor/main_menu.cpp
        src/editor/main_menu.h
        src/editor/main_toolbar.cpp
        src/editor/main_toolbar.h
        src/editor/mask_commands.cpp
        src/editor/mask_overlay.cpp
        src/editor/mask_overlay.h
        src/editor/mesh_commands.cpp
        src/editor/mesh_tools.cpp
        src/editor/mesh_tools.h
        src/editor/motion_from_video_dialog.cpp
        src/editor/motion_from_video_dialog.h
        src/editor/motion_path_overlay.cpp
        src/editor/motion_path_overlay.h
        src/editor/new_cycle_dialog.cpp
        src/editor/new_cycle_dialog.h
        src/editor/opengl.h
        src/editor/outline_overlay.cpp
        src/editor/outline_overlay.h
        src/editor/panel.h
        src/editor/path_commands.cpp
        src/editor/path_overlay.cpp
        src/editor/path_overlay.h
        src/editor/path_properties.cpp
        src/editor/path_properties.h
        src/editor/pixel_panel.cpp
        src/editor/pixel_panel.h
        src/editor/playback.cpp
        src/editor/plugins_panel.cpp
        src/editor/plugins_panel.h
        src/editor/pose_library_panel.cpp
        src/editor/pose_library_panel.h
        src/editor/preferences_dialog.cpp
        src/editor/preferences_dialog.h
        src/editor/preview_panel.cpp
        src/editor/preview_panel.h
        src/editor/properties_panel.cpp
        src/editor/properties_panel.h
        src/editor/reference_sheet.cpp
        src/editor/reference_sheet.h
        src/editor/rig_mode.cpp
        src/editor/rig_panel.cpp
        src/editor/rig_panel.h
        src/editor/rig_stage.cpp
        src/editor/rig_stage.h
        src/editor/scripted_mouse.cpp
        src/editor/scripted_mouse.h
        src/editor/scripted_panel.cpp
        src/editor/scripted_panel.h
        src/editor/sequence_commands.cpp
        src/editor/skins_panel.cpp
        src/editor/skins_panel.h
        src/editor/slider_commands.cpp
        src/editor/slider_properties.cpp
        src/editor/slider_properties.h
        src/editor/slot_commands.cpp
        src/editor/slot_properties.cpp
        src/editor/slot_properties.h
        src/editor/snapshot.cpp
        src/editor/snapshot.h
        src/editor/sound_commands.cpp
        src/editor/sound_controls.cpp
        src/editor/sound_controls.h
        src/editor/sound_output.h
        src/editor/start_screen.cpp
        src/editor/status_bar.cpp
        src/editor/status_log.cpp
        src/editor/status_log.h
        src/editor/sway_commands.cpp
        src/editor/sway_properties.cpp
        src/editor/sway_properties.h
        src/editor/system_theme.cpp
        src/editor/system_theme.h
        src/editor/texture.cpp
        src/editor/texture.h
        src/editor/theme.cpp
        src/editor/theme.h
        src/editor/timeline_panel.cpp
        src/editor/timeline_panel.h
        src/editor/transform_commands.cpp
        src/editor/transform_properties.cpp
        src/editor/transform_properties.h
        src/editor/unsaved_changes.cpp
        src/editor/user_settings.cpp
        src/editor/user_settings.h
        src/editor/viewport_panel.cpp
        src/editor/viewport_panel.h
        src/editor/widgets.cpp
        src/editor/widgets.h
        src/editor/window_icon.cpp
        src/editor/window_icon.h)
    embed_file(kinetik_editor ${inter_font_SOURCE_DIR}/extras/ttf/Inter-Regular.ttf
               interRegularFont)
    embed_file(kinetik_editor ${inter_font_SOURCE_DIR}/extras/ttf/Inter-SemiBold.ttf
               interSemiBoldFont)
    embed_file(kinetik_editor ${ICON_FONT_DIR}/fa-solid-900.ttf iconSolidFont)
    # Japanese letters for file names (src/editor/fallback_letters.cpp): inside the desktop program,
    # next to the browser page, which downloads them only when needed.
    set(JAPANESE_FONT ${CMAKE_SOURCE_DIR}/resources/fonts/NotoSansJP-Subset.otf)
    if(NOT EMSCRIPTEN)
        embed_file(kinetik_editor ${JAPANESE_FONT} japaneseFont)
    endif()
    embed_file(kinetik_editor ${CMAKE_SOURCE_DIR}/resources/icon.png appIcon)
    target_include_directories(kinetik_editor PUBLIC ${ICON_FONT_HEADERS_DIR})
    target_include_directories(kinetik_editor PRIVATE ${PORTABLE_FILE_DIALOGS_DIR})
    target_link_libraries(kinetik_editor PUBLIC kinetik_core kinetik_link kinetik_motion
                                                kinetik_plugins imgui_lib)
    # Sounds of events play on the desktop; a browser page stays silent.
    if(KINETIK_IS_DESKTOP)
        target_sources(kinetik_editor PRIVATE src/editor/sound_output_device.cpp)
        target_include_directories(kinetik_editor SYSTEM PRIVATE ${miniaudio_SOURCE_DIR})
        target_link_libraries(kinetik_editor PRIVATE ${CMAKE_DL_LIBS})
    else()
        target_sources(kinetik_editor PRIVATE src/editor/sound_output_unavailable.cpp)
    endif()
    if(KINETIK_IS_DESKTOP)
        # a build run from the source tree finds the examples there
        target_compile_definitions(kinetik_editor
                                   PRIVATE SOURCE_EXAMPLES_FOLDER="${CMAKE_SOURCE_DIR}/examples")
    endif()

    add_executable(kinetik WIN32 src/main.cpp)
    target_link_libraries(kinetik PRIVATE kinetik_editor)
    use_utf8_code_page(kinetik)
    if(KINETIK_POSE_TRACKING)
        add_pose_tracking_files(kinetik)
    endif()
    if(WIN32)
        target_sources(kinetik PRIVATE resources/icon.rc)
    endif()
    if(MSVC)
        set_target_properties(kinetik PROPERTIES LINK_FLAGS "/ENTRY:mainCRTStartup")
    endif()
    if(EMSCRIPTEN)
        # A page with a full-window canvas and the examples in its files. Threads run on workers
        # made while the page loads, so background renders start at once (see
        # src/core/thread_count.cpp for why the page's own thread draws alone). Files come and go
        # through the browser (src/editor/browser_files.cpp); the work and the settings are kept in
        # the browser's storage between visits (src/editor/browser_session.cpp,
        # web/browser_storage.js). The service worker makes the page cross-origin isolated, which
        # threads need, on hosts that cannot send the headers.
        set_target_properties(kinetik PROPERTIES SUFFIX ".html")
        target_sources(kinetik PRIVATE src/editor/browser_files.cpp src/editor/browser_files.h
                                       src/editor/browser_session.cpp src/editor/browser_session.h)
        target_link_options(
            kinetik
            PRIVATE
            --shell-file
            ${CMAKE_SOURCE_DIR}/web/shell.html
            --pre-js
            ${CMAKE_SOURCE_DIR}/web/browser_storage.js
            -lidbfs.js
            --preload-file
            ${CMAKE_SOURCE_DIR}/examples@/examples
            -sPTHREAD_POOL_SIZE=navigator.hardwareConcurrency+4
            -sEXPORTED_RUNTIME_METHODS=FS)
        set_property(
            TARGET kinetik
            APPEND
            PROPERTY LINK_DEPENDS ${CMAKE_SOURCE_DIR}/web/shell.html
                     ${CMAKE_SOURCE_DIR}/web/browser_storage.js)
        add_custom_command(
            TARGET kinetik
            POST_BUILD
            COMMAND
                ${CMAKE_COMMAND} -E copy_if_different ${CMAKE_SOURCE_DIR}/web/coi-serviceworker.js
                ${JAPANESE_FONT} $<TARGET_FILE_DIR:kinetik>)
    endif()
endif()

if(KINETIK_BUILD_EDITOR AND KINETIK_IS_DESKTOP)
    # MCP server: AI agents build and animate characters through a windowless editor
    # (docs/ai-agents.md).
    add_executable(
        kinetik_mcp
        src/agent/agent_session.cpp
        src/agent/agent_session.h
        src/agent/editor_link.cpp
        src/agent/editor_link.h
        src/agent/mcp_server.cpp
        src/agent/mcp_server.h
        src/mcp_main.cpp)
    target_link_libraries(kinetik_mcp PRIVATE kinetik_editor)
    use_utf8_code_page(kinetik_mcp)
    if(KINETIK_POSE_TRACKING)
        add_pose_tracking_files(kinetik_mcp)
    endif()
    if(WIN32)
        target_sources(kinetik_mcp PRIVATE resources/icon.rc)
    endif()
endif()

# Command line exporter: renders and exports a project without opening a window.
add_executable(kinetik_cli src/cli.cpp)
target_link_libraries(kinetik_cli PRIVATE kinetik_core kinetik_plugins)
use_utf8_code_page(kinetik_cli)
if(WIN32)
    target_sources(kinetik_cli PRIVATE resources/icon.rc)
endif()

if(KINETIK_BUILD_TESTS)
    enable_testing()
    add_executable(
        kinetik_tests
        tests/check.h
        tests/layered_fixtures.cpp
        tests/layered_fixtures.h
        tests/motion_tests.cpp
        tests/motion_tests.h
        tests/test_act_out.cpp
        tests/test_auto_rig.cpp
        tests/test_bone_transforms.cpp
        tests/test_clipping.cpp
        tests/test_fingers.cpp
        tests/test_live_link.cpp
        tests/test_main.cpp
        tests/test_meshes.cpp
        tests/test_motion_path.cpp
        tests/test_parallel.cpp
        tests/test_paths.cpp
        tests/test_physics.cpp
        tests/test_plugins.cpp
        tests/test_retarget.cpp
        tests/test_sequences.cpp
        tests/test_sliders.cpp
        tests/test_slot_keys.cpp
        tests/test_smooth_output.cpp
        tests/test_sounds.cpp
        tests/test_spine_binary.cpp
        tests/test_transform_constraints.cpp
        tests/test_web_page.cpp)
    target_link_libraries(kinetik_tests PRIVATE kinetik_core kinetik_link kinetik_motion
                                                kinetik_plugins)
    use_utf8_code_page(kinetik_tests)
    # the C++ game client, checked against the editor's server
    target_include_directories(kinetik_tests PRIVATE link/clients/cpp)
    if(KINETIK_POSE_TRACKING)
        add_pose_tracking_files(kinetik_tests)
    endif()
    target_compile_definitions(
        kinetik_tests
        PRIVATE EXAMPLE_PROJECT_FILE="${CMAKE_SOURCE_DIR}/examples/ninja/spine/ninja.kinetik.json"
                EXAMPLES_FOLDER="${CMAKE_SOURCE_DIR}/examples"
                TEST_DATA_FOLDER="${CMAKE_SOURCE_DIR}/tests/data"
                EXAMPLE_PLUGINS_FOLDER="${CMAKE_SOURCE_DIR}/plugins/examples"
                TEST_PLUGINS_FOLDER="${CMAKE_SOURCE_DIR}/tests/plugins")
    if(EMSCRIPTEN)
        # The tests run in Node.js and read the examples from the real disk. A browser page has no
        # compiled add-ons and no network sockets, so their tests are left out there. main runs on a
        # worker, so Node can start the render threads while main waits for them.
        target_link_options(kinetik_tests PRIVATE -sNODERAWFS=1 -sEXIT_RUNTIME=1
                            -sPROXY_TO_PTHREAD=1)
    else()
        # Compiled add-ons for the plugin tests: one that exports, one that imports with a command
        # and a panel, one made for another interface.
        add_library(example_sprite_count MODULE plugins/examples/sprite_count/sprite_count.c)
        target_include_directories(example_sprite_count PRIVATE src/plugins)
        add_library(example_rotation_csv MODULE plugins/examples/rotation_csv/rotation_csv.c)
        target_include_directories(example_rotation_csv PRIVATE src/plugins)
        add_library(test_wrong_version MODULE tests/plugins/wrong_version.c)
        target_include_directories(test_wrong_version PRIVATE src/plugins)
        # the command line tests run kinetik_cli as a person does
        add_dependencies(kinetik_tests kinetik_cli)
        target_compile_definitions(kinetik_tests
                                   PRIVATE KINETIK_CLI_FILE="$<TARGET_FILE:kinetik_cli>")
        foreach(addon example_sprite_count example_rotation_csv test_wrong_version)
            set_target_properties(${addon} PROPERTIES PREFIX "" C_VISIBILITY_PRESET hidden)
            add_dependencies(kinetik_tests ${addon})
        endforeach()
        target_compile_definitions(
            kinetik_tests
            PRIVATE SPRITE_COUNT_ADDON="$<TARGET_FILE:example_sprite_count>"
                    ROTATION_CSV_ADDON="$<TARGET_FILE:example_rotation_csv>"
                    WRONG_VERSION_ADDON="$<TARGET_FILE:test_wrong_version>")
    endif()
    if(KINETIK_BUILD_EDITOR AND KINETIK_IS_DESKTOP)
        target_sources(kinetik_tests PRIVATE tests/test_agents.cpp tests/test_editor.cpp
                                             tests/test_guides.cpp src/agent/editor_link.cpp)
        target_link_libraries(kinetik_tests PRIVATE kinetik_editor)
        # the agent tests drive kinetik_mcp as an agent does
        add_dependencies(kinetik_tests kinetik_mcp)
        target_compile_definitions(
            kinetik_tests PRIVATE KINETIK_HAS_EDITOR KINETIK_MCP_FILE="$<TARGET_FILE:kinetik_mcp>")
    endif()
    add_test(NAME kinetik_tests COMMAND kinetik_tests)
    if(KINETIK_SPINE_RUNTIME_CHECK)
        include(cmake/spine_runtime_check.cmake)
    endif()
endif()
