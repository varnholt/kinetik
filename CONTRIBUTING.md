# Contributing

Thanks for helping! Bug reports and ideas are welcome as
[issues](https://github.com/varnholt/kinetik/issues).

## Code

Build: see the [README](README.md#build-it-yourself). Try every change with `examples/storm_mage`.

### Layout

| Folder | Holds |
|---|---|
| `src/core` | rig, animation, pose, IK, rendering: no UI, used by the editor, the command line and the tests |
| `src/io` | reading and writing Spine JSON and the project file |
| `src/pixel` | palette and pixel conversion |
| `src/exporters` | sprite sheets, Aseprite JSON, GIFs, frames: one `Exporter` per format |
| `src/motion` | motion from video: reading videos, pose tracking, turning a track into keys |
| `src/editor` | the Dear ImGui editor: one file pair per panel or dialog |
| `src/agent` | the tools AI agents use on an editor, and `kinetik_mcp`, the server that offers them |
| `tests` | unit tests, run by CI on every push |
| `resources` | the app icon: `icon.png` (embedded for the window), `icon.ico` and `icon.rc` for the Windows executables |

A new feature gets its own files (`src/editor/curve_panel.cpp`, `src/core/curves.cpp`) rather than
growing `editor.cpp`. The core folders (`core`, `io`, `pixel`, `exporters`, `motion`) never include
ImGui, so the command line tool and the tests can use them.

### Style

- Formatting: `clang-format` 18 and `cmake-format` with the settings in the repo (the same as
  deceptus_engine); every pull request is checked.
- Names: types `PascalCase`, functions and variables `camelCase`, members `_camelCase`,
  constants `camelCase` in an anonymous namespace. True/false values read as questions
  (`isPlaying`, `hasKey`). Panels end in `Panel`, dialogs in `Dialog`.
- One job per function, no duplicated logic, no magic numbers, parentheses in mixed conditions,
  comments say why. Setters return `void`; queries change nothing.
- Platform differences live in one place (`src/editor/opengl.h` for OpenGL).

### Editor patterns

- **Every change to the animation goes through `Editor::edit("label", ...)`**: that makes it
  undoable, and the label shows up in Undo.
- **Every action is a command**, added with `Editor::addCommand`: name, shortcut, what it does,
  when it is enabled, and its context (everywhere, Rig mode, animating). It then appears in the
  command palette (Ctrl+K) and can go into a menu. A test fails when two commands share a shortcut
  where both could run.
- **Use the shared widgets** in `src/editor/widgets.h` (`iconButton`, `tooltip`, `section`,
  `primaryButton`, `hint`, the property rows) and sizes through `theme::px()`, so everything looks
  and scales the same. No raw colours: every interface colour is a named entry of the theme's
  palette in `src/editor/theme.h` (`theme::colors().accent`), with a value for the dark and the
  light theme. Renders and exports never use them.
- **Every feature reaches AI agents too**: through an agent tool (see below) or a command they
  can run, so people who work through Claude, Codex and the like can use it.
- **Keep it simple.** Kinetik is for artists: a new feature should feel obvious without reading a
  manual. Prefer one clear button over a settings page.

### Extending Kinetik

Each kind of extension is one class or one registration; nothing else has to change.

- **Export format**: derive from `Exporter` (`src/exporters/exporter.h`): an id, the label of its
  checkbox, its file kinds, its choice in the export settings, and `exportSkin` and/or
  `exportAnimation`, which write through the `ExportJob` (shared sheet and sprites, the report).
  Put it in its own file pair and add one line to `builtInExporters()` in
  `src/exporters/exporter_registry.cpp`, or call `addExporter`. The export dialog, the editor's
  export and `kinetik_cli export` pick it up.
- **Importer**: add an `Importer` (`src/editor/importers.h`) to `Editor::importers()`: a name,
  the file extensions it reads, whether it needs an open project, whether dropped files come in
  together, and what it does with them. Optionally a command for the File menu and a start
  screen button. Opening, dropping and the File menu find it by file kind. The built-in ones are
  in `Editor::registerImporters()` (`src/editor/import_commands.cpp`).
- **Panel or dialog**: derive from `Panel` (`src/editor/panel.h`): a title, its place in the
  default layout (left, centre, right, bottom, or floating for dialogs), whether it needs a
  project, and `draw`. Hand it to `Editor::addPanel`; it is drawn each frame and docked when the
  layout is built.
- **Command**: `Editor::addCommand(name, shortcut label, chord, run, isEnabled, context)`. Put it
  into a menu with `editor.mainMenu().addItem("Animation", name)`. Changes to the document go
  through `Editor::edit("label", ...)` so they can be undone.
- **Agent tool**: add it with `AgentTools::add` in the `src/agent` file of its area: a name, what
  it does for the agent, the JSON schema of its arguments, and what it runs. Change the document
  through the editor (`Editor::edit` and the editor's own functions), so it can be undone and
  shows in an open editor too.
- **From outside**: Lua scripts and compiled add-ons in a plugins folder reach the same four
  through `src/plugins` (see [plugins/README.md](plugins/README.md)).

### Tests

New behaviour in `src/core`, `src/io`, `src/pixel` or `src/exporters` gets a check in
`tests/test_main.cpp`; editor commands and importers are checked in `tests/test_editor.cpp`.
Check behaviour (what comes out), not internals.

`-DKINETIK_SPINE_RUNTIME_CHECK=ON` also builds `spine_runtime_check_4_1` and `_4_2`: they export the
examples and test characters for that Spine version and compare every frame with the official Spine runtime of it
(`spine_runtime_check_4_1 examples tests/data`). CI runs them. The Spine Runtimes have their own
license: they stay in this check and are never linked into Kinetik.

### Pull requests

One feature per pull request, built and tested on Windows, Linux and macOS by CI. Update the
docs and [CHANGELOG.md](CHANGELOG.md) in the same pull request when something visible changes.
Planned work is tracked in [roadmap issues](https://github.com/varnholt/kinetik/issues?q=is%3Aopen+label%3Aroadmap):
reference the issue in the pull request, and close it (or tick its checklist) when the work is done.

## Releases

Update [CHANGELOG.md](CHANGELOG.md) and the version in `CMakeLists.txt`, then push a
tag `v<version>`. GitHub builds the zips and publishes the release.
