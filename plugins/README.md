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
`bone_count.lua` (panel).

### Reading

| Call | Gives |
|---|---|
| `app.project()` | a copy of the project, or nil: `file`, `bones`, `parts`, `skins`, `animations` |
| `app.selected_animation()` | the name of the animation picked in the editor, or nil |
| `app.api_version` | the plugin interface version, 1 |

A bone has `name`, `parent`, `x`, `y`, `rotation`, `scale_x`, `scale_y`, `length`. An animation
has `name`, `frames`, `fps`, `loop` and `bones`: by bone name, the `rotate` keys
(`frame`, `value`) and the `move` and `scale` keys (`frame`, `x`, `y`). Changing the copy
changes nothing.

### Changing (undoable)

Changes go inside `app.edit(label, function() ... end)`: one undo step named `label`.

| Call | Does |
|---|---|
| `app.set_rotate(animation, bone, frame, degrees)` | keys a turn |
| `app.set_move(animation, bone, frame, x, y)` | keys a move |
| `app.set_scale(animation, bone, frame, x, y)` | keys a scale |
| `app.add_animation(name, frames)` | adds an empty animation |
| `app.add_parts({png, ...})` | adds images as parts (its own undo step) |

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
`plugin_load(host)`; Kinetik refuses an add-on whose version differs from its own, with a message
in the Plugins panel. Version 1 offers export formats and logging. See
`plugins/examples/sprite_count/sprite_count.c`.

Build one with CMake:

    add_library(my_addon MODULE my_addon.c)
    target_include_directories(my_addon PRIVATE <kinetik>/src/plugins)
    set_target_properties(my_addon PROPERTIES PREFIX "")

The interface only grows at its end; a change that breaks add-ons raises the version.
