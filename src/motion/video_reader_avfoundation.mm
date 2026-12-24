#import <AVFoundation/AVFoundation.h>
#import <CoreVideo/CoreVideo.h>

#include <cmath>
#include <utility>

#include "motion/video_reader.h"

// Reads video with AVFoundation, which every Mac has: MP4, MOV and M4V from phones and cameras,
// without installing anything. Other kinds (WebM, MKV) fall back to FFmpeg.

namespace
{
constexpr int bytesPerPixel = 4;
constexpr double degreesPerQuarterTurn = 90.0;
constexpr int quartersPerTurn = 4;
constexpr double fallbackFramesPerSecond = 30.0;

// How far the track's transform turns the stored picture to show it upright, clockwise as seen
// on screen (y down), in whole quarter turns.
int clockwiseDegrees(CGAffineTransform transform)
{
   const double degrees = std::atan2(transform.b, transform.a) * 180.0 / M_PI;
   const int quarters = static_cast<int>(std::lround(degrees / degreesPerQuarterTurn));
   return (((quarters % quartersPerTurn) + quartersPerTurn) % quartersPerTurn) * static_cast<int>(degreesPerQuarterTurn);
}

std::optional<Image> copyFrame(CVPixelBufferRef buffer)
{
   if ((buffer == nullptr) || (CVPixelBufferLockBaseAddress(buffer, kCVPixelBufferLock_ReadOnly) != kCVReturnSuccess))
   {
      return std::nullopt;
   }
   Image frame(static_cast<int>(CVPixelBufferGetWidth(buffer)), static_cast<int>(CVPixelBufferGetHeight(buffer)));
   const auto* base = static_cast<const uint8_t*>(CVPixelBufferGetBaseAddress(buffer));
   const size_t stride = CVPixelBufferGetBytesPerRow(buffer);
   for (int y = 0; y < frame.height; ++y)
   {
      const uint8_t* pixel = base + y * stride;
      for (int x = 0; x < frame.width; ++x, pixel += bytesPerPixel)
      {
         frame.at(x, y) = {pixel[2], pixel[1], pixel[0], 255};
      }
   }
   CVPixelBufferUnlockBaseAddress(buffer, kCVPixelBufferLock_ReadOnly);
   return frame;
}

class AvFoundationReader final : public VideoReader
{
public:
   AvFoundationReader(AVAssetReader* reader, AVAssetReaderTrackOutput* output, VideoInfo info, int degrees)
      : _reader(reader), _output(output), _info(std::move(info)), _degrees(degrees)
   {
   }

   ~AvFoundationReader() override
   {
      @autoreleasepool
      {
         [_reader cancelReading];
      }
   }

   const VideoInfo& info() const override
   {
      return _info;
   }

   std::optional<Image> nextFrame() override
   {
      @autoreleasepool
      {
         // a sample without a picture (rare) is skipped
         while (CMSampleBufferRef sample = [_output copyNextSampleBuffer])
         {
            std::optional<Image> decoded = copyFrame(CMSampleBufferGetImageBuffer(sample));
            CFRelease(sample);
            if (decoded)
            {
               return shrunkTo(turnedClockwise(*decoded, _degrees), _info.width, _info.height);
            }
         }
         return std::nullopt;
      }
   }

private:
   AVAssetReader* _reader;
   AVAssetReaderTrackOutput* _output;
   VideoInfo _info;
   int _degrees = 0;
};
}  // namespace

std::expected<std::unique_ptr<VideoReader>, std::string> openWithSystemDecoder(const std::filesystem::path& path, int longestSide)
{
   @autoreleasepool
   {
      const std::string cannotRead = "macOS cannot read " + path.filename().string() + ".";
      NSURL* url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:path.string().c_str()]];
      AVURLAsset* asset = [AVURLAsset URLAssetWithURL:url options:nil];
// The tracking thread may wait for the file: the asynchronous loading would only add a semaphore.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
      AVAssetTrack* track = [asset tracksWithMediaType:AVMediaTypeVideo].firstObject;
      if (track == nil)
      {
         return std::unexpected(cannotRead);
      }
      const CGSize stored = track.naturalSize;
      const int degrees = clockwiseDegrees(track.preferredTransform);
      const double framesPerSecond = track.nominalFrameRate;
      const double durationSeconds = CMTimeGetSeconds(asset.duration);
#pragma clang diagnostic pop
      NSError* error = nil;
      AVAssetReader* reader = [AVAssetReader assetReaderWithAsset:asset error:&error];
      if (reader == nil)
      {
         return std::unexpected(cannotRead);
      }
      NSDictionary* settings = @{(id)kCVPixelBufferPixelFormatTypeKey : @(kCVPixelFormatType_32BGRA)};
      AVAssetReaderTrackOutput* output = [AVAssetReaderTrackOutput assetReaderTrackOutputWithTrack:track outputSettings:settings];
      output.alwaysCopiesSampleData = NO;
      if (![reader canAddOutput:output])
      {
         return std::unexpected(cannotRead);
      }
      [reader addOutput:output];
      if (![reader startReading])
      {
         return std::unexpected(cannotRead);
      }

      const bool isSideways = (degrees % 180) != 0;
      VideoInfo info;
      info.width = static_cast<int>(std::lround(isSideways ? stored.height : stored.width));
      info.height = static_cast<int>(std::lround(isSideways ? stored.width : stored.height));
      fitFrameSize(info.width, info.height, longestSide);
      info.framesPerSecond = (framesPerSecond > 0) ? framesPerSecond : fallbackFramesPerSecond;
      info.durationSeconds = std::isfinite(durationSeconds) ? durationSeconds : 0.0;
      return std::make_unique<AvFoundationReader>(reader, output, info, degrees);
   }
}
