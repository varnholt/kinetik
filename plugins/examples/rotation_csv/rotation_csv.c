/* A compiled add-on that brings in rotation keys from a spreadsheet or another tool.
 *
 * - An importer for .csv files with one key per line: animation,bone,frame,degrees
 *   (lines that do not read like that, such as a header, are skipped).
 * - A command, "Import rotation CSV again", that reads the last file again after it changed.
 * - A panel, "Rotation CSV", showing what the last import did, with the same button.
 *
 * Each import is one undo step. Build it as a shared library with plugin_api.h on the include
 * path, and put the library into a plugins folder. */
#include <stdio.h>
#include <string.h>

#include "plugin_api.h"

static const PluginHostApi* host = NULL;
static char lastFile[1024] = "";
static int keyCount = 0;
static int skippedCount = 0;

/* Sets the key of every line of `lastFile`; runs inside host->edit. */
static void setKeys(void* userData)
{
   FILE* file = fopen(lastFile, "r");
   char line[512];
   (void)userData;
   keyCount = 0;
   skippedCount = 0;
   if (file == NULL)
   {
      host->log(host->host, "rotation_csv: cannot read the file");
      return;
   }
   while (fgets(line, sizeof(line), file) != NULL)
   {
      char animation[128];
      char bone[128];
      int frame = 0;
      double degrees = 0;
      const int isKey = sscanf(line, " %127[^,],%127[^,],%d,%lf", animation, bone, &frame, &degrees) == 4;
      if (isKey && host->setRotate(host->host, animation, bone, frame, degrees))
      {
         ++keyCount;
      }
      else
      {
         ++skippedCount;
      }
   }
   fclose(file);
}

static void importAgain(void* userData)
{
   char status[256];
   (void)userData;
   if (lastFile[0] == '\0')
   {
      host->showStatus(host->host, "Import a rotation CSV first");
      return;
   }
   host->edit(host->host, "import rotation csv", setKeys, NULL);
   snprintf(status, sizeof(status), "Rotation CSV: %d keys set, %d lines skipped", keyCount, skippedCount);
   host->showStatus(host->host, status);
}

static void import(void* userData, const char* const* files, int fileCount)
{
   if (fileCount < 1)
   {
      return;
   }
   snprintf(lastFile, sizeof(lastFile), "%s", files[0]);
   importAgain(userData);
}

static void drawPanel(void* userData, PluginPanelUi* ui)
{
   char text[256];
   (void)userData;
   if (lastFile[0] == '\0')
   {
      host->uiLabel(ui, "Drop a .csv file with lines animation,bone,frame,degrees.");
      return;
   }
   snprintf(text, sizeof(text), "Keys set: %d", keyCount);
   host->uiLabel(ui, text);
   snprintf(text, sizeof(text), "Lines skipped: %d", skippedCount);
   host->uiLabel(ui, text);
   if (host->uiButton(ui, "Import again"))
   {
      importAgain(NULL);
   }
}

PLUGIN_EXPORT uint32_t plugin_api_version(void)
{
   return PLUGIN_API_VERSION;
}

PLUGIN_EXPORT int plugin_load(const PluginHostApi* api)
{
   static const char* const fileKinds[] = {".csv", NULL};
   PluginImporterSpec importer = {0};
   PluginCommandSpec command = {0};
   PluginPanelSpec panel = {0};
   host = api;

   importer.name = "Rotation keys (CSV)";
   importer.fileKinds = fileKinds;
   importer.import = import;
   api->addImporter(api->host, &importer);

   command.name = "Import rotation CSV again";
   command.menu = "Animation";
   command.run = importAgain;
   api->addCommand(api->host, &command);

   panel.title = "Rotation CSV";
   panel.draw = drawPanel;
   api->addPanel(api->host, &panel);
   return 1;
}
