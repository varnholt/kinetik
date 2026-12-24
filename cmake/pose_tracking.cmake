# Motion from video: tracks a person in a video with RTMPose (OpenMMLab, Apache-2.0) run by ONNX
# Runtime (MIT). Both are downloaded while configuring, checked against their hashes; the models
# (body, and hands for the fingers) are placed next to the programs in models/, and the runtime
# library beside them.

set(ONNXRUNTIME_VERSION 1.32.0)
set(POSE_MODEL_FILE_NAME rtmpose-m-body7-halpe26.onnx)
set(HAND_MODEL_FILE_NAME rtmpose-m-hand5.onnx)

if(WIN32 AND (CMAKE_SYSTEM_PROCESSOR MATCHES "AMD64|x86_64"))
    set(onnxruntime_asset onnxruntime-win-x64-${ONNXRUNTIME_VERSION}.zip)
    set(onnxruntime_hash aaa1d04fcf86bd31e84b90bc0cbde80e632bd0720dcc5d8ba05c4fe45c09d127)
elseif(APPLE AND (CMAKE_SYSTEM_PROCESSOR MATCHES "arm64"))
    set(onnxruntime_asset onnxruntime-osx-arm64-${ONNXRUNTIME_VERSION}.tgz)
    set(onnxruntime_hash 8ddca23f532b9d4fbb279ba9b08dab6c0ac94fdc9aec2eb44a1db7049216c043)
elseif(
    UNIX
    AND NOT APPLE
    AND (CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64"))
    set(onnxruntime_asset onnxruntime-linux-x64-${ONNXRUNTIME_VERSION}.tgz)
    set(onnxruntime_hash bb169b7e374731730d2ae406fb39de7be4b315f413a9132efe896261c31bb503)
else()
    message(WARNING "ONNX Runtime has no ready-made download for this system: pose tracking is off")
    set(KINETIK_POSE_TRACKING
        OFF
        CACHE BOOL "" FORCE)
    return()
endif()

FetchContent_Declare(
    onnxruntime
    URL https://github.com/microsoft/onnxruntime/releases/download/v${ONNXRUNTIME_VERSION}/${onnxruntime_asset}
    URL_HASH SHA256=${onnxruntime_hash})
FetchContent_Declare(
    pose_model
    URL https://download.openmmlab.com/mmpose/v1/projects/rtmposev1/onnx_sdk/rtmpose-m_simcc-body7_pt-body7-halpe26_700e-256x192-4d3e73dd_20230605.zip
    URL_HASH SHA256=55b81170e236040b59fc792ad0a8315301ac4c079a3bdb1095d838aad3088d18)
FetchContent_Declare(
    hand_model
    URL https://download.openmmlab.com/mmpose/v1/projects/rtmposev1/onnx_sdk/rtmpose-m_simcc-hand5_pt-aic-coco_210e-256x256-74fb594_20230320.zip
    URL_HASH SHA256=45c9e1aa21b8fe33859973c49bce4647645d312e7a226e398a42f9137d44a56d)
FetchContent_MakeAvailable(onnxruntime pose_model hand_model)

file(GLOB_RECURSE pose_model_file ${pose_model_SOURCE_DIR}/*.onnx)
file(GLOB_RECURSE hand_model_file ${hand_model_SOURCE_DIR}/*.onnx)
set(onnxruntime_lib ${onnxruntime_SOURCE_DIR}/lib)

add_library(onnxruntime SHARED IMPORTED)
target_include_directories(onnxruntime INTERFACE ${onnxruntime_SOURCE_DIR}/include)
if(WIN32)
    set_target_properties(
        onnxruntime PROPERTIES IMPORTED_LOCATION ${onnxruntime_lib}/onnxruntime.dll
                               IMPORTED_IMPLIB ${onnxruntime_lib}/onnxruntime.lib)
    set(onnxruntime_runtime_files ${onnxruntime_lib}/onnxruntime.dll
                                  ${onnxruntime_lib}/onnxruntime_providers_shared.dll)
    set(onnxruntime_runtime_names onnxruntime.dll onnxruntime_providers_shared.dll)
elseif(APPLE)
    set(onnxruntime_file libonnxruntime.${ONNXRUNTIME_VERSION}.dylib)
    set_target_properties(onnxruntime PROPERTIES IMPORTED_LOCATION
                                                 ${onnxruntime_lib}/${onnxruntime_file})
    set(onnxruntime_runtime_files ${onnxruntime_lib}/${onnxruntime_file})
    set(onnxruntime_runtime_names ${onnxruntime_file})
else()
    set_target_properties(
        onnxruntime
        PROPERTIES IMPORTED_LOCATION ${onnxruntime_lib}/libonnxruntime.so.${ONNXRUNTIME_VERSION}
                   IMPORTED_SONAME libonnxruntime.so.1)
    set(onnxruntime_runtime_files ${onnxruntime_lib}/libonnxruntime.so.${ONNXRUNTIME_VERSION})
    set(onnxruntime_runtime_names libonnxruntime.so.1)
endif()

# Puts the runtime library, the models and their licences next to a program that tracks poses, so it
# runs from the build folder and from the release zip alike.
function(add_pose_tracking_files target)
    foreach(file name IN ZIP_LISTS onnxruntime_runtime_files onnxruntime_runtime_names)
        add_custom_command(
            TARGET ${target}
            POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${file}
                    $<TARGET_FILE_DIR:${target}>/${name})
    endforeach()
    add_custom_command(
        TARGET ${target}
        POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:${target}>/models
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${pose_model_file}
                $<TARGET_FILE_DIR:${target}>/models/${POSE_MODEL_FILE_NAME}
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${hand_model_file}
                $<TARGET_FILE_DIR:${target}>/models/${HAND_MODEL_FILE_NAME}
        COMMAND
            ${CMAKE_COMMAND} -E copy_if_different ${CMAKE_SOURCE_DIR}/cmake/pose_model_notice.txt
            $<TARGET_FILE_DIR:${target}>/models/notice.txt
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${onnxruntime_SOURCE_DIR}/LICENSE
                $<TARGET_FILE_DIR:${target}>/models/onnxruntime.txt
        COMMAND
            ${CMAKE_COMMAND} -E copy_if_different ${onnxruntime_SOURCE_DIR}/ThirdPartyNotices.txt
            $<TARGET_FILE_DIR:${target}>/models/onnxruntime_third_party_notices.txt)
    if(APPLE)
        set_target_properties(${target} PROPERTIES BUILD_RPATH "@executable_path")
    elseif(UNIX)
        set_target_properties(${target} PROPERTIES BUILD_RPATH "$ORIGIN")
    endif()
endfunction()
