#pragma once

#include <cstdint>

#include <imgui.h>

#include "core/image.h"

// An OpenGL texture holding one image, for drawing with ImGui.
class Texture
{
public:
   enum class Filter
   {
      Smooth,
      Pixelated
   };

   explicit Texture(Filter filter = Filter::Smooth);
   ~Texture();
   Texture(const Texture&) = delete;
   Texture& operator=(const Texture&) = delete;
   Texture(Texture&& other) noexcept;
   Texture& operator=(Texture&& other) noexcept;

   void upload(const Image& image);

   ImTextureID id() const;

   int width() const
   {
      return _width;
   }

   int height() const
   {
      return _height;
   }

   bool isEmpty() const
   {
      return (_handle == 0) || (_width == 0);
   }

private:
   void release();

   Filter _filter;
   uint32_t _handle = 0;
   int _width = 0;
   int _height = 0;
};
