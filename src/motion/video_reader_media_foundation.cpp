#include <windows.h>

#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>

#include <cstdlib>
#include <cstring>

#include "motion/video_reader.h"

// Reads video with Windows Media Foundation, which every Windows has: MP4 and MOV from phones,
// AVI and WMV, without installing anything.

namespace
{
using Microsoft::WRL::ComPtr;

constexpr DWORD videoStream = static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM);
constexpr double hundredNanosecondsPerSecond = 1e7;
constexpr int bytesPerPixel = 4;
constexpr UINT32 halfTurn = 180;
constexpr UINT32 threeQuarterTurn = 270;
constexpr UINT32 quarterTurn = 90;
constexpr uint8_t opaque = 255;

// Media Foundation and COM stay started while a reader lives.
class MediaFoundationSession
{
public:
   MediaFoundationSession()
   {
      _isComStarted = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
      _isStarted = SUCCEEDED(MFStartup(MF_VERSION));
   }

   ~MediaFoundationSession()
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

   MediaFoundationSession(const MediaFoundationSession&) = delete;
   MediaFoundationSession& operator=(const MediaFoundationSession&) = delete;

   bool isStarted() const
   {
      return _isStarted;
   }

private:
   bool _isComStarted = false;
   bool _isStarted = false;
};

// Turns an image clockwise by a multiple of a quarter turn.
Image turnedClockwise(const Image& image, UINT32 degrees)
{
   if (degrees == 0)
   {
      return image;
   }
   const bool isSideways = (degrees == quarterTurn) || (degrees == threeQuarterTurn);
   Image result(isSideways ? image.height : image.width, isSideways ? image.width : image.height);
   for (int y = 0; y < image.height; ++y)
   {
      for (int x = 0; x < image.width; ++x)
      {
         int tx = x;
         int ty = y;
         if (degrees == quarterTurn)
         {
            tx = image.height - 1 - y;
            ty = x;
         }
         else if (degrees == halfTurn)
         {
            tx = image.width - 1 - x;
            ty = image.height - 1 - y;
         }
         else
         {
            tx = y;
            ty = image.width - 1 - x;
         }
         result.at(tx, ty) = image.at(x, y);
      }
   }
   return result;
}

class MediaFoundationReader : public VideoReader
{
public:
   MediaFoundationReader(std::unique_ptr<MediaFoundationSession> session, ComPtr<IMFSourceReader> reader)
       : _session(std::move(session)), _reader(std::move(reader))
   {
   }

   bool start(int longestSide)
   {
      ComPtr<IMFMediaType> native;
      if (SUCCEEDED(_reader->GetNativeMediaType(videoStream, 0, &native)))
      {
         _rotation = MFGetAttributeUINT32(native.Get(), MF_MT_VIDEO_ROTATION, 0);
      }
      ComPtr<IMFMediaType> wanted;
      MFCreateMediaType(&wanted);
      wanted->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
      wanted->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
      ComPtr<IMFMediaType> current;
      if (FAILED(_reader->SetCurrentMediaType(videoStream, nullptr, wanted.Get())) ||
          FAILED(_reader->GetCurrentMediaType(videoStream, &current)))
      {
         return false;
      }
      UINT32 width = 0;
      UINT32 height = 0;
      MFGetAttributeSize(current.Get(), MF_MT_FRAME_SIZE, &width, &height);
      UINT32 numerator = 0;
      UINT32 denominator = 0;
      MFGetAttributeRatio(current.Get(), MF_MT_FRAME_RATE, &numerator, &denominator);
      _decodedWidth = static_cast<int>(width);
      _decodedHeight = static_cast<int>(height);
      _stride = static_cast<INT32>(MFGetAttributeUINT32(current.Get(), MF_MT_DEFAULT_STRIDE, width * bytesPerPixel));
      const bool isSideways = (_rotation == quarterTurn) || (_rotation == threeQuarterTurn);
      _info.width = isSideways ? _decodedHeight : _decodedWidth;
      _info.height = isSideways ? _decodedWidth : _decodedHeight;
      fitFrameSize(_info.width, _info.height, longestSide);
      _info.framesPerSecond = (denominator > 0) ? static_cast<double>(numerator) / denominator : 0.0;
      _info.durationSeconds = duration();
      return (_decodedWidth > 0) && (_decodedHeight > 0) && (_info.framesPerSecond > 0);
   }

   const VideoInfo& info() const override
   {
      return _info;
   }

   std::optional<Image> nextFrame() override
   {
      for (;;)
      {
         DWORD flags = 0;
         LONGLONG timestamp = 0;
         ComPtr<IMFSample> sample;
         if (FAILED(_reader->ReadSample(videoStream, 0, nullptr, &flags, &timestamp, &sample)) ||
             ((flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0))
         {
            return std::nullopt;
         }
         if (sample)
         {
            return frameOf(sample.Get());
         }
      }
   }

private:
   double duration() const
   {
      PROPVARIANT value;
      PropVariantInit(&value);
      double seconds = 0;
      if (SUCCEEDED(_reader->GetPresentationAttribute(static_cast<DWORD>(MF_SOURCE_READER_MEDIASOURCE), MF_PD_DURATION, &value)))
      {
         seconds = static_cast<double>(value.uhVal.QuadPart) / hundredNanosecondsPerSecond;
      }
      PropVariantClear(&value);
      return seconds;
   }

   std::optional<Image> frameOf(IMFSample* sample) const
   {
      ComPtr<IMFMediaBuffer> buffer;
      BYTE* data = nullptr;
      DWORD length = 0;
      if (FAILED(sample->ConvertToContiguousBuffer(&buffer)) || FAILED(buffer->Lock(&data, nullptr, &length)))
      {
         return std::nullopt;
      }
      const int rowBytes = std::abs(_stride);
      Image decoded(_decodedWidth, _decodedHeight);
      if (static_cast<size_t>(length) >= static_cast<size_t>(rowBytes) * _decodedHeight)
      {
         for (int y = 0; y < _decodedHeight; ++y)
         {
            // A negative stride means the picture is stored bottom row first.
            const int row = (_stride < 0) ? (_decodedHeight - 1 - y) : y;
            const BYTE* source = data + static_cast<size_t>(row) * rowBytes;
            for (int x = 0; x < _decodedWidth; ++x)
            {
               const BYTE* p = source + static_cast<size_t>(x) * bytesPerPixel;
               decoded.at(x, y) = {p[2], p[1], p[0], opaque};
            }
         }
      }
      buffer->Unlock();
      return shrunkTo(turnedClockwise(decoded, _rotation), _info.width, _info.height);
   }

   std::unique_ptr<MediaFoundationSession> _session;
   ComPtr<IMFSourceReader> _reader;
   VideoInfo _info;
   UINT32 _rotation = 0;
   int _decodedWidth = 0;
   int _decodedHeight = 0;
   INT32 _stride = 0;
};
}  // namespace

std::expected<std::unique_ptr<VideoReader>, std::string> openWithSystemDecoder(const std::filesystem::path& path, int longestSide)
{
   auto session = std::make_unique<MediaFoundationSession>();
   if (!session->isStarted())
   {
      return std::unexpected(std::string());
   }
   ComPtr<IMFAttributes> attributes;
   MFCreateAttributes(&attributes, 1);
   attributes->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
   ComPtr<IMFSourceReader> source;
   if (FAILED(MFCreateSourceReaderFromURL(path.wstring().c_str(), attributes.Get(), &source)))
   {
      return std::unexpected(std::string());
   }
   source->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE);
   source->SetStreamSelection(videoStream, TRUE);
   auto reader = std::make_unique<MediaFoundationReader>(std::move(session), std::move(source));
   if (!reader->start(longestSide))
   {
      return std::unexpected(std::string());
   }
   return reader;
}
