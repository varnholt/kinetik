# Changelog

## Unreleased (1.0)

The first release, built up feature by feature (see [ROADMAP.md](ROADMAP.md)).

- Pose a Spine cutout rig with IK: drag hands and feet, the limbs follow.
- Live pixel-art preview of every frame, next to an optional reference sprite.
- Timeline with keys, easing, onion skin, motion path, pose library.
- New-cycle dialog; walks and runs mirror their first half into the second.
- Exports: sprite sheets (right and mirrored left), Aseprite JSON, GIFs, PNG frames.
- Command line export for build scripts.
- Example character in `examples/player`.
- IK like Spine: one-click elbow and knee flip (Shift+B) keyed per frame; mix, softness, stretch, compress and uniform.
- Graph view (Ctrl+G): shape the motion between keys with bezier handles; easing plays exactly like the Spine runtimes.
- Dopesheet: select keys by click, box, row or column; move, stretch, copy, paste and delete them; bones open into channel rows.
- Mix preview: play animations one after another with crossfades, and several at once on tracks with a strength, as a game runtime does.
- Rig mode (R): build a character from your own PNG parts. Drop them in, drag each joint into place, drop a part onto the one it hangs from, draw extra bones, set the draw order, and mark hands and feet to get IK. Saved as Spine JSON with the images.
