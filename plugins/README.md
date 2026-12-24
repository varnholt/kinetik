# Plugins

Plugins add export formats, importers, panels and commands without changing Kinetik itself.
Write them as Lua scripts (easiest) or as compiled add-ons (for heavy work).

## Where they go

Kinetik loads every `.lua` file and every add-on (`.dll`, `.so`, `.dylib`) in:

- your plugin folder: `%APPDATA%\kinetik\plugins` (Windows),
  `~/Library/Application Support/kinetik/plugins` (macOS), `~/.config/kinetik/plugins` (Linux);
- the `plugins` folder next to the open project.

The **Plugins** panel lists them: turn one off or on, press **Reload** after changing a script.
A plugin with a mistake shows its error there; it never stops Kinetik or the other plugins.

The command line loads plugin exporters too:

    kinetik_cli export player.kinetik.json --plugins my_plugins --format frame_list

## Scripts

Scripts are Lua 5.4. They run in a sandbox: no files, no programs, no native modules; a script
that runs too long is stopped. Everything goes through the `app` table. See the examples in
`plugins/examples`: `frame_list.lua` (export format), `mirror_animation.lua` (command),
`hit_flash.lua` (command keying colours and an event), `bone_count.lua` (panel).

### Reading

| Call | Gives |
|---|---|
| `app.project()` | a copy of the project, or nil: `file`, `bones`, `parts`, `skins`, `events`, `animations` |
| `app.selected_animation()` | the name of the animation picked in the editor, or nil |
| `app.api_version` | the plugin interface version, 2 |

- A bone has `name`, `parent`, `x`, `y`, `rotation`, `scale_x`, `scale_y`, `length`.
- A part has `name`, `bone`, `image` (the one it shows without animation; nil: hidden),
  `images` (every image it can show) and `color` (`r`, `g`, `b`, `a`, 0 to 1).
- `skins` holds the skin names besides the default one.
- An event has `name` and the values its keys start from: `int`, `float`, `string`.
- An animation has `name`, `frames`, `fps`, `loop`, and its keys:
  - `bones`, by bone name: the `rotate` keys (`frame`, `value`) and the `move` and `scale` keys
    (`frame`, `x`, `y`);
  - `parts`, by part name: the `image` keys (`frame`, `image`; no image: hidden) and the `color`
    keys (`frame`, `r`, `g`, `b`, `a`);
  - `events`, by event name: the keys (`frame`, `int`, `float`, `string`).

Changing the copy changes nothing.

### Changing (undoable)

Changes go inside `app.edit(label, function() ... end)`: one undo step named `label`.

| Call | Does |
|---|---|
| `app.set_rotate(animation, bone, frame, degrees)` | keys a turn |
| `app.set_move(animation, bone, frame, x, y)` | keys a move |
| `app.set_scale(animation, bone, frame, x, y)` | keys a scale |
| `app.set_image(animation, part, frame, image)` | keys the image a part shows; `nil` hides it |
| `app.set_color(animation, part, frame, r, g, b, a)` | keys a part's tint, 0 to 1 (`a` may be left out: 1) |
| `app.set_event(animation, event, frame, values)` | fires an event on a frame; a new name adds the event. `values` (`int`, `float`, `string`) may be left out: the event's own |
| `app.add_animation(name, frames)` | adds an empty animation |
| `app.add_skin(name)` | adds an empty skin |
| `app.remove_skin(name)` | removes a skin |
| `app.set_skin_image(skin, part, image)` | gives a part its own image (a PNG of the images folder, without `.png`) in a skin; `nil` gives back the default one |
| `app.add_event(name, values)` | adds an event with the values its keys start from |
| `app.add_parts({png, ...})` | adds images as parts (its own undo step) |

For example, a command that makes a character blink:

    app.add_command{name = "Blink", menu = "Animation", context = "animating", run = function()
       local name = app.selected_animation()
       app.edit("blink", function()
          app.set_image(name, "eyes", 4, "eyes_closed")
          app.set_image(name, "eyes", 6, "eyes_open")
          app.set_event(name, "blink", 4)
       end)
    end}

### Registering

    app.add_command{name = "...", shortcut = "Ctrl+Alt+M", menu = "Animation",
                    context = "animating", run = function() ... end}

`context` is `everywhere`, `rig` or `animating`. A shortcut that is already taken is dropped.

    app.add_importer{name = "...", file_kinds = {".moves"}, import = function(files) ... end}

Opening or dropping such a file calls `import` with the file paths.

    app.add_panel{title = "...", draw = function(ui) ... end}

`draw` runs every frame with these widgets: `ui.label(text)`, `ui.button(text)` (true when
clicked), `value = ui.slider(label, value, min, max)`, `value = ui.checkbox(label, value)`,
`text = ui.text_field(label, text)`, `ui.image(png, width)`.

    app.add_exporter{id = "...", label = "...", file_kinds = {".json"}, style = "pixel" or "smooth",
                     export_skin = function(job) ... end,
                     export_animation = function(job, animation) ... end}

The export dialog shows it as a checkbox. The `job` writes only inside the export folder:
`job:write_text(path, text)`, `job:sprites(animation)` (each with `width`, `height`,
`duration_ms`, `source_frame`), `job:write_sprite(animation, index, path)`,
`job:write_sheet()` (gives the sheet's file name), `job:error(text)`, `job:note(text)`, and
`job.folder`, `job.skin`.

Also: `app.log(...)` and `print(...)` write to the Plugins panel, `app.status(text)` to the
status bar, `app.to_json(table)` turns a table into JSON text.

## Compiled add-ons

An add-on is a shared library that speaks the plain C interface in `src/plugins/plugin_api.h`,
so any compiler and language that can call C works. It exports `plugin_api_version()` and
`plugin_load(host)`. In `plugin_load` it registers what it offers through `host`.

- Version 1: export formats and logging. See `plugins/examples/sprite_count/sprite_count.c`.
- Version 2 adds commands, importers and panels, and reading and changing the open project
  with the same calls scripts have: `projectJson` gives the project as JSON text with the fields
  of `app.project()`; `edit(host, label, change, userData)` runs `change` as one undo step, and
  inside it `setRotate`, `setMove`, `setScale`, `setImage`, `setColor`, `setEvent`,
  `addAnimation`, `addSkin`, `removeSkin`, `setSkinImage` and `addEvent` change the project. A
  panel draws with `uiLabel`, `uiButton`, `uiSlider`, `uiCheckbox`, `uiTextField` and `uiImage`.
  See `plugins/examples/rotation_csv/rotation_csv.c`: an importer for rotation keys in a CSV
  file, a command that reads the file again, and a panel showing what it did.

Kinetik loads an add-on made for any version from 1 to its own. An add-on made for a newer
version is refused, with a message in the Plugins panel.

The heart of the importer example:

    static void import(void* userData, const char* const* files, int fileCount)
    {
       snprintf(lastFile, sizeof(lastFile), "%s", files[0]);
       host->edit(host->host, "import rotation csv", setKeys, NULL);  /* setKeys calls setRotate */
    }

    PLUGIN_EXPORT int plugin_load(const PluginHostApi* api)
    {
       static const char* const fileKinds[] = {".csv", NULL};
       PluginImporterSpec importer = {0};
       host = api;
       importer.name = "Rotation keys (CSV)";
       importer.fileKinds = fileKinds;
       importer.import = import;
       api->addImporter(api->host, &importer);
       return 1;
    }

Build one with CMake:

    add_library(my_addon MODULE my_addon.c)
    target_include_directories(my_addon PRIVATE <kinetik>/src/plugins)
    set_target_properties(my_addon PROPERTIES PREFIX "")

The interface only grows at its end, and each addition raises the version, so an add-on never
calls a function an older Kinetik does not have. A change that breaks add-ons raises the oldest
version Kinetik loads.
