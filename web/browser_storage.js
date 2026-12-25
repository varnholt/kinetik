// Keeps the page's work between visits (src/editor/browser_session.cpp). The folders below live
// in the browser's IndexedDB: they are read before Kinetik starts and written back whenever the
// page asks for it. Without IndexedDB (storage turned off) they stay in memory for this visit and
// Kinetik says so.
Module['preRun'] = Module['preRun'] || [];
Module['preRun'].push(function () {
  var keptFolders = ['/work', '/settings'];
  var keeping = false;
  var isKeepingAgain = false;
  Module.keptFilesError = '';
  Module.hasUnkeptWork = false;

  keptFolders.forEach(function (folder) {
    FS.mkdir(folder);
    FS.mount(IDBFS, {}, folder);
  });

  // Writes the folders back. A request while a write runs is done once that write has ended.
  Module.keepFiles = function () {
    if (keeping) {
      isKeepingAgain = true;
      return;
    }
    keeping = true;
    FS.syncfs(false, function (error) {
      keeping = false;
      if (error) {
        Module.keptFilesError = String(error);
      }
      if (isKeepingAgain) {
        isKeepingAgain = false;
        Module.keepFiles();
      }
    });
  };
  Module.isKeepingFiles = function () {
    return keeping;
  };

  // Leaving while changes are not kept yet asks first; the browser words the question itself.
  window.addEventListener('beforeunload', function (event) {
    if (Module.hasUnkeptWork || keeping) {
      event.preventDefault();
      event.returnValue = '';
    }
  });

  // Asks the browser not to clear the folders when the disk runs low.
  if (navigator.storage && navigator.storage.persist) {
    navigator.storage.persist();
  }

  addRunDependency('kept-files');
  try {
    FS.syncfs(true, function (error) {
      if (error) {
        Module.keptFilesError = String(error);
      }
      removeRunDependency('kept-files');
    });
  } catch (error) {
    Module.keptFilesError = String(error);
    removeRunDependency('kept-files');
  }
});
