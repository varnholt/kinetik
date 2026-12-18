#pragma once

#include <string>
#include <vector>

#include "core/image.h"
#include "io/project_settings.h"

// Packs part images into texture pages, as game runtimes load them, and writes Spine's .atlas
// text that tells a runtime where each part sits.

// One part image in a page.
struct AtlasRegion
{
   std::string name;
   int page = 0;
   int x = 0;  // top-left corner in the page
   int y = 0;
   int width = 0;  // the trimmed image, before any turn
   int height = 0;
   int trimmedLeft = 0;
   int trimmedBottom = 0;
   int originalWidth = 0;
   int originalHeight = 0;
   bool isRotated = false;  // stored a quarter turn counter-clockwise, as Spine expects

   // The pixels the region covers in its page.
   int pageWidth() const
   {
      return isRotated ? height : width;
   }

   int pageHeight() const
   {
      return isRotated ? width : height;
   }
};

struct TextureAtlas
{
   std::vector<Image> pages;
   std::vector<AtlasRegion> regions;
};

struct NamedImage
{
   std::string name;
   const Image* image = nullptr;
   // A mesh's triangles may reach into the transparent border, so its picture keeps it whole:
   // trimmed, a runtime would draw the neighbouring parts there.
   bool mayTrim = true;
};

// Packs `images` into as few pages as the settings allow. An image larger than a page gets a page
// of its own.
TextureAtlas packAtlas(const std::vector<NamedImage>& images, const AtlasSettings& settings);

// The atlas in Spine's text format; `pageFiles` names the image file of each page.
std::string atlasText(const TextureAtlas& atlas, const std::vector<std::string>& pageFiles);
