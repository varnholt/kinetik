#pragma once

#include <filesystem>
#include <string_view>

// The path named by UTF-8 text, as GLFW, the command line and the environment hand it over. A plain
// std::filesystem::path(text) would read the text in the system's code page on Windows.
inline std::filesystem::path utf8Path(std::string_view text)
{
   return std::filesystem::path(std::u8string_view(reinterpret_cast<const char8_t*>(text.data()), text.size()));
}
