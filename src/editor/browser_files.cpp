#include "editor/browser_files.h"

#include <emscripten/emscripten.h>

#include <algorithm>
#include <chrono>
#include <map>
#include <set>
#include <utility>

#include "io/file_kinds.h"
#include "io/zip_archive.h"

namespace
{
using Clock = std::chrono::steady_clock;

// The work and settings folders are kept in the browser's storage between visits
// (web/browser_storage.js); the others last until the page closes.
const std::filesystem::path workFolder = "/work";
const std::filesystem::path keptSettingsFolder = "/settings";
// The examples built into the page (CMakeLists.txt): what is written into them, such as a GIF of
// the mix preview, is downloaded too.
const std::filesystem::path examplesFolder = "/examples";
const std::vector<std::filesystem::path> watchedFolders{workFolder, examplesFolder};
const std::filesystem::path pickedFolder = "/picked";        // where the page uploads picked files
const std::filesystem::path downloadsFolder = "/downloads";  // zips on their way out
constexpr const char* projectSuffix = ".kinetik.json";
constexpr const char* zipExtension = ".zip";
// A save or export writes several files one after the other; a folder is downloaded once it has
// been unchanged this long.
constexpr auto quietTime = std::chrono::milliseconds(500);

// When a file was last written, and how long it is: what tells a changed file.
struct Stamp
{
   std::filesystem::file_time_type time;
   std::uintmax_t size = 0;
   bool operator==(const Stamp&) const = default;
};

using Stamps = std::map<std::filesystem::path, Stamp>;

std::map<int, std::function<void(const std::vector<std::filesystem::path>&)>> pendingPicks;
std::vector<int> arrivedPicks;
int lastPickId = 0;
Stamps seenFiles;                                                // at the last frame
Stamps offeredFiles;                                             // at their last download, or when they came in
std::map<std::filesystem::path, Clock::time_point> lastChanges;  // by folder in a watched folder
Stamps keptFiles;                                                // in the browser's storage
Stamps unkeptFiles;                                              // in the kept folders, changed since they were kept
Clock::time_point lastUnkeptChange;
bool hasStarted = false;

Stamps filesIn(const std::filesystem::path& folder)
{
   Stamps files;
   std::error_code error;
   for (auto it = std::filesystem::recursive_directory_iterator(folder, error);
        !error && (it != std::filesystem::recursive_directory_iterator());
        it.increment(error))
   {
      if (it->is_regular_file(error))
      {
         files[it->path()] = {it->last_write_time(error), it->file_size(error)};
      }
   }
   return files;
}

bool isInside(const std::filesystem::path& file, const std::filesystem::path& folder)
{
   const std::filesystem::path relative = file.lexically_relative(folder);
   return !relative.empty() && (*relative.begin() != "..");
}

// The folder right below a watched folder that holds `file`: a project, or an example.
std::filesystem::path topFolder(const std::filesystem::path& file)
{
   for (const std::filesystem::path& watched : watchedFolders)
   {
      if (isInside(file, watched))
      {
         return watched / *file.lexically_relative(watched).begin();
      }
   }
   return file.parent_path();
}

std::vector<std::filesystem::path> filesOf(const Stamps& stamps)
{
   std::vector<std::filesystem::path> files;
   for (const auto& [file, stamp] : stamps)
   {
      files.push_back(file);
   }
   return files;
}

// Files that came in, or were there from the start, count as offered, so only what the user changes goes out again.
void acceptAsOffered(const std::filesystem::path& folder)
{
   for (const auto& [file, stamp] : filesIn(folder))
   {
      seenFiles[file] = stamp;
      offeredFiles[file] = stamp;
   }
}
}  // namespace

// clang-format off
EM_JS(void, showFilePicker, (int id, const char* accept, bool isMultiple, const char* folder), {
   const input = document.createElement('input');
   input.type = 'file';
   input.accept = UTF8ToString(accept);
   input.multiple = isMultiple;
   input.style.display = 'none';
   const target = UTF8ToString(folder);
   const done = () => {
      input.remove();
      _browserFilesPicked(id);
   };
   input.oncancel = done;
   input.onchange = async () => {
      FS.mkdirTree(target);
      for (const file of input.files) {
         FS.writeFile(target + '/' + file.name, new Uint8Array(await file.arrayBuffer()));
      }
      done();
   };
   document.body.appendChild(input);
   input.click();
});

EM_JS(void, keepFilesInBrowser, (), { Module.keepFiles(); });

EM_JS(bool, isKeepingFilesInBrowser, (), { return Module.isKeepingFiles(); });

EM_JS(void, downloadFile, (const char* path, const char* name), {
   const link = document.createElement('a');
   link.href = URL.createObjectURL(new Blob([FS.readFile(UTF8ToString(path))]));
   link.download = UTF8ToString(name);
   document.body.appendChild(link);
   link.click();
   link.remove();
   setTimeout(() => URL.revokeObjectURL(link.href), 60000);
});
// clang-format on

// Called by the page once the picked files are in the page's files, or the picker was cancelled.
extern "C" EMSCRIPTEN_KEEPALIVE void browserFilesPicked(int id)
{
   arrivedPicks.push_back(id);
}

namespace
{
// Moves the picked files into a new work folder, unpacks zips there, and hands the files over.
void handOver(int id)
{
   const auto pending = pendingPicks.find(id);
   if (pending == pendingPicks.end())
   {
      return;
   }
   const auto picked = std::move(pending->second);
   pendingPicks.erase(pending);
   const std::filesystem::path staged = pickedFolder / std::to_string(id);
   const std::vector<std::filesystem::path> uploaded = filesOf(filesIn(staged));
   if (uploaded.empty())
   {
      return;
   }
   const std::filesystem::path folder = browser_files::newWorkFolder(uploaded.front().stem().string());
   std::error_code error;
   std::filesystem::create_directories(workFolder, error);
   std::filesystem::rename(staged, folder, error);
   if (error)
   {
      // The work folder is kept in the browser's storage, the picked one is not: a move between them is a copy.
      std::filesystem::copy(staged, folder, std::filesystem::copy_options::recursive, error);
      std::filesystem::remove_all(staged, error);
   }
   std::vector<std::filesystem::path> files;
   for (const std::filesystem::path& upload : uploaded)
   {
      const std::filesystem::path file = folder / upload.filename();
      if (hasFileKind(file, {zipExtension}))
      {
         if (const auto unpacked = extractZip(file, folder))
         {
            std::filesystem::remove(file, error);
            files.insert(files.end(), unpacked->begin(), unpacked->end());
            continue;
         }
      }
      files.push_back(file);  // a zip that cannot be unpacked is opened as it is: the editor says why it fails
   }
   acceptAsOffered(folder);
   if (!files.empty())
   {
      picked(files);
   }
}

void download(const std::filesystem::path& file, const std::string& name)
{
   downloadFile(file.string().c_str(), name.c_str());
}

// Saving downloads the whole folder, so it opens again; an export only what it wrote.
void offer(const std::filesystem::path& folder, const std::vector<std::filesystem::path>& changed)
{
   const bool isSaved = std::ranges::any_of(changed, [](const auto& file) { return file.filename().string().ends_with(projectSuffix); });
   if (!isSaved && (changed.size() == 1))
   {
      download(changed.front(), changed.front().filename().string());
      return;
   }
   const std::string name = folder.filename().string() + (isSaved ? "" : " export") + zipExtension;
   const std::filesystem::path zip = downloadsFolder / name;
   std::error_code error;
   std::filesystem::create_directories(downloadsFolder, error);
   if (writeZip(zip, folder, isSaved ? filesOf(filesIn(folder)) : changed))
   {
      download(zip, name);
   }
   std::filesystem::remove(zip, error);
}

// Writes the kept folders to the browser's storage once they have been quiet for a moment. Runs
// after offerWrittenFiles, which has just looked at the work folder.
void keepChangedFiles(const Clock::time_point now)
{
   Stamps current = filesIn(keptSettingsFolder);
   for (const auto& [file, stamp] : seenFiles)
   {
      if (isInside(file, workFolder))
      {
         current[file] = stamp;
      }
   }
   if (current != unkeptFiles)
   {
      unkeptFiles = current;
      lastUnkeptChange = now;
   }
   if ((unkeptFiles != keptFiles) && (now - lastUnkeptChange >= quietTime))
   {
      keepFilesInBrowser();
      keptFiles = unkeptFiles;
   }
}

void offerWrittenFiles(bool isBusy, const Clock::time_point now)
{
   Stamps current;
   for (const std::filesystem::path& watched : watchedFolders)
   {
      current.merge(filesIn(watched));
   }
   for (const auto& [file, stamp] : current)
   {
      const auto seen = seenFiles.find(file);
      if ((seen == seenFiles.end()) || (seen->second != stamp))
      {
         lastChanges[topFolder(file)] = now;
      }
   }
   seenFiles = std::move(current);
   if (isBusy)
   {
      return;
   }
   for (auto it = lastChanges.begin(); it != lastChanges.end();)
   {
      if (now - it->second < quietTime)
      {
         ++it;
         continue;
      }
      const std::filesystem::path folder = it->first;
      it = lastChanges.erase(it);
      std::vector<std::filesystem::path> changed;
      for (const auto& [file, stamp] : filesIn(folder))
      {
         if (offeredFiles[file] != stamp)
         {
            changed.push_back(file);
            offeredFiles[file] = stamp;
         }
      }
      if (!changed.empty())
      {
         offer(folder, changed);
      }
   }
}
}  // namespace

namespace browser_files
{
void pickFiles(const std::string& accept, bool isMultiple, std::function<void(const std::vector<std::filesystem::path>&)> picked)
{
   const int id = ++lastPickId;
   pendingPicks[id] = std::move(picked);
   const std::string staged = (pickedFolder / std::to_string(id)).string();
   showFilePicker(id, accept.c_str(), isMultiple, staged.c_str());
}

std::filesystem::path newWorkFolder(const std::string& name)
{
   const std::string base = name.empty() ? std::string("kinetik") : name;
   std::filesystem::path folder = workFolder / base;
   for (int copy = 2; std::filesystem::exists(folder); ++copy)
   {
      folder = workFolder / (base + "-" + std::to_string(copy));
   }
   return folder;
}

const std::filesystem::path& settingsFolder()
{
   return keptSettingsFolder;
}

bool isInWorkFolder(const std::filesystem::path& file)
{
   return isInside(file, workFolder);
}

void writeWithoutDownload(const std::function<void()>& write)
{
   const Stamps before = filesIn(workFolder);
   write();
   for (const auto& [file, stamp] : filesIn(workFolder))
   {
      const auto old = before.find(file);
      if ((old == before.end()) || (old->second != stamp))
      {
         offeredFiles[file] = stamp;
      }
   }
}

void removeWork()
{
   std::error_code error;
   for (const auto& entry : std::filesystem::directory_iterator(workFolder, error))
   {
      std::filesystem::remove_all(entry.path(), error);
   }
}

bool hasUnkeptFiles()
{
   return (unkeptFiles != keptFiles) || isKeepingFilesInBrowser();
}

void update(bool isBusy)
{
   if (!hasStarted)
   {
      // What was kept from the last visit is already downloaded, or was never meant to be.
      acceptAsOffered(examplesFolder);
      acceptAsOffered(workFolder);
      keptFiles = filesIn(workFolder);
      keptFiles.merge(filesIn(keptSettingsFolder));
      unkeptFiles = keptFiles;
      hasStarted = true;
   }
   for (const int id : std::exchange(arrivedPicks, {}))
   {
      handOver(id);
   }
   const Clock::time_point now = Clock::now();
   offerWrittenFiles(isBusy, now);
   keepChangedFiles(now);
}
}  // namespace browser_files
