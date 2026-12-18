#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

class Editor;

// Something that brings content in from files: a project, the layers of a drawing, a video to
// take motion from, images to add as parts. Opening, dropping files on the window and the File
// menu find the importer by the kind of file.
struct Importer
{
   std::string name;
   std::vector<std::string> fileKinds;  // extensions in lower case, with the dot: ".psd"
   bool needsProject = false;           // brings content into an open project only
   bool takesManyFiles = false;         // files dropped together come in together; a folder stands for its files
   std::function<void(Editor& editor, const std::vector<std::filesystem::path>& files)> import;
   std::string fileMenuCommand;  // the command that asks for such files, listed in the File menu; empty: none
   std::string startButton;      // a button on the start screen that runs the command; empty: none
   std::string startTooltip;
   std::function<bool()> isAvailable;  // false while it cannot run, e.g. its plugin is off; empty: always

   // True when it is available and the file is one of its kinds.
   bool reads(const std::filesystem::path& file) const;
};

class ImporterRegistry
{
public:
   void add(Importer importer);

   const std::vector<Importer>& all() const
   {
      return _importers;
   }

   // The importer for one file opened on its own, or null.
   const Importer* forFile(const std::filesystem::path& file, bool hasProject) const;

private:
   std::vector<Importer> _importers;
};

// The images that become parts: PNG.
const std::vector<std::string>& partImageKinds();

// True when the extension of `file` is one of `kinds` (lower case, with the dot), in any case.
bool hasFileKind(const std::filesystem::path& file, const std::vector<std::string>& kinds);

// The files among `files` of one of `kinds`; a folder stands for those files in it, in name order.
std::vector<std::filesystem::path> filesOfKinds(const std::vector<std::filesystem::path>& files, const std::vector<std::string>& kinds);
