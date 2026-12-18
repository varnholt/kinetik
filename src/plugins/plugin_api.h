/* The interface between the program and a compiled add-on (a .dll, .so or .dylib).
 *
 * Plain C, so an add-on can be written in C, C++, Rust or anything else that speaks C, with any
 * compiler. Nothing but C types crosses it: numbers, zero-terminated UTF-8 strings and opaque
 * handles. Strings handed to the add-on are valid only during the call.
 *
 * An add-on exports two functions:
 *
 *    PLUGIN_EXPORT uint32_t plugin_api_version(void);    return PLUGIN_API_VERSION
 *    PLUGIN_EXPORT int plugin_load(const PluginHostApi* host);   nonzero: loaded
 *
 * The program loads an add-on only when plugin_api_version() returns the version it speaks; any
 * other add-on is refused with a message, never called. In plugin_load the add-on registers what
 * it offers through `host`; it may keep `host` for as long as it stays loaded.
 *
 * Rules that keep this stable across versions: functions are only ever added at the end of
 * PluginHostApi; a changed meaning or a removed function raises PLUGIN_API_VERSION.
 */
#ifndef PLUGIN_API_H
#define PLUGIN_API_H

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define PLUGIN_API_VERSION 1u

#if defined(_WIN32)
#define PLUGIN_EXPORT __declspec(dllexport)
#else
#define PLUGIN_EXPORT __attribute__((visibility("default")))
#endif

   /* One export of one skin: where files go and what is rendered. Valid during an export callback. */
   typedef struct PluginExportJob PluginExportJob;

   /* An export format, shown as a checkbox in the export dialog and usable from the command line. */
   typedef struct PluginExportFormat
   {
      const char* id;       /* short and stable, for scripts: "frame_count" */
      const char* label;    /* what the export dialog shows */
      const char* fileKind; /* the extension written, like ".txt" */
      void* userData;       /* handed back to the callbacks */
      /* Writes what belongs to the whole skin; may be null. */
      void (*exportSkin)(void* userData, PluginExportJob* job);
      /* Writes what belongs to one animation; may be null. */
      void (*exportAnimation)(void* userData, PluginExportJob* job, const char* animation);
   } PluginExportFormat;

   typedef struct PluginHostApi
   {
      uint32_t apiVersion; /* PLUGIN_API_VERSION of the program */
      void* host;          /* the first argument of every function below */

      /* A message shown with the add-on in the Plugins panel. */
      void (*log)(void* host, const char* message);
      /* Registers an export format; the strings are copied. */
      void (*addExporter)(void* host, const PluginExportFormat* format);

      /* --- during an export --- */
      /* The folder the export writes to. */
      const char* (*jobFolder)(PluginExportJob* job);
      /* The number of sprites of an animation, after merging identical frames; 0 for none. */
      int (*jobSpriteCount)(PluginExportJob* job, const char* animation);
      /* How long a sprite shows, in milliseconds. */
      int (*jobSpriteDuration)(PluginExportJob* job, const char* animation, int sprite);
      /* Writes a sprite as a PNG, `relativePath` inside the export folder; nonzero: written. */
      int (*jobWriteSprite)(PluginExportJob* job, const char* animation, int sprite, const char* relativePath);
      /* Writes text, `relativePath` inside the export folder; nonzero: written. */
      int (*jobWriteText)(PluginExportJob* job, const char* relativePath, const char* text);
      /* Reports a failure; the export goes on with the other formats. */
      void (*jobError)(PluginExportJob* job, const char* message);
   } PluginHostApi;

   typedef uint32_t (*PluginApiVersionFunction)(void);
   typedef int (*PluginLoadFunction)(const PluginHostApi* host);

#ifdef __cplusplus
}
#endif

#endif
