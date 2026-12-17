# Pixel Puppet

Pose a large cutout character with IK, get pixel-art sprite frames out. A Dear ImGui editor in C++23,
using [tinyik](https://github.com/varnholt/tinyik) for the two-bone IK and the pose tool.

- **Rig format:** Spine 4.x JSON (bones, slots, region attachments, IK, rotate/translate/scale,
  attachment and IK timelines, stepped and bezier curves). Anything else in the file is kept on save.
- **Project file:** `<name>.puppet.json` next to the skeleton: pixel scale, palette, sprite cell,
  per-animation timing, export options, pose library, reference sheet.
- **Pixel conversion:** each sprite pixel takes the majority palette colour of its block; then a fresh
  outline, inner lines where the art draws lines, open boot soles.
- **Exports:** engine spriteset (sheet PNG + `animations.json` entries, `_r` and mirrored `_l`),
  Aseprite/TexturePacker JSON hash, GIF per animation, PNG frames (sprite and large art).

## Build

    cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
    cmake --build build
    build/puppet_tests [project.puppet.json]

Dependencies are fetched by CMake (tinyik, Dear ImGui docking, GLFW, nlohmann/json, stb, gif-h).

## Use

    pixelpuppet [project.puppet.json | skeleton.json]
    pixelpuppet_cli export <project> [animation ...]
    pixelpuppet_cli frame <project> <animation> <frame> <sprite.png> [large.png]

Ctrl+K lists every command with its shortcut. Main ones: Q/W/E pose, move and chain tools; drag hands and
feet (IK), Alt-drag a chain; K key the pose; Shift+K auto key; `,` `.` frames; Space play; O onion skin;
F reference ghost (the game's own frame behind the puppet); M mirror pose; Ctrl+M build the second half
of a walk/run from the first; L close the loop; arrows nudge by one sprite pixel (Shift: one art pixel).
