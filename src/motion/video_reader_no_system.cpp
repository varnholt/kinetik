#include "motion/video_reader.h"

// Systems without a video decoder Kinetik can count on: videos are read with FFmpeg.
std::expected<std::unique_ptr<VideoReader>, std::string> openWithSystemDecoder(const std::filesystem::path&, int)
{
   return std::unexpected(std::string());
}
