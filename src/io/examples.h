#pragma once

#include <expected>
#include <filesystem>
#include <string>
#include <vector>

#include "core/image.h"

// The sample characters that ship with Kinetik: each folder in an examples folder that holds a
// project file is one example. A new example needs no code, only its folder.
struct Example
{
   std::string name;                   // the folder's name, e.g. "player"
   std::filesystem::path folder;       // everything of the example: skeleton, parts, palette
   std::filesystem::path projectFile;  // its .kinetik.json, in the folder or a folder below
   std::filesystem::path preview;      // its preview.png; empty when it has none
};

// The examples in these folders, by name; of two with the same name, the one in the earlier
// folder. Folders that do not exist are skipped.
std::vector<Example> findExamples(const std::vector<std::filesystem::path>& examplesFolders);

// Copies all files of the example into `folder`, which must not exist yet or be empty, so a copy
// never mixes with other files. Returns the project file of the copy.
std::expected<std::filesystem::path, std::string> copyExample(const Example& example, const std::filesystem::path& folder);

// A picture of the example at most `size` pixels wide and high: its preview.png, else its setup
// pose drawn to fit. Empty when it cannot be read.
Image exampleThumbnail(const Example& example, int size);
