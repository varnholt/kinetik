# Contributing

Thanks for helping! Bug reports and ideas are welcome as
[issues](https://github.com/varnholt/kinetik/issues).

## Code

Build: see the [README](README.md#build-it-yourself). Try every change with `examples/player`.

### Layout

| Folder | Holds |
|---|---|
| `src/core` | rig, animation, pose, IK, rendering: no UI, used by the editor, the command line and the tests |
| `src/io` | reading and writing Spine JSON and the project file |
| `src/pixel` | palette and pixel conversion |
| `src/exporters` | sprite sheets, Aseprite JSON, GIFs, frames |
| `src/editor` | the Dear ImGui editor: one file pair per panel or dialog |
| `tests` | unit tests, run by CI on every push |

A new feature gets its own files (`src/editor/curve_panel.cpp`, `src/core/curves.cpp`) rather than
growing `editor.cpp`.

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
- **Every action is a command** in `Editor::registerCommands()`: name, shortcut, what it does,
  when it is enabled. It then appears in the command palette (Ctrl+K) and menus for free.
- **Use the shared widgets** in `src/editor/widgets.h` (`iconButton`, `tooltip`, `section`,
  `primaryButton`, `hint`, the property rows) and sizes through `theme::px()`, so everything looks
  and scales the same. No raw colours: they come from `src/editor/theme.h`.
- **Keep it simple.** Kinetik is for artists: a new feature should feel obvious without reading a
  manual. Prefer one clear button over a settings page.

### Tests

New behaviour in `src/core`, `src/io`, `src/pixel` or `src/exporters` gets a check in
`tests/test_main.cpp`. Check behaviour (what comes out), not internals.

### Pull requests

One feature per pull request, built and tested on Windows, Linux and macOS by CI. Update the
docs and [CHANGELOG.md](CHANGELOG.md) in the same pull request when something visible changes.

## Releases

Update [CHANGELOG.md](CHANGELOG.md) and the version in `CMakeLists.txt`, then push a
tag `v<version>`. GitHub builds the zips and publishes the release.
