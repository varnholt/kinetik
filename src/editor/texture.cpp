#include "editor/texture.h"

#ifdef _WIN32
#include <windows.h>
#endif
#include <GL/gl.h>

#include <utility>

namespace
{
// Not declared by the OpenGL 1.1 headers that ship with Windows.
constexpr GLint clampToEdge = 0x812F;
}  // namespace

Texture::Texture(Filter filter) : _filter(filter)
{
}

Texture::~Texture()
{
   release();
}

Texture::Texture(Texture&& other) noexcept
    : _filter(other._filter), _handle(std::exchange(other._handle, 0)), _width(other._width), _height(other._height)
{
}

Texture& Texture::operator=(Texture&& other) noexcept
{
   if (this != &other)
   {
      release();
      _filter = other._filter;
      _handle = std::exchange(other._handle, 0);
      _width = other._width;
      _height = other._height;
   }
   return *this;
}

void Texture::release()
{
   if (_handle != 0)
   {
      const GLuint handle = _handle;
      glDeleteTextures(1, &handle);
      _handle = 0;
   }
}

void Texture::upload(const Image& image)
{
   if (_handle == 0)
   {
      GLuint handle = 0;
      glGenTextures(1, &handle);
      _handle = handle;
   }
   glBindTexture(GL_TEXTURE_2D, _handle);
   const GLint filter = (_filter == Filter::Pixelated) ? GL_NEAREST : GL_LINEAR;
   glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
   glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
   glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, clampToEdge);
   glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, clampToEdge);
   glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
   glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, image.width, image.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, image.pixels.data());
   _width = image.width;
   _height = image.height;
}

ImTextureID Texture::id() const
{
   return static_cast<ImTextureID>(_handle);
}
