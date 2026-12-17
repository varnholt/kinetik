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

## Releases

### 0.1: first public version ✅ when tagged

- [x] Pose with IK, timeline, onion skin, pose library, live pixel preview
- [x] Exports: sprite sheets, Aseprite JSON, GIFs, PNG frames; command line export
- [x] Example character, artist docs, Windows / Linux / macOS builds
- [x] Version shown in the Help menu
- [x] Code review against the style rules merged, formatting checked like deceptus_engine
- [ ] Tagged `v0.1.0`

### 0.2: animating gets comfortable

- [ ] Elbow and knee direction: one click flips a limb's bend, stored per frame
- [ ] Curve editor: shape the motion between two keys by dragging (Spine's Graph)
- [ ] Dopesheet: every bone's keys in rows; select, move, copy and paste keys across frames
- [ ] Preview: blend one animation into another and play two at once (run + shoot)

### 0.3: make your own character

- [ ] Rig mode: drop in images, place pivots, connect bones, mark hands and feet
- [ ] Import a layered Photoshop or Aseprite file as the parts, already in place
- [ ] Skins: swap a whole set of parts (outfits, variants)
- [ ] Keys for colour, transparency and draw order (hurt flash, a hand in front of the body)
- [ ] Events on frames ("footstep", "hit"), exported with the animation
- [ ] Bounding boxes for hits, exported

### 0.4: beyond pixel art

- [ ] Smooth output: full-size frames, packed texture atlases, PNG sequences, video
- [ ] Meshes: custom shapes for images, bent and stretched by dragging points
- [ ] Weights: mesh points follow several bones, for soft bends at joints
- [ ] Paths: bones follow a drawn curve (tails, ropes, chains)
- [ ] Follow-through: hair and clothes sway and settle by themselves

### Later

- Spine binary format, importing animations from other projects
- More example characters

## How a release is made

1. All items of the release done, docs and [CHANGELOG.md](CHANGELOG.md) updated.
2. Version raised in `CMakeLists.txt`.
3. Tag `v<version>` pushed: GitHub builds Windows, Linux and macOS and publishes the release.
