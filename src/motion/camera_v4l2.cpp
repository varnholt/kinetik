#include <fcntl.h>
#include <linux/videodev2.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <filesystem>
#include <string>

#include "motion/camera.h"

// Prefer raw YUYV. Some USB cameras offer only a stream of JPEG frames.

namespace
{
constexpr int devicesTried = 64;
constexpr int bufferCount = 4;
constexpr int frameTimeoutMilliseconds = 2000;
constexpr int bytesPerYuyvPair = 4;
constexpr uint8_t opaque = 255;
// BT.601 from video levels to RGB, in 1/256: R = Y' + 1.596 V, G = Y' - 0.391 U - 0.813 V, B = Y' + 2.018 U,
// with Y' = 1.164 (Y - 16) and U, V centred on 128.
constexpr int lumaBlack = 16;
constexpr int chromaCentre = 128;
constexpr int lumaScale = 298;
constexpr int redFromV = 409;
constexpr int greenFromU = 100;
constexpr int greenFromV = 208;
constexpr int blueFromU = 516;
constexpr int fixedHalf = 128;
constexpr int fixedShift = 8;
constexpr int channelMax = 255;
// The size asked for; the camera answers with the nearest it has.
constexpr unsigned askedWidth = 640;
constexpr unsigned askedHeight = 480;

// ioctl again when a signal interrupted it.
int control(int device, unsigned long request, void* argument)
{
   int result = 0;
   do
   {
      result = ioctl(device, request, argument);
   } while ((result == -1) && (errno == EINTR));
   return result;
}

// The video devices that capture pictures: /dev/video0, /dev/video1, ... (many cameras show up
// twice, once for their pictures and once for metadata).
struct CameraDevice
{
   std::string path;
   std::string name;
};

std::vector<CameraDevice> captureDevices()
{
   std::vector<CameraDevice> devices;
   for (int i = 0; i < devicesTried; ++i)
   {
      const std::string path = "/dev/video" + std::to_string(i);
      if (!std::filesystem::exists(path))
      {
         continue;
      }
      const int device = open(path.c_str(), O_RDWR | O_NONBLOCK);
      if (device < 0)
      {
         continue;
      }
      v4l2_capability capability{};
      if (control(device, VIDIOC_QUERYCAP, &capability) == 0)
      {
         const uint32_t caps = ((capability.capabilities & V4L2_CAP_DEVICE_CAPS) != 0) ? capability.device_caps : capability.capabilities;
         if (((caps & V4L2_CAP_VIDEO_CAPTURE) != 0) && ((caps & V4L2_CAP_STREAMING) != 0))
         {
            devices.push_back({path, reinterpret_cast<const char*>(capability.card)});
         }
      }
      close(device);
   }
   return devices;
}

uint8_t clamped(int value)
{
   return static_cast<uint8_t>(std::clamp(value, 0, channelMax));
}

// YUYV holds two pixels in four bytes: their brightness each, and the colour they share (BT.601).
Image imageOfYuyv(const uint8_t* data, int width, int height, int stride)
{
   Image image(width, height);
   for (int y = 0; y < height; ++y)
   {
      const uint8_t* row = data + static_cast<size_t>(y) * stride;
      for (int x = 0; x + 1 < width; x += 2)
      {
         const uint8_t* pair = row + static_cast<size_t>(x / 2) * bytesPerYuyvPair;
         const int u = pair[1] - chromaCentre;
         const int v = pair[3] - chromaCentre;
         for (const int i : {0, 1})
         {
            const int luma = (pair[i * 2] - lumaBlack) * lumaScale;
            image.at(x + i, y) = {
               clamped((luma + redFromV * v + fixedHalf) >> fixedShift),
               clamped((luma - greenFromU * u - greenFromV * v + fixedHalf) >> fixedShift),
               clamped((luma + blueFromU * u + fixedHalf) >> fixedShift),
               opaque,
            };
         }
      }
   }
   return image;
}

class V4l2Camera : public VideoReader
{
public:
   explicit V4l2Camera(int device) : _device(device)
   {
   }

   ~V4l2Camera() override
   {
      v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
      control(_device, VIDIOC_STREAMOFF, &type);
      for (const Mapping& mapping : _buffers)
      {
         if (mapping.start != MAP_FAILED)
         {
            munmap(mapping.start, mapping.length);
         }
      }
      close(_device);
   }

   V4l2Camera(const V4l2Camera&) = delete;
   V4l2Camera& operator=(const V4l2Camera&) = delete;

   std::string start(int longestSide)
   {
      v4l2_format format{};
      const auto negotiate = [&](uint32_t requested)
      {
         format = {};
         format.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
         format.fmt.pix.width = askedWidth;
         format.fmt.pix.height = askedHeight;
         format.fmt.pix.pixelformat = requested;
         format.fmt.pix.field = V4L2_FIELD_NONE;
         if (control(_device, VIDIOC_S_FMT, &format) != 0)
         {
            return false;
         }
         const auto actual = format.fmt.pix.pixelformat;
         _jpeg = (actual == V4L2_PIX_FMT_MJPEG) || (actual == V4L2_PIX_FMT_JPEG);
         return _jpeg || (actual == V4L2_PIX_FMT_YUYV);
      };
      if (!negotiate(V4L2_PIX_FMT_YUYV) && !negotiate(V4L2_PIX_FMT_MJPEG) && !negotiate(V4L2_PIX_FMT_JPEG))
      {
         return "The camera could not provide YUYV or MJPEG pictures.";
      }
      _width = static_cast<int>(format.fmt.pix.width);
      _height = static_cast<int>(format.fmt.pix.height);
      _stride = static_cast<int>(format.fmt.pix.bytesperline);
      _info.width = _width;
      _info.height = _height;
      fitFrameSize(_info.width, _info.height, longestSide);
      _info.framesPerSecond = framesPerSecond();
      if (!mapBuffers())
      {
         return "The camera's picture memory could not be set up.";
      }
      v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
      if (control(_device, VIDIOC_STREAMON, &type) != 0)
      {
         return "The camera did not start. Another program may be using it.";
      }
      return {};
   }

   const VideoInfo& info() const override
   {
      return _info;
   }

   std::optional<Image> nextFrame() override
   {
      pollfd waiting{_device, POLLIN, 0};
      if (poll(&waiting, 1, frameTimeoutMilliseconds) <= 0)
      {
         return std::nullopt;
      }
      v4l2_buffer buffer{};
      buffer.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
      buffer.memory = V4L2_MEMORY_MMAP;
      if (control(_device, VIDIOC_DQBUF, &buffer) != 0)
      {
         return std::nullopt;
      }
      const Mapping& mapping = _buffers[buffer.index];
      const auto* bytes = static_cast<const uint8_t*>(mapping.start);
      std::optional<Image> image;
      if (!(buffer.flags & V4L2_BUF_FLAG_ERROR) && (buffer.bytesused <= mapping.length))
      {
         if (_jpeg && (buffer.bytesused > 0))
         {
            image = decodeImage(bytes, buffer.bytesused);
         }
         else if (!_jpeg && (_stride >= 2 * _width) && (static_cast<size_t>(_stride) * _height <= buffer.bytesused))
         {
            image = imageOfYuyv(bytes, _width, _height, _stride);
         }
      }
      if ((control(_device, VIDIOC_QBUF, &buffer) != 0) || !image || image->width != _width || image->height != _height)
      {
         return std::nullopt;
      }
      return shrunkTo(*image, _info.width, _info.height);
   }

private:
   struct Mapping
   {
      void* start = MAP_FAILED;
      size_t length = 0;
   };

   double framesPerSecond()
   {
      v4l2_streamparm parameters{};
      parameters.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
      if (control(_device, VIDIOC_G_PARM, &parameters) != 0)
      {
         return 0;
      }
      const v4l2_fract& frame = parameters.parm.capture.timeperframe;
      return (frame.numerator > 0) ? static_cast<double>(frame.denominator) / frame.numerator : 0.0;
   }

   bool mapBuffers()
   {
      v4l2_requestbuffers request{};
      request.count = bufferCount;
      request.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
      request.memory = V4L2_MEMORY_MMAP;
      if ((control(_device, VIDIOC_REQBUFS, &request) != 0) || (request.count == 0))
      {
         return false;
      }
      for (unsigned i = 0; i < request.count; ++i)
      {
         v4l2_buffer buffer{};
         buffer.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
         buffer.memory = V4L2_MEMORY_MMAP;
         buffer.index = i;
         if (control(_device, VIDIOC_QUERYBUF, &buffer) != 0)
         {
            return false;
         }
         Mapping mapping;
         mapping.length = buffer.length;
         mapping.start = mmap(nullptr, buffer.length, PROT_READ | PROT_WRITE, MAP_SHARED, _device, buffer.m.offset);
         _buffers.push_back(mapping);
         if ((mapping.start == MAP_FAILED) || (control(_device, VIDIOC_QBUF, &buffer) != 0))
         {
            return false;
         }
      }
      return true;
   }

   int _device;
   std::vector<Mapping> _buffers;
   VideoInfo _info;
   int _width = 0;
   int _height = 0;
   int _stride = 0;
   bool _jpeg = false;
};
}  // namespace

std::vector<std::string> listCameras()
{
   std::vector<std::string> names;
   for (const CameraDevice& device : captureDevices())
   {
      names.push_back(device.name);
   }
   return names;
}

std::expected<std::unique_ptr<VideoReader>, std::string> openCamera(int index, int longestSide)
{
   const std::vector<CameraDevice> devices = captureDevices();
   if ((index < 0) || (index >= static_cast<int>(devices.size())))
   {
      return std::unexpected("No camera found. Connect one, then open the live camera again.");
   }
   const int device = open(devices[static_cast<size_t>(index)].path.c_str(), O_RDWR | O_NONBLOCK);
   if (device < 0)
   {
      return std::unexpected("The camera could not be opened: " + std::string(std::strerror(errno)));
   }
   auto camera = std::make_unique<V4l2Camera>(device);
   if (const std::string problem = camera->start(longestSide); !problem.empty())
   {
      return std::unexpected(problem);
   }
   return camera;
}
