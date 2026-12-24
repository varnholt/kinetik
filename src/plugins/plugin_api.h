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
 * The program loads an add-on when plugin_api_version() returns a version from
 * PLUGIN_API_OLDEST_VERSION to the PLUGIN_API_VERSION it speaks; any other add-on is refused with a
 * message, never called. In plugin_load the add-on registers what it offers through `host`; it
 * may keep `host` for as long as it stays loaded.
 *
 * Rules that keep this stable across versions: functions are only ever added at the end of
 * PluginHostApi, and adding some raises PLUGIN_API_VERSION, so an add-on that uses them is refused
 * by an older program instead of calling past the end of its PluginHostApi. A changed meaning or
 * a removed function raises PLUGIN_API_OLDEST_VERSION too.
 *
 * Version 1: export formats and logging. Version 2: commands, importers, panels with widgets, and
 * reading and changing the open project (undoable, inside `edit`).
 */
#ifndef PLUGIN_API_H
#define PLUGIN_API_H

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define PLUGIN_API_VERSION 2u
#define PLUGIN_API_OLDEST_VERSION 1u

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

   /* A command, listed in the command palette and maybe in a menu, with a shortcut. Since version 2. */
   typedef struct PluginCommandSpec
   {
      const char* name;     /* what the palette shows: "Mirror animation" */
      const char* shortcut; /* like "Ctrl+Shift+M"; null: none */
      const char* menu;     /* the menu it is listed in, like "Animation"; null: the palette only */
      const char* context;  /* "everywhere" (also null), "rig" or "animating" */
      void* userData;       /* handed back to run */
      void (*run)(void* userData);
   } PluginCommandSpec;

   /* A kind of file the add-on reads; opening or dropping such a file calls `import`. Since version 2. */
   typedef struct PluginImporterSpec
   {
      const char* name;
      const char* const* fileKinds; /* lower case, with the dot: {".csv", ".tsv", NULL}, ended by null */
      void* userData;
      /* `files` holds `fileCount` paths, UTF-8. */
      void (*import)(void* userData, const char* const* files, int fileCount);
   } PluginImporterSpec;

   /* The widgets of a panel while it draws. Valid during a draw callback. */
   typedef struct PluginPanelUi PluginPanelUi;

   /* A small window the add-on draws with the ui functions below, every frame. Since version 2. */
   typedef struct PluginPanelSpec
   {
      const char* title;
      void* userData;
      void (*draw)(void* userData, PluginPanelUi* ui);
   } PluginPanelSpec;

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

      /* ===== version 2 ===== */
      /* Registers a command, an importer or a panel; the strings are copied. In the editor only:
       * the command line ignores them. */
      void (*addCommand)(void* host, const PluginCommandSpec* command);
      void (*addImporter)(void* host, const PluginImporterSpec* importer);
      void (*addPanel)(void* host, const PluginPanelSpec* panel);

      /* --- while a panel draws --- */
      void (*uiLabel)(PluginPanelUi* ui, const char* text);
      /* Nonzero when clicked. */
      int (*uiButton)(PluginPanelUi* ui, const char* text);
      /* These change `value` or `text` in place and return nonzero when the user changed it. */
      int (*uiSlider)(PluginPanelUi* ui, const char* label, double* value, double min, double max);
      int (*uiCheckbox)(PluginPanelUi* ui, const char* label, int* value);
      /* `text` is a buffer of `size` bytes holding zero-terminated UTF-8. */
      int (*uiTextField)(PluginPanelUi* ui, const char* label, char* text, int size);
      /* A PNG file, `width` pixels wide (0: its own width). */
      void (*uiImage)(PluginPanelUi* ui, const char* pngFile, double width);

      /* --- the editor --- */
      /* A message in the status bar (and with the add-on in the Plugins panel). */
      void (*showStatus)(void* host, const char* message);
      /* The open project as JSON text, the same fields scripts read with app.project() (see
       * plugins/README.md); null when none is open. Valid until the next call. */
      const char* (*projectJson)(void* host);
      /* The animation picked in the editor; null for none. Valid until the next call. */
      const char* (*selectedAnimation)(void* host);
      /* Adds PNG files as parts of the open project, as one undo step; nonzero: done. */
      int (*addParts)(void* host, const char* const* pngFiles, int fileCount);
      /* Runs `change(userData)` as one undo step named `label`. The functions below change the
       * project only inside it; each returns nonzero when done, else logs why and returns 0. */
      int (*edit)(void* host, const char* label, void (*change)(void* userData), void* userData);

      /* --- inside edit: keys on a frame of an animation --- */
      int (*setRotate)(void* host, const char* animation, const char* bone, int frame, double degrees);
      int (*setMove)(void* host, const char* animation, const char* bone, int frame, double x, double y);
      int (*setScale)(void* host, const char* animation, const char* bone, int frame, double x, double y);
      /* The image a part shows from `frame` on; a null image hides the part. */
      int (*setImage)(void* host, const char* animation, const char* part, int frame, const char* image);
      /* The tint of a part, channels 0 to 1. */
      int (*setColor)(void* host, const char* animation, const char* part, int frame, double r, double g, double b, double a);
      /* Fires an event on `frame`; a new name adds the event. */
      int (*setEvent)(
         void* host,
         const char* animation,
         const char* event,
         int frame,
         int intValue,
         double floatValue,
         const char* stringValue
      );

      /* --- inside edit: animations, skins and events --- */
      int (*addAnimation)(void* host, const char* name, int frameCount);
      int (*addSkin)(void* host, const char* name);
      int (*removeSkin)(void* host, const char* name);
      /* Makes `skin` show the PNG `image` (from the project's images folder, without ".png") as
       * `part`; a null image gives the part its default image back. */
      int (*setSkinImage)(void* host, const char* skin, const char* part, const char* image);
      int (*addEvent)(void* host, const char* name, int intValue, double floatValue, const char* stringValue);
   } PluginHostApi;

   typedef uint32_t (*PluginApiVersionFunction)(void);
   typedef int (*PluginLoadFunction)(const PluginHostApi* host);

#ifdef __cplusplus
}
#endif

#endif
