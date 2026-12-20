#import <AVFoundation/AVFoundation.h>

#include "motion/camera.h"

// Keep only the newest frame. The capture queue never waits for the pose detector.
@interface KinetikCameraFrames : NSObject <AVCaptureVideoDataOutputSampleBufferDelegate>
{
@public
   NSCondition* ready;
   std::optional<Image> latest;
}
@end

@implementation KinetikCameraFrames
- (void)captureOutput:(AVCaptureOutput*)output
    didOutputSampleBuffer:(CMSampleBufferRef)sample
           fromConnection:(AVCaptureConnection*)connection
{
   CVPixelBufferRef buffer = CMSampleBufferGetImageBuffer(sample);
   if (!buffer || CVPixelBufferLockBaseAddress(buffer, kCVPixelBufferLock_ReadOnly) != kCVReturnSuccess)
   {
      return;
   }
   Image frame(static_cast<int>(CVPixelBufferGetWidth(buffer)), static_cast<int>(CVPixelBufferGetHeight(buffer)));
   const auto* base = static_cast<const uint8_t*>(CVPixelBufferGetBaseAddress(buffer));
   const size_t stride = CVPixelBufferGetBytesPerRow(buffer);
   for (int y = 0; y < frame.height; ++y)
   {
      const auto* pixel = base + y * stride;
      for (int x = 0; x < frame.width; ++x, pixel += 4)
      {
         frame.at(x, y) = {pixel[2], pixel[1], pixel[0], 255};
      }
   }
   CVPixelBufferUnlockBaseAddress(buffer, kCVPixelBufferLock_ReadOnly);
   [ready lock];
   latest = std::move(frame);
   [ready signal];
   [ready unlock];
}
@end

namespace
{
NSArray<AVCaptureDevice*>* cameras()
{
   NSArray* types = @[ AVCaptureDeviceTypeBuiltInWideAngleCamera, AVCaptureDeviceTypeExternalUnknown ];
   return [AVCaptureDeviceDiscoverySession discoverySessionWithDeviceTypes:types
                                                                mediaType:AVMediaTypeVideo
                                                                 position:AVCaptureDevicePositionUnspecified].devices;
}

class MacCamera final : public VideoReader
{
public:
   ~MacCamera() override
   {
      @autoreleasepool
      {
         [_output setSampleBufferDelegate:nil queue:nullptr];
         [_session stopRunning];
      }
   }

   std::string start(AVCaptureDevice* device, int longestSide)
   {
      NSError* error = nil;
      AVCaptureDeviceInput* input = [AVCaptureDeviceInput deviceInputWithDevice:device error:&error];
      if (!input)
      {
         return error ? error.localizedDescription.UTF8String : "Cannot open the camera.";
      }
      if ([_session canSetSessionPreset:AVCaptureSessionPreset640x480])
      {
         _session.sessionPreset = AVCaptureSessionPreset640x480;
      }
      if (![_session canAddInput:input])
      {
         return "Cannot connect to the camera.";
      }
      [_session addInput:input];
      _output.videoSettings = @{ (__bridge NSString*)kCVPixelBufferPixelFormatTypeKey : @(kCVPixelFormatType_32BGRA) };
      _output.alwaysDiscardsLateVideoFrames = YES;
      if (![_session canAddOutput:_output])
      {
         return "Cannot read camera frames.";
      }
      [_session addOutput:_output];
      _frames->ready = [NSCondition new];
      [_output setSampleBufferDelegate:_frames queue:dispatch_queue_create("kinetik.camera", DISPATCH_QUEUE_SERIAL)];
      [_session startRunning];
      if (!_session.running)
      {
         return "The camera did not start. Another program may be using it.";
      }
      const auto size = CMVideoFormatDescriptionGetDimensions(device.activeFormat.formatDescription);
      _info.width = size.width;
      _info.height = size.height;
      fitFrameSize(_info.width, _info.height, longestSide);
      const double duration = CMTimeGetSeconds(device.activeVideoMinFrameDuration);
      _info.framesPerSecond = duration > 0 ? 1.0 / duration : 0;
      return {};
   }

   const VideoInfo& info() const override
   {
      return _info;
   }

   std::optional<Image> nextFrame() override
   {
      @autoreleasepool
      {
         NSDate* deadline = [NSDate dateWithTimeIntervalSinceNow:3];
         [_frames->ready lock];
         while (!_frames->latest && [_frames->ready waitUntilDate:deadline])
         {
         }
         auto frame = std::move(_frames->latest);
         _frames->latest.reset();
         [_frames->ready unlock];
         if (!frame)
         {
            return std::nullopt;
         }
         return shrunkTo(*frame, _info.width, _info.height);
      }
   }

private:
   AVCaptureSession* _session = [AVCaptureSession new];
   AVCaptureVideoDataOutput* _output = [AVCaptureVideoDataOutput new];
   KinetikCameraFrames* _frames = [KinetikCameraFrames new];
   VideoInfo _info;
};
}  // namespace

std::vector<std::string> listCameras()
{
   @autoreleasepool
   {
      std::vector<std::string> names;
      for (AVCaptureDevice* device in cameras())
      {
         names.emplace_back(device.localizedName.UTF8String);
      }
      return names;
   }
}

std::expected<std::unique_ptr<VideoReader>, std::string> openCamera(int index, int longestSide)
{
   @autoreleasepool
   {
      auto devices = cameras();
      if (index < 0 || static_cast<NSUInteger>(index) >= devices.count)
      {
         return std::unexpected("No camera found. Connect one and reopen the live camera.");
      }
      const auto access = [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeVideo];
      if (access == AVAuthorizationStatusNotDetermined)
      {
         [AVCaptureDevice requestAccessForMediaType:AVMediaTypeVideo completionHandler:^(BOOL) {}];
         return std::unexpected("Allow camera access in the macOS prompt, then reopen the live camera.");
      }
      if (access != AVAuthorizationStatusAuthorized)
      {
         return std::unexpected("Allow camera access in System Settings under Privacy & Security, Camera.");
      }
      auto camera = std::make_unique<MacCamera>();
      if (const auto problem = camera->start(devices[index], longestSide); !problem.empty())
      {
         return std::unexpected(problem);
      }
      return camera;
   }
}
