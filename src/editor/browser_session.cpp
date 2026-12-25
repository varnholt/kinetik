#include "editor/browser_session.h"

#include <emscripten/emscripten.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include "editor/browser_files.h"
#include "editor/editor.h"

namespace
{
using Clock = std::chrono::steady_clock;

constexpr const char* openProjectFileName = "open_project.txt";
// How long editing pauses before the project is saved: not in the middle of a drag or a word.
constexpr auto editingPause = std::chrono::milliseconds(1500);
constexpr const char* forgetCommand = "Forget the work kept in this browser";

uint64_t lastRevision = 0;
Clock::time_point lastEdit;
std::filesystem::path rememberedProject;
bool wasWorkUnkept = false;
bool isForgotten = false;  // the page reloads in a moment and must not save again

std::filesystem::path openProjectRecord()
{
   return browser_files::settingsFolder() / openProjectFileName;
}

// The open project if it lives in the page's work folder; examples come with the page anyway.
std::filesystem::path workProjectOf(Editor& editor)
{
   if (!editor.hasProject() || !browser_files::isInWorkFolder(editor.project().projectFile()))
   {
      return {};
   }
   return editor.project().projectFile();
}

void rememberOpenProject(Editor& editor)
{
   const std::filesystem::path project = workProjectOf(editor);
   if (project == rememberedProject)
   {
      return;
   }
   rememberedProject = project;
   std::error_code error;
   if (project.empty())
   {
      std::filesystem::remove(openProjectRecord(), error);
      return;
   }
   std::ofstream(openProjectRecord()) << project.string() << '\n';
}

std::filesystem::path lastOpenProject()
{
   std::ifstream in(openProjectRecord());
   std::string line;
   std::getline(in, line);
   return line;
}
}  // namespace

// clang-format off
EM_JS(char*, keptFilesError, (), {
   return Module.keptFilesError ? stringToNewUTF8(Module.keptFilesError) : 0;
});

EM_JS(void, setWorkUnkept, (bool isUnkept), { Module.hasUnkeptWork = isUnkept; });

EM_JS(bool, isForgettingConfirmed, (), {
   return window.confirm('Forget every project kept in this browser? Copies you downloaded stay on your computer.');
});

// Reloads once the emptied folders are written to the browser's storage.
EM_JS(void, keepFilesAndReload, (), {
   Module.hasUnkeptWork = false;
   Module.keepFiles();
   const reloadWhenKept = () => {
      if (Module.isKeepingFiles()) {
         setTimeout(reloadWhenKept, 50);
      } else {
         window.location.reload();
      }
   };
   reloadWhenKept();
});
// clang-format on

namespace
{
void forgetKeptWork(Editor& editor)
{
   if (!isForgettingConfirmed())
   {
      return;
   }
   isForgotten = true;
   browser_files::removeWork();
   std::error_code error;
   std::filesystem::remove(openProjectRecord(), error);
   editor.clearRecentFiles();
   keepFilesAndReload();
}
}  // namespace

namespace browser_session
{
void restore(Editor& editor)
{
   lastRevision = editor.revision();
   if (char* error = keptFilesError())
   {
      const std::string reason = error;
      std::free(error);
      if (!reason.empty())
      {
         editor.showError("This browser does not keep files (" + reason + "): your work is gone after a reload, so save it often");
         return;
      }
   }
   const std::filesystem::path project = lastOpenProject();
   std::error_code error;
   if (project.empty() || !std::filesystem::exists(project, error))
   {
      return;
   }
   editor.openProject(project);
   if (editor.hasProject())
   {
      editor.showStatus(
         "Restored " + project.filename().string() + " from your last visit: this browser keeps your work, Save downloads a copy"
      );
   }
   lastRevision = editor.revision();
}

void addCommands(Editor& editor)
{
   editor.addCommand(forgetCommand, "", 0, [&editor] { forgetKeptWork(editor); }, [] { return true; });
   editor.mainMenu().addSeparator("File");
   editor.mainMenu().addItem("File", forgetCommand);
}

void update(Editor& editor)
{
   if (isForgotten)
   {
      return;
   }
   const Clock::time_point now = Clock::now();
   if (editor.revision() != lastRevision)
   {
      lastRevision = editor.revision();
      lastEdit = now;
   }
   if (editor.hasUnsavedChanges() && !editor.isExporting() && (now - lastEdit >= editingPause))
   {
      browser_files::writeWithoutDownload([&editor] { editor.saveQuietly(); });
      lastEdit = now;  // when saving failed, the next try waits as long
   }
   rememberOpenProject(editor);
   const bool isWorkUnkept = editor.hasUnsavedChanges() || browser_files::hasUnkeptFiles();
   if (isWorkUnkept != wasWorkUnkept)
   {
      setWorkUnkept(isWorkUnkept);
      wasWorkUnkept = isWorkUnkept;
   }
}
}  // namespace browser_session
