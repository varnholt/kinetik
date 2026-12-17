# Kinetik

Pose a large cutout character with IK, get pixel-art sprite frames out. A Dear ImGui editor in C++23,
using [tinyik](https://github.com/varnholt/tinyik) for the two-bone IK and the pose tool.

- **Rig format:** Spine 4.x JSON (bones, slots, region attachments, IK, rotate/translate/scale,
  attachment and IK timelines, stepped and bezier curves). Anything else in the file is kept on save.
- **Project file:** `<name>.kinetik.json` next to the skeleton (older `<name>.puppet.json` files
  still open): pixel scale, palette, sprite cell, per-animation timing, export options, pose library, reference sheet.
- **Pixel conversion:** each sprite pixel takes the majority palette colour of its block; then a fresh
  outline, inner lines where the art draws lines, open boot soles.
- **Exports:** engine spriteset (sheet PNG + `animations.json` entries, `_r` and mirrored `_l`),
  Aseprite/TexturePacker JSON hash, GIF per animation, PNG frames (sprite and large art).

## Build

    cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
    cmake --build build
    build/kinetik_tests [project.kinetik.json]

Dependencies are fetched by CMake (tinyik, Dear ImGui docking, GLFW, nlohmann/json, stb, gif-h, Inter,
Font Awesome Free, IconFontCppHeaders).

## Use

    kinetik [project.kinetik.json | skeleton.json]
    kinetik_cli export <project> [animation ...]
    kinetik_cli frame <project> <animation> <frame> <sprite.png> [large.png]

The window: **Animations** and **Pose library** on the left, the **Stage** (the large puppet) in the
middle over the **Timeline**, the **Pixel preview** and **Properties** on the right. The toolbar holds the
tools, undo/redo, auto key (red while on), Key, a command search and **Export**. View > Reset panel
layout brings the panels back to this layout.

Ctrl+K (or the search field in the toolbar) lists every command with its shortcut, and every icon shows
its name and shortcut when you point at it. Main ones: Q/W/E pose, move and chain tools; drag hands and
feet (IK), Alt-drag a chain; K key the pose; Shift+K auto key; `,` `.` frames; Space play; O onion skin
(its settings are in the small arrow next to the onion button on the stage); F reference ghost (the
game's own frame behind the puppet); M mirror pose; Ctrl+M build the second half of a walk/run from the
first; L close the loop; arrows nudge by one sprite pixel (Shift: one art pixel); Z fit the puppet;
mouse wheel zooms the stage, the middle or right mouse button pans it; Ctrl+E export; F2 rename the
animation (or double-click it, right-click for more). In the timeline, click or drag the frame strip to
scrub, click a row name to select its bone, drag a key on "All keys" to retime it, right-click a key for
easing, Ctrl+wheel to zoom the frames.

The pixel preview shows the sprite at the largest whole zoom that fits, next to or over the game's
frame; its gear button holds the background colour, the pixel conversion and the reference sheet.

The editor uses Inter and Font Awesome 6 Free (both SIL Open Font License 1.1) with the
IconFontCppHeaders names (zlib licence); CMake fetches them and builds them into the executable.

For checking the look without a person at the screen, `KINETIK_SNAPSHOT=<file.png>` saves the window
after a few frames and quits; see the top of `src/main.cpp` for the other variables (window size, state,
mouse steps, display scale).
