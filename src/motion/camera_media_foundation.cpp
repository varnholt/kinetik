#include <windows.h>

#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>

#include <algorithm>
#include <limits>

#include "motion/camera.h"
#include "motion/media_foundation.h"

// Reads webcams with Windows Media Foundation, which every Windows has.

namespace
{
using Microsoft::WRL::ComPtr;

constexpr DWORD videoStream = static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM);
constexpr int bytesPerPixel = 4;
// Cameras offer many picture sizes; the smallest that still covers the tracked size at a fluent
// rate costs the least to convert.
constexpr double fluentFramesPerSecond = 24.0;

// The cameras Media Foundation knows; released again with the list.
class CameraList
{
public:
   CameraList()
   {
      ComPtr<IMFAttributes> attributes;
      if (FAILED(MFCreateAttributes(&attributes, 1)) ||
          FAILED(attributes->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE, MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID)))
      {
         return;
      }
      MFEnumDeviceSources(attributes.Get(), &_devices, &_count);
   }

   ~CameraList()
   {
      for (UINT32 i = 0; i < _count; ++i)
      {
         _devices[i]->Release();
      }
      CoTaskMemFree(static_cast<void*>(_devices));
   }

   CameraList(const CameraList&) = delete;
   CameraList& operator=(const CameraList&) = delete;

   int count() const
   {
      return static_cast<int>(_count);
   }

   IMFActivate* at(int index) const
   {
      return _devices[index];
   }

private:
   IMFActivate** _devices = nullptr;
   UINT32 _count = 0;
};

std::string utf8(const wchar_t* text)
{
   const int size = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
   if (size <= 1)
   {
      return {};
   }
   std::string result(static_cast<size_t>(size - 1), '\0');
   WideCharToMultiByte(CP_UTF8, 0, text, -1, result.data(), size, nullptr, nullptr);
   return result;
}

std::string friendlyName(IMFActivate* device)
{
   wchar_t* name = nullptr;
   UINT32 length = 0;
   if (FAILED(device->GetAllocatedString(MF_DEVSOURCE_ATTRIBUTE_FRIENDLY_NAME, &name, &length)))
   {
      return "Camera";
   }
   std::string result = utf8(name);
   CoTaskMemFree(name);
   return result;
}

double framesPerSecondOf(IMFMediaType* type)
{
   UINT32 numerator = 0;
   UINT32 denominator = 0;
   MFGetAttributeRatio(type, MF_MT_FRAME_RATE, &numerator, &denominator);
   return (denominator > 0) ? static_cast<double>(numerator) / denominator : 0.0;
}

// Picks the camera's own picture size: the smallest one that covers `longestSide` at a fluent
// rate, else the largest fluent one, else whatever the camera starts with.
void chooseNativeSize(IMFMediaSource* source, int longestSide)
{
   ComPtr<IMFPresentationDescriptor> presentation;
   ComPtr<IMFStreamDescriptor> stream;
   ComPtr<IMFMediaTypeHandler> handler;
   BOOL isSelected = FALSE;
   DWORD typeCount = 0;
   if (FAILED(source->CreatePresentationDescriptor(&presentation)) ||
       FAILED(presentation->GetStreamDescriptorByIndex(0, &isSelected, &stream)) || FAILED(stream->GetMediaTypeHandler(&handler)) ||
       FAILED(handler->GetMediaTypeCount(&typeCount)))
   {
      return;
   }
   ComPtr<IMFMediaType> covering;
   UINT32 coveringSide = std::numeric_limits<UINT32>::max();
   ComPtr<IMFMediaType> largest;
   UINT32 largestSide = 0;
   for (DWORD i = 0; i < typeCount; ++i)
   {
      ComPtr<IMFMediaType> type;
      UINT32 width = 0;
      UINT32 height = 0;
      if (FAILED(handler->GetMediaTypeByIndex(i, &type)) || FAILED(MFGetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, &width, &height)) ||
          (framesPerSecondOf(type.Get()) < fluentFramesPerSecond))
      {
         continue;
      }
      const UINT32 side = std::max(width, height);
      if ((side >= static_cast<UINT32>(longestSide)) && (side < coveringSide))
      {
         covering = type;
         coveringSide = side;
      }
      if (side > largestSide)
      {
         largest = type;
         largestSide = side;
      }
   }
   IMFMediaType* chosen = covering ? covering.Get() : largest.Get();
   if (chosen != nullptr)
   {
      handler->SetCurrentMediaType(chosen);
   }
}

class MediaFoundationCamera : public VideoReader
{
public:
   MediaFoundationCamera(std::unique_ptr<MediaFoundationSession> session, ComPtr<IMFMediaSource> source)
       : _session(std::move(session)), _source(std::move(source))
   {
   }

   ~MediaFoundationCamera() override
   {
      _reader.Reset();
      _source->Shutdown();
   }

   MediaFoundationCamera(const MediaFoundationCamera&) = delete;
   MediaFoundationCamera& operator=(const MediaFoundationCamera&) = delete;

   bool start(int longestSide)
   {
      chooseNativeSize(_source.Get(), longestSide);
      ComPtr<IMFAttributes> attributes;
      MFCreateAttributes(&attributes, 1);
      // converts what the camera sends (YUY2, NV12, MJPG) to RGB32
      attributes->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
      if (FAILED(MFCreateSourceReaderFromMediaSource(_source.Get(), attributes.Get(), &_reader)))
      {
         return false;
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
      _decodedWidth = static_cast<int>(width);
      _decodedHeight = static_cast<int>(height);
      _stride = static_cast<INT32>(MFGetAttributeUINT32(current.Get(), MF_MT_DEFAULT_STRIDE, width * bytesPerPixel));
      _info.width = _decodedWidth;
      _info.height = _decodedHeight;
      fitFrameSize(_info.width, _info.height, longestSide);
      _info.framesPerSecond = framesPerSecondOf(current.Get());
      return (_decodedWidth > 0) && (_decodedHeight > 0);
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
             ((flags & (MF_SOURCE_READERF_ENDOFSTREAM | MF_SOURCE_READERF_ERROR)) != 0))
         {
            return std::nullopt;
         }
         if (!sample)
         {
            continue;  // a gap in the stream, e.g. while the camera starts
         }
         const std::optional<Image> decoded = imageOfSample(sample.Get(), _decodedWidth, _decodedHeight, _stride);
         if (!decoded)
         {
            return std::nullopt;
         }
         return shrunkTo(*decoded, _info.width, _info.height);
      }
   }

private:
   std::unique_ptr<MediaFoundationSession> _session;
   ComPtr<IMFMediaSource> _source;
   ComPtr<IMFSourceReader> _reader;
   VideoInfo _info;
   int _decodedWidth = 0;
   int _decodedHeight = 0;
   INT32 _stride = 0;
};
}  // namespace

std::vector<std::string> listCameras()
{
   const MediaFoundationSession session;
   if (!session.isStarted())
   {
      return {};
   }
   std::vector<std::string> names;
   const CameraList cameras;
   for (int i = 0; i < cameras.count(); ++i)
   {
      names.push_back(friendlyName(cameras.at(i)));
   }
   return names;
}

std::expected<std::unique_ptr<VideoReader>, std::string> openCamera(int index, int longestSide)
{
   auto session = std::make_unique<MediaFoundationSession>();
   if (!session->isStarted())
   {
      return std::unexpected("Windows Media Foundation did not start, so the camera cannot be read.");
   }
   ComPtr<IMFMediaSource> source;
   {
      const CameraList cameras;
      if ((index < 0) || (index >= cameras.count()))
      {
         return std::unexpected("No camera found. Connect one, then open the live camera again.");
      }
      if (FAILED(cameras.at(index)->ActivateObject(IID_PPV_ARGS(&source))))
      {
         return std::unexpected("The camera could not be opened. Another program may be using it.");
      }
   }
   auto camera = std::make_unique<MediaFoundationCamera>(std::move(session), std::move(source));
   if (!camera->start(longestSide))
   {
      return std::unexpected("The camera sends pictures Kinetik cannot read.");
   }
   return camera;
}
