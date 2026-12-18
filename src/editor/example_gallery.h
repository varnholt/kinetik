#pragma once

#include <filesystem>
#include <future>
#include <string>
#include <vector>

#include "editor/texture.h"
#include "io/examples.h"

// Where the editor looks for examples: next to the program, and in the source tree for a build
// run from there.
std::vector<std::filesystem::path> defaultExampleFolders();

// The name people see: "Player" for the folder "player".
std::string exampleTitle(const Example& example);

// The examples that ship with Kinetik as the start screen shows them: a tile with a picture and
// the name of each. The pictures are drawn on threads of their own the first time the tiles show,
// then kept.
class ExampleGallery
{
public:
   explicit ExampleGallery(std::vector<Example> examples);

   const std::vector<Example>& examples() const
   {
      return _examples;
   }

   // Draws the tiles in rows `width` wide; returns the example clicked, or nothing.
   const Example* drawTiles(float width);

   // The height drawTiles takes at this width.
   float tilesHeight(float width) const;

private:
   struct Thumbnail
   {
      std::future<Image> render;
      Texture texture;
   };

   void startRenders(int size);
   const Texture* thumbnail(size_t index);
   int tilesPerRow(float width) const;

   std::vector<Example> _examples;
   std::vector<Thumbnail> _thumbnails;  // empty until the tiles first show
};
