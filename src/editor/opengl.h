#pragma once

// The one place that knows how each platform gets OpenGL: the header, and the context the editor
// asks for. Include it before GLFW, which then leaves the OpenGL header to this file.

#if defined(__APPLE__)
#define GL_SILENCE_DEPRECATION
#include <OpenGL/gl3.h>
#else
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif
#include <GL/gl.h>
#endif

#define GLFW_INCLUDE_NONE

namespace opengl
{
#if defined(__APPLE__)
// macOS only offers a forward-compatible core profile, from OpenGL 3.2 on.
constexpr int contextMajorVersion = 3;
constexpr int contextMinorVersion = 2;
constexpr bool isCoreProfile = true;
constexpr const char* shaderVersion = "#version 150";
#else
constexpr int contextMajorVersion = 3;
constexpr int contextMinorVersion = 0;
constexpr bool isCoreProfile = false;
constexpr const char* shaderVersion = "#version 130";
#endif
}  // namespace opengl
