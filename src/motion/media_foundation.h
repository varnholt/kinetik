#pragma once

#include <windows.h>

#include <mfapi.h>
#include <mfidl.h>

#include <optional>

#include "core/image.h"

// What reading a video file and reading a camera with Windows Media Foundation share.

// Media Foundation and COM stay started while a session lives.
class MediaFoundationSession
{
public:
   MediaFoundationSession();
   ~MediaFoundationSession();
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

// The picture of a sample decoded to RGB32: `stride` bytes per row, bottom row first when negative.
std::optional<Image> imageOfSample(IMFSample* sample, int width, int height, INT32 stride);
