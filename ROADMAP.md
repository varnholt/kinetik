# Roadmap

Kinetik grows into a full 2D bone-animation tool for artists, with
[Spine](https://en.esotericsoftware.com/spine-in-depth#Features) as the reference. Pixel art is one
way to output the result, not the only one.

## Principles

- **Simple first.** Every feature should be obvious without reading a manual. If it needs a long
  explanation, the design isn't done.
- **Artists, not programmers.** Plain words in the interface, pictures in the docs.
- **Spine compatible.** Rigs and animations stay readable and writable as Spine JSON.
- **Every release is usable.** Each one ends with a build on all three systems, updated docs and a
  short review before the next one starts.

## Towards 1.0

**1.0 is done when Kinetik is on par with Spine or better**: every feature on
[Spine's feature list](https://en.esotericsoftware.com/spine-in-depth#Features) has a counterpart
that is at least as easy to use. The first release, 1.0, comes with the full feature set below. Features are built in parallel, one
pull request each, merged into `main` when the build passes on all three systems. Work happens in
batches so that features touching the same code don't collide.

### Done

- [x] Pose with IK, timeline, onion skin, pose library, live pixel preview
- [x] Exports: sprite sheets, Aseprite JSON, GIFs, PNG frames; command line export
- [x] Example character, artist docs, Windows / Linux / macOS builds
- [x] Code review against the style rules, formatting checked like deceptus_engine
- [x] Version shown in the Help menu

### Batch 1: animating

- [x] Elbow and knee direction: one click flips a limb's bend, stored per frame
- [x] Curve editor: shape the motion between two keys by dragging (Spine's Graph)
- [x] Dopesheet: select, move, copy and paste keys across frames and bones
- [x] Preview: blend one animation into another and play two at once (run + shoot)

### Batch 1 follow-ups (gaps to Spine)

- [x] Curves: separate x and y easing for move and scale; a bump on a flat segment; several bones in the Graph at once; vertical zoom
- [x] Dopesheet: shift keys around the loop end
- [x] Mix preview: save its setup in the project; export it as a GIF
- [x] Mirror tool copies all IK options (softness, stretch, bend), not only the mix

### Batch 2: your own character

- [x] Rig mode: drop in images, place pivots, connect bones, mark hands and feet
- [x] Import a layered Photoshop or Aseprite file as the parts, already in place
- [x] Skins: swap a whole set of parts (outfits, variants)
- [x] Keys for colour, transparency and draw order; events on frames; bounding boxes

### Batch 3: beyond pixel art

- [x] Smooth output: full-size frames, packed texture atlases, PNG sequences, video
- [x] Meshes and weights: images that bend, stretched by points that follow the bones
- [x] Paths: bones follow a drawn curve (tails, ropes, chains)
- [x] Follow-through: hair and clothes sway and settle by themselves

### Batch 4: beyond Spine

- [x] Motion from video: film a move with a phone or webcam; free pose tracking on your own PC turns it into keys on the rig, ready to clean up
- [x] Auto-rig a drawing: drop in a character picture; Kinetik suggests bones, pivots and cut-out parts, you only fix them
- [x] Reuse on any character: a walk made for one character fits another with different proportions
- [x] Live link to any game: edits show up in the running game at once, through a small open protocol with drop-in clients for common engines (Godot, Unity, plain C++), not tied to one game
- [x] Act it out: drag bones while the animation plays and Kinetik records the movement as keys
- [x] Motion paths: see and drag the arc a hand or foot travels, right in the viewport
- [x] Plugins: exporters, importers, panels and commands from outside, as compiled add-ons or scripts
- [x] Live camera: the character copies the person in front of the webcam, and recording turns it into keys (Windows and Linux)

### Release 1.0

- [x] Docs and pictures updated for every feature, README describes the whole tool
- [x] Version 1.0.0, CHANGELOG, tag `v1.0.0`

### After 1.0

- [x] AI agents: `kinetik_mcp`, an MCP server, lets Claude Code and other agents build, animate, look at and export characters, live in the open editor when the artist allows it

### After 1.0: gaps found building the boss example

- [x] Paths: end a chain at any bone, so a head on a neck stays free
- [x] Blend modes for parts (add, screen, multiply), for fire, glow and shadows

### Later

- Spine binary format, importing animations from other projects
- AI agents: typed tools for skins, meshes and paths (today they go through the editor's commands)
- More example characters
- Live camera on macOS (AVFoundation)

## How a release is made

1. All items of the release done, docs and [CHANGELOG.md](CHANGELOG.md) updated.
2. Version raised in `CMakeLists.txt`.
3. Tag `v<version>` pushed: GitHub builds Windows, Linux and macOS and publishes the release.
