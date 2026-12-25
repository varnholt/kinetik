#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

// Files in the browser page. A page cannot reach the user's disk, so files come in through the
// browser's file picker and go out as downloads. Everything the user works on lives in folders
// under a work folder in the page's own (memory) file system:
// - picked files are uploaded into a new folder there; a picked zip archive is unpacked in it;
// - a file written there, or into an example built into the page, is downloaded once its folder
//   has been quiet for a moment. When the project file is among the changes (saving), the whole
//   folder is downloaded as one zip, which opens again in the page; otherwise the changed file,
//   or a zip of the changed files (exports).
// The work folder and a settings folder are kept in the browser's storage (web/browser_storage.js):
// they are written there once they have been quiet for a moment, and are back on the next visit.
namespace browser_files
{
// Shows the browser's file picker for files of the `accept` kinds (".png,.psd"); the files
// arrive in `picked` a few frames later, already in a new folder of the page's files.
void pickFiles(const std::string& accept, bool isMultiple, std::function<void(const std::vector<std::filesystem::path>&)> picked);

// A folder named after `name` in the work folder that does not exist yet.
std::filesystem::path newWorkFolder(const std::string& name);

// The editor's settings folder, kept in the browser's storage: the panel layout and the open project.
const std::filesystem::path& settingsFolder();

bool isInWorkFolder(const std::filesystem::path& file);

// Runs `write`; what it writes into the work folder is kept in the browser but not downloaded.
void writeWithoutDownload(const std::function<void()>& write);

// Removes every project and file in the work folder.
void removeWork();

// Whether files changed since they were last written to the browser's storage.
bool hasUnkeptFiles();

// Hands picked files over, downloads written ones and keeps changed ones in the browser's storage;
// called once per frame. While `isBusy` (an export runs), written files wait.
void update(bool isBusy);
}  // namespace browser_files
