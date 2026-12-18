/* A compiled add-on: an export format writing how many sprites each animation has, one line per
 * animation in sprite_count/<animation>.txt. Build it as a shared library with plugin_api.h on the
 * include path, and put the library into a plugins folder. */
#include <stdio.h>

#include "plugin_api.h"

static const PluginHostApi* host = NULL;

static void exportAnimation(void* userData, PluginExportJob* job, const char* animation)
{
   char path[512];
   char text[512];
   (void)userData;
   snprintf(path, sizeof(path), "sprite_count/%s.txt", animation);
   snprintf(text, sizeof(text), "%s: %d sprites\n", animation, host->jobSpriteCount(job, animation));
   if (!host->jobWriteText(job, path, text))
   {
      host->jobError(job, "sprite_count: cannot write the file");
   }
}

PLUGIN_EXPORT uint32_t plugin_api_version(void)
{
   return PLUGIN_API_VERSION;
}

PLUGIN_EXPORT int plugin_load(const PluginHostApi* api)
{
   PluginExportFormat exporter = {0};
   host = api;
   exporter.id = "sprite_count";
   exporter.label = "Sprite count (text)";
   exporter.fileKind = ".txt";
   exporter.exportAnimation = exportAnimation;
   api->addExporter(api->host, &exporter);
   api->log(api->host, "sprite_count ready");
   return 1;
}
