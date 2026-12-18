#pragma once

#include <expected>
#include <memory>
#include <string>
#include <vector>

#include "motion/video_reader.h"

// Webcams, read like a video that never ends: nextFrame() waits for the camera's next picture.
// Each system has its own module: Media Foundation on Windows, V4L2 on Linux.

// The cameras of this computer by name, in the system's order.
std::vector<std::string> listCameras();

// Opens the camera at `index` of listCameras(). Frames are scaled so their longer side is at most
// `longestSide`. The camera is free again when the reader is gone.
std::expected<std::unique_ptr<VideoReader>, std::string> openCamera(int index, int longestSide);
