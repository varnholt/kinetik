#include "motion/media_foundation.h"

#include <wrl/client.h>

#include <cstdlib>

namespace
{
constexpr int bytesPerPixel = 4;
constexpr uint8_t opaque = 255;
}  // namespace

MediaFoundationSession::MediaFoundationSession()
{
   _isComStarted = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
   _isStarted = SUCCEEDED(MFStartup(MF_VERSION));
}

MediaFoundationSession::~MediaFoundationSession()
{
   if (_isStarted)
   {
      MFShutdown();
   }
   if (_isComStarted)
   {
      CoUninitialize();
   }
}

std::optional<Image> imageOfSample(IMFSample* sample, int width, int height, INT32 stride)
{
   Microsoft::WRL::ComPtr<IMFMediaBuffer> buffer;
   BYTE* data = nullptr;
   DWORD length = 0;
   if (FAILED(sample->ConvertToContiguousBuffer(&buffer)) || FAILED(buffer->Lock(&data, nullptr, &length)))
   {
      return std::nullopt;
   }
   const int rowBytes = std::abs(stride);
   Image image(width, height);
   if (static_cast<size_t>(length) >= static_cast<size_t>(rowBytes) * height)
   {
      for (int y = 0; y < height; ++y)
      {
         const int row = (stride < 0) ? (height - 1 - y) : y;
         const BYTE* source = data + static_cast<size_t>(row) * rowBytes;
         for (int x = 0; x < width; ++x)
         {
            const BYTE* p = source + static_cast<size_t>(x) * bytesPerPixel;
            image.at(x, y) = {p[2], p[1], p[0], opaque};
         }
      }
   }
   buffer->Unlock();
   return image;
}
