#include "editor/fallback_letters.h"

#include <imgui.h>
#include <imgui_internal.h>  // ImFontLoader, for the browser page's stand-in

#include <cstddef>

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>

#include <cstdint>
#include <optional>
#include <vector>

#include "io/file_bytes.h"
#else
extern const unsigned char japaneseFont[];
extern const std::size_t japaneseFont_size;
#endif

namespace
{
void mergeFont(const unsigned char* data, std::size_t size, float pixels)
{
   ImFontConfig letters;
   letters.MergeMode = true;
   letters.FontDataOwnedByAtlas = false;
   ImGui::GetIO().Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(data), static_cast<int>(size), pixels, &letters);
}

#ifdef __EMSCRIPTEN__
// Next to the page, as the CI job and `cmake --build` place it.
constexpr const char* fontUrl = "NotoSansJP-Subset.otf";
constexpr const char* downloadedFile = "/tmp/NotoSansJP-Subset.otf";

enum class Download
{
   NotStarted,
   Running,
   Failed,  // the letters stay "?", as they were before the font existed
   Done,
};

Download download = Download::NotStarted;
bool hasUnusedArrival = false;
std::vector<uint8_t> fontBytes;

// The blocks the bundled subset covers: CJK punctuation, kana, kanji, full-width forms.
bool isJapaneseLetter(ImWchar codepoint)
{
   return ((codepoint >= 0x3000) && (codepoint <= 0x30FF)) || ((codepoint >= 0x31F0) && (codepoint <= 0x31FF)) ||
          ((codepoint >= 0x4E00) && (codepoint <= 0x9FFF)) || ((codepoint >= 0xFF00) && (codepoint <= 0xFFEF));
}

void onDownloaded(const char* file)
{
   const std::optional<std::vector<uint8_t>> bytes = readFileBytes(file);
   download = bytes ? Download::Done : Download::Failed;
   if (bytes)
   {
      fontBytes = *bytes;
      hasUnusedArrival = true;
   }
}

void onDownloadFailed(const char*)
{
   download = Download::Failed;
}

// Asked for every letter the earlier fonts lack. It never draws one itself: the first Japanese
// letter starts the download, and the letter shows as "?" until the font is there.
bool loadNoGlyph(ImFontAtlas*, ImFontConfig*, ImFontBaked*, void*, ImWchar codepoint, ImFontGlyph*, float*)
{
   if ((download == Download::NotStarted) && isJapaneseLetter(codepoint))
   {
      download = Download::Running;
      emscripten_async_wget(fontUrl, downloadedFile, onDownloaded, onDownloadFailed);
   }
   return false;
}

const ImFontLoader& downloadStarter()
{
   static const ImFontLoader loader = []
   {
      ImFontLoader result;
      result.Name = "fallback letters, downloaded when needed";
      result.FontBakedLoadGlyph = loadNoGlyph;
      return result;
   }();
   return loader;
}
#endif
}  // namespace

void mergeFallbackLetters(float pixels)
{
#ifdef __EMSCRIPTEN__
   if (download != Download::Done)
   {
      ImFontConfig standIn;
      standIn.MergeMode = true;
      standIn.SizePixels = pixels;
      standIn.FontLoader = &downloadStarter();
      ImGui::GetIO().Fonts->AddFont(&standIn);
      return;
   }
   mergeFont(fontBytes.data(), fontBytes.size(), pixels);
#else
   mergeFont(japaneseFont, japaneseFont_size, pixels);
#endif
}

bool takeFallbackFontArrival()
{
#ifdef __EMSCRIPTEN__
   const bool hasArrived = hasUnusedArrival;
   hasUnusedArrival = false;
   return hasArrived;
#else
   return false;
#endif
}
