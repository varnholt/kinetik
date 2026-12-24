# Changelog

## Unreleased

- The browser page starts on the first visit over a slow connection. The page reloads itself once to get the isolation its threads need, and it reloaded before its service worker was ready, so it came back without isolation and stayed at "Downloading data...". It now waits for the worker before reloading.
- The pictures and clips in the README and the docs are new, all made from the examples with the editor and `kinetik_cli`: larger and sharper, at 30 frames per second, pixel art scaled up by whole numbers, with no tooltips, cut-off characters or local folder paths. The demo now shows the robot too, the AI agents clip shows each call of the agent, and the copy animations dialog copies the player onto Relay. The unused `docs/media/editor.gif` is gone.
- Exports in the browser page no longer stall. An export there used to start a few dozen short-lived threads for every picture it drew, and a browser page can start a thread only between two of its frames, so the export moved one picture per frame and sat at "Exporting... 0 %" for minutes whenever the page was busy or the computer slow. Kinetik now starts its drawing threads once and keeps them, in the browser and on the desktop, so a busy page or a slow computer only slows an export down a little.

## 1.2.0 - 2026-12-24

- The Windows and Linux downloads include FFmpeg 9.1 (LGPL) in the `ffmpeg` folder, so Motion from video and MP4 and WebM export work without installing FFmpeg. Kinetik uses this copy first and an installed FFmpeg otherwise. MP4s from the included FFmpeg are written with OpenH264.
- The browser page can be published on GitHub Pages: a new `pages` CI job publishes the page of `main` once the repository variable `PUBLISH_BROWSER_PAGE` is `true` (off until then). The README says how to try the page locally.
- The browser page opens and saves through the browser. Open project shows the browser's file picker: pick a project, a Spine skeleton with its images, a Photoshop or Aseprite file, or a zip of a project folder. Saving downloads the whole project folder as a zip, which opens again in the page; exports and GIFs download as files (several at once as one zip). The page also runs on hosts that cannot send the cross-origin headers its threads need, such as GitHub Pages, through a small service worker (coi-serviceworker, MIT).
- A Spine file opened without its Kinetik project file (one exported by Kinetik, or from Spine) gets a sprite cell that fits the whole skeleton in every frame of its animations, with a pixel scale that keeps the sprite about as large as the usual 72 x 48 cell. It used to get that small cell at 16 large pixels per sprite pixel, so `kinetik_cli frame` and the previews cut off big characters such as the boss dragon. Projects with a Kinetik project file keep their cell.
- Videos can loop: **Export > Video length** loops each animation until its video lasts that many seconds, so a short walk cycle becomes a 10 s clip. An animation that plays once holds its last frame instead. The setting is saved with the project, so `kinetik_cli export` uses it too; AI agents pass `video_seconds` to `export`.
- The player and relay examples work in Spine 4.2 games: their legs now follow the IK targets there, where they stood in the setup pose. The shins inherit everything from the thighs (they inherited no scale, which makes 4.2 games skip the leg IK), and the player's idle squashes the legs through a new hip bone above each thigh instead of the thigh and shin themselves. The idle looks as before: the feet stay on their targets. A two-bone IK below a bone that squashes it (such a hip) is solved in that bone's own space, as games do; the foot used to miss its target by a pixel or two.
- A two-bone IK whose upper bone is squashed or stretched along its length (scale x not equal to scale y) bends as Spine games bend it. Games picture the lower bone squashed like the upper one, even when it inherits no scale, so a target it could just reach counts as out of reach and the limb stays straight. Kinetik used to bend the knee to reach it; in the player's idle the front knee stood about 5 px forward of where a game shows it.
- Spine binary skeletons (`.skel`, the format of Spine 4.2) open like Spine JSON files: from the start screen, File > Open or by dropping them on the window. Save As offers **Spine binary skeleton (*.skel)**; a character saved that way keeps saving in the binary format. Agents open and save them with `open_project` and `save_project`.
- **Motion from video** tracks fingers. When the character has bones named hand, thumb, index, middle, ring or little (pinky), a second model looks at each hand, and those bones turn with the filmed hand and fingers; a finger's child bones follow its further segments. A new **Hands and fingers** list sets them by hand. Characters without such bones are tracked as before, as fast as before.
- Paths can be reshaped on single frames, as in Spine: pick the **Push tool** (D) and drag a point or handle of a path; the chain that follows it moves along. The keys show in the dopesheet as "<path> path", can be moved, eased, deleted and undone, and are saved as Spine path deform keys. Spine files with path deform keys now play them; they used to be read and then ignored. AI agents get `push_path_point`.
- Paths work in every skin. A skin from a Spine file can hold its own version of a path, and the chain follows the path of the skin shown, in the editor and in exports. Skin paths are kept and saved back to Spine JSON; dragging a path's points in Rig mode changes the path of the skin shown.
- **Copy animations** works on characters drawn facing the other way: the walk is mirrored, each leg copies the leg drawn in its place, and turns and knee bends go the right way. A character that names its left the right is matched by where its limbs are drawn. Bones with any names are matched by where they are drawn and their place in the skeleton, so a rig named `leg_upper_1` takes a walk made for `thigh_L`. **Mirror the motions** in the dialog shows and changes the choice; each pair can still be fixed in the list. AI agents get `copy_animations`.
- **Export > Game runtime** asks for the Spine version of the game's runtime, 4.2 (the default) or 4.1, and writes the skeleton for it. Spine runtimes refuse files of another version: the export used to say 4.1 for every character without physics, so Spine 4.2 games (spine-godot, spine-unity) could not load it. Choose 4.1 if your game still uses a 4.1 runtime. Agents pass `spine_version` to `export`. Exporting for 4.2 notes every two-bone IK that 4.2 games skip, because one of its bones does not inherit everything.
- Spine exports for games now hold each timeline's first key from the start of the animation, as the editor shows it. A key that started later, such as the boss's fire breath, used to leave the game showing the setup pose until then.
- Every build checks the Spine exports of the example characters in the official Spine runtime (spine-cpp 4.1 and 4.2): each frame must pose the bones, pictures, colours, draw order and meshes as Kinetik does. The runtime is used for this check only and is not part of Kinetik.
- Shear keys get their curves in the Graph panel (Shear X and Y, with Y following X's easing until unlinked), as move and scale have. The mix preview crossfades and layers shear, the mixes of copied transforms and the image a sequence shows, as a game does; they used to jump at the start of a crossfade, and a higher track's were ignored. Deleting a part or changing the setup draw order keeps mesh and sequence keys on their parts; they used to stay on the old slot numbers and land on other parts or get lost.
- Tint black can be keyed per part and frame, as in Spine: pick the colour the part's shadows take in **Properties > Colour** while animating. The keys show in the dopesheet, fade into each other, play in previews, the mix preview and exports, and are read from and saved to Spine files as two-colour keys (`rgba2`, `rgb2`); before, those keys were kept but not played. Agents key it with `set_keys` (`tint_black`).
- Sway controls show only on a bone that sways. A bone above swaying strands (a head with braids) lists them instead, each a button that selects it, so a strand's settings are no longer changed from a bone that does not sway. Stopping the sway (bin button) stops only the selected strand.

- Sway (physics) keys show in the timeline, one row per swaying bone, and are selected, moved, copied, pasted, deleted and undone like other keys. AI agents list and delete them with `list_keys` and `delete_keys` (`sway`, `sway_wind` and so on).
- Sway works as in Spine's runtime: each physics constraint runs in its place among the IK and path constraints, in steps of 1/fps of the constraint. A sway made in Kinetik runs after all IK, and IK no longer pulls swayed bones back when a frame is drawn. Spine files keep the order of their physics constraints; they used to be moved after all others on save.
- The mix preview and mix GIFs work the sway out on the mixed movement, as a game does: hair swings through a crossfade and carries on when the mix starts over. Hitboxes on the stage follow the sway of the frame shown.
- Auto-rig works on more ordinary characters. A plain front-facing figure the pose model does not take for a person (it said "No person found" and built one chain that cut across both legs) is now read from its outline and gets legs, arms and a head of their own. On big-headed characters, arms the pose model puts on the face are taken from the drawn arms instead. When the picture is cut into parts, long hair stays with the head instead of the upper arms, a skirt or coat hem moves with the hips instead of being torn by the thighs, shirt pixels next to an arm stay with the body, and the arms draw behind the head, so raised arms in a jump no longer cover the face.
- Photoshop files in 16 bits, CMYK or greyscale import their layers. Before, only 8-bit RGB files could be read, and 16-bit files saved by Photoshop (zip-packed layers) were refused. CMYK colours are converted without the colour profile, so they can look slightly different from Photoshop.
- Animated Aseprite files bring all their frames: a layer that looks different in a later frame becomes another image of its part ("mouth_3"), placed where it was drawn, to switch to with part keys. Before, only the first frame was read.
- Dropping a Photoshop or Aseprite file onto the stage in Rig mode imports its layers. It used to say "No PNG image could be read there".
- Pictures that play a list of images (Spine 4.2 sequence attachments: a flame, a blinking eye, a spinning coin) load with all their images and play on the stage, in previews and in exports. **Properties > Attachments** picks the image a sequence shows; while animating it keys the image and how it plays on from there (hold, once, loop, ping-pong, also backwards) and how many frames each image shows. The keys show in the dopesheet, and sequences and their keys are saved for Spine. Agents key them with `set_keys` (`images`).
- A bone can copy another bone's movement, as Spine's transform constraints do: a sword that stays in a hand, a shadow that follows a body. In Rig mode, select the bone and pick the other one under **Properties > Copy transform**. It stays where it is and follows the other bone's turning, moving, scaling and shearing from there. Sliders set how much of each it copies, and can be keyed while animating; Rig mode also sets offsets, copying in parent space, and adding instead of replacing. Spine files keep their transform constraints and their keys; before, they were not applied. Agents use `copy_transform`, `stop_copying_transform` and `set_keys` (`copy`).
- Masks from Spine files (clipping attachments) now cut the parts drawn after them, up to their end slot, as in the game: on the stage, in previews and in exports. A mask follows its bones and can be shown or hidden in **Properties > Attachments** and with keys. Masks are saved as they were.
- A bone can copy another bone's movement, as Spine's transform constraints do: a sword that stays in a hand, a shadow that follows a body. In Rig mode, select the bone and pick the other one under **Properties > Copy transform**. It stays where it is and follows the other bone's turning, moving, scaling and shearing from there. Sliders set how much of each it copies, and can be keyed while animating; Rig mode also sets offsets, copying in parent space, and adding instead of replacing. Spine files keep their transform constraints and their keys; before, they were not applied. Agents use `copy_transform`, `stop_copying_transform` and `set_keys` (`copy`).
- Closing the window, opening another project, example or recent file, dropping a project file or starting a new character asks **Save**, **Discard** or **Cancel** when the open project has unsaved changes. They used to be lost without a word.
- Plugins reach further. Scripts key the image a part shows, its colour and events, and add or remove skins, give a part its own image in a skin and add events; `app.project()` also reads part images and colours, events, and the image, colour and event keys. Compiled add-ons (plugin interface 2) add commands, importers and panels, and read and change the project with the same calls; add-ons made for interface 1 still load. New examples: `hit_flash.lua` and the `rotation_csv` add-on.
- Meshes: **Rig > Bend > Bones** lists the bones a mesh follows, with buttons to add and remove one. Select points with the mesh tool (click, Shift+click) to see and type each bone's exact weight. The weight brush lists only the mesh's bones and can pick one on the stage (crosshair button or Alt+click). AI agents get `set_mesh_bones` and `set_mesh_weight`.
- Changes in the **Export** dialog and in the pixel preview settings (pixel conversion, reference sheet) can be undone, mark the project unsaved, and are written by **Save**. They used to be lost when the window closed without saving, and Undo skipped them.
- **Rig > Bend > Detail** shows the detail the picked mesh was cut at, and it is saved with the project. A mesh with points placed by hand or read from a Spine file shows "hand-placed points", and letting go of the slider asks before cutting it again. It used to show one value for every mesh and replace hand-placed points without a word.
- Bones can be sheared, as in Spine: **Shear** in Properties leans a bone's length and width by degrees. Shear in the setup pose and shear keys in animations are drawn, keyed, shown in the timeline and saved to Spine files. Agents can key it with `set_keys` (`shear`). Before, shear in Spine files was ignored when drawing.
- Bones support all of Spine's transform modes: everything, position only, no rotation, no scale, and no scale or mirroring. Pick one under **Inherits** in Properties, or with the agent tool `set_bone_inherit`. Spine files keep them on save, under `inherit` for Spine 4.2 and `transform` for older files. Before, only "no scale" worked: "no scale or mirroring" was drawn as "no scale", and the other modes as normal bones. "No scale" bones now follow Spine's math exactly, which can turn them slightly differently under a parent with uneven scale.
- **Export** lists the animations with checkboxes: untick the ones you do not need, to export one changed animation without rewriting the others. All are ticked at first.
- The mix preview keeps every track control in view: each track's name, strength, **Then** and remove button share one row, and the stage takes the room that is left. A pixel art character is shown cropped to the area its animations cover, so it is drawn several times larger.
- Lists scroll to what is selected: the animation list to the open animation, the dopesheet to the selected bone's row (also when posing gives it its first key), and the draw order list to the selected bone's parts.
- The dopesheet scrolls correctly: the frame numbers and the row names stay in place, and the rows move with the scroll bar. They used to move twice as far.
- The easing menu of a key ticks the easing the selected keys have.

- **Properties > Attachments** offers every part of the selected bone, also a part with a single image, so a muzzle flash or a trail can be keyed shown on some frames and hidden on others.
- The Colour and Attachments rows show a diamond: bright when the current frame holds a key, faint when the value comes from the keys around it.

- The Bend section of the Rig panel has **Edit points** and **Paint weights** buttons for a bending part. They used to be reachable only through M and Shift+W or the unlabeled toolbar icons.

- Actions bring forward the tab they talk about: **New character** shows the Rig tab with **Add images**, **New skin** shows the Skins tab with the new skin's name ready to type, and Properties is the first tab in the lower right instead of Plugins.
- The left panel is wide enough for its tab names, so "Animations" and "Pose library" are no longer cut off. In **Motion from video**, Cancel sits at the right edge when there is nothing to apply yet.
- **Properties > Colour** has a **Blend mode** heading above the blend dropdowns.
- A bone on no path no longer shows the path sliders. In Rig mode it gets a plain **Follow a path** button.

- **Export**: **Both directions** and **Merge repeated frames** moved under **Pixel art** and are greyed out without a pixel art format, because only pixel art exports use them. They used to sit under the general options, which looked as if Spine, PNG and video exports were mirrored too.
- A new character starts with neutral export settings: no animation name prefix, no palette or grid marker, and the engine file points at the character's own sprite sheet. It used to start with the player example's `player_` prefix, `data/sprites/spriteset.png`, `palette.json` and `grid_marker`.
- In **Properties > Colour**, enable **Tint black** and pick a shadow colour for a part. It applies across all frames and saves as Spine's `dark` slot colour.
- Live camera supports AVFoundation on macOS and cameras that deliver MJPEG on Linux.
- MCP adds `show_skin`, `set_mesh`, `add_path`, `follow_path` and `editor_screenshot`. The screenshot requires a visible editor with live editing enabled.

- **Motion from video** handles a camera that pans to follow the person: the background is measured frame by frame, so with **Travel** set to moving the character walks as far as the person did. It used to stay on the spot, because the person stayed in the middle of the picture.
- **Save As** to another folder keeps the reference sheet and its animation list linked, through relative paths. Images in subfolders (`arms/left`) are saved along too; the save used to fail on them.
- **Motion from video** keys ease: keys sit at the turns of a move, and a bezier curve between them follows the video. A swing needs less than half as many keys as before, and they are easier to edit by hand.

- Zooming the stage with the mouse wheel keeps the point under the cursor in place.
- **Ctrl+N** starts a new character, as on the start screen and in the File menu. **New cycle** moved to **Ctrl+Shift+N**.
- **Z** fits the character into the stage wherever the mouse is, not only over the stage.
- The command palette shows one **Redo** with both of its shortcuts (Ctrl+Y and Ctrl+Shift+Z) instead of two almost identical entries.
- The last places that said "puppet" say "character" now.

- While you drag or play a large character, the quick stand-in picture on the stage is half size instead of a quarter, so it is much less blurry and still quick.
- Rig mode shows parts with their blend modes (Add, Screen, Multiply), so glow and shadows look as they do when animating.
- Smooth exports start no more threads than there are processor cores: each frame is drawn in one pass while the frames render side by side. The pictures are the same.
- Errors in the status bar (a file that will not open, a failed save or export) stay in red until you dismiss them or a new message comes. The clock button next to the message lists the recent messages.
- After **Save As** to another folder, **Update parts from the layered file** still finds the PSD or Aseprite file, and a palette file is still found. Both used to be looked for in the new folder.
- `kinetik_cli frame` with a frame that is not a number, or not in the animation, says which frames there are. It used to crash without a message, or draw a frame from the next loop.
- `kinetik_cli export` with an animation name the project does not have says `no animation <name>` and writes nothing. It used to replace the exported sprite sheet data with empty files.
- macOS and Linux use the system's open and save dialogs, with the same file kinds as on Windows. Linux needs zenity or kdialog; without them Kinetik still asks for the path itself.
- **Show folder** after an export opens the folder on macOS and Linux too. Where the system cannot open folders, the link is hidden.
- Exported GIFs loop forever, also the GIFs of the mix preview. They used to play once and stop.
- GIF exports are repeatable: exporting the same animation twice gives the same file. Frames with few colours used to carry random bytes in their colour table.
- **Edit > Preferences** (Ctrl+,) gathers the settings that apply to every project: the live link's port and who may connect, which plugins are on, and the recent files, which you can clear there.

## 1.1.1

- Docs: the README and the guides show the key features as short clips recorded in the editor.
- Snapshot runs can record: `KINETIK_SNAPSHOT_FRAMES` saves every frame with the mouse cursor, on a steady 60 frames a second clock, and scripted drags glide between their points ([technical notes](docs/technical.md#screenshots-without-a-person-at-the-screen)).
- Large characters such as the dragon stay smooth in the editor: the mix preview draws only when something it shows changes, the timeline's frame pictures are drawn small and only for frames whose pose changed, frames are drawn on every processor core, and while you drag, scrub or play a quick picture stands in until the full one follows. Exports are unchanged.

## 1.1.0

- Example character: a fire-breathing dragon end boss with 9 animations, a second skin, hit boxes and events. It opens the README.
- Kinetik has an app icon: on the window, the task bar and the Windows executables.
- Examples on the start screen and in **File > Open example**: one click opens a sample character; the first save asks where to keep your copy, so the example stays as it is. A new folder in `examples` shows up by itself. AI agents list and open them too (`list_examples`, `open_example`).
- AI agents: `kinetik_mcp` lets Claude Code and other agents build, animate, look at and export characters, and work live in the open editor when you tick "Let AI agents edit" in the live link popup ([AI agents](docs/ai-agents.md)).
- Blend modes for parts: Add, Screen and Multiply, for fire, glow and shadows. Saved as Spine's slot blend, shown in the animation view, the previews and every export.
- Long thin parts (tails, whiskers, ropes) bend smoothly: Make it bend puts points all along them, spaced by the part's thickness instead of its length.
- Paths: end a chain at any bone (**End the chain at ...** in Properties), so a head on a neck or a hand on an arm keeps its own angle instead of following the path.
- Paths: a chain runs on past bones on its side (fins, legs), through the bone that starts at the tip.
- Paths: a body that follows a path moves before the IK of the legs hanging on it, so the feet stay on their targets instead of being left behind.
- Live camera: the character copies you in front of the webcam, and Record turns your moves into keys, loop by loop, like act it out (Windows and Linux).

## 1.0.1

- Example character: the boots also have a side view, used when he walks, runs, sneaks, jumps, falls, lands, pushes or kicks, so his feet point the way he moves; the walk rolls from heel to toe and the run reaches out like a real stride.
- Docs: pictures show smooth art; pixel art has its own page.
- The Pixel preview shows only for characters that export pixel art (and from View > Pixel preview); new characters start with PNG frames, and the Mix preview shows them as smooth, full-size art.
- With no project open, the right dock shows the Mix preview instead of an empty Pixel preview.

## 1.0.0

The first release, built up feature by feature (see the [1.0 roadmap](https://github.com/varnholt/kinetik/blob/v1.0.0/ROADMAP.md)).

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
- Graph: separate x and y easing (one click on the chain), pull a curve to bend it or raise a bump between equal keys, pinned bones side by side, Alt+wheel zooms the values.
- Mix preview: play animations one after another with crossfades, and several at once on tracks with a strength, as a game runtime does.
- Rig mode (R): build a character from your own PNG parts, no other tool needed. File > New character opens an empty stage; drop the parts in, drag each joint into place, drop a part onto the one it hangs from, draw extra bones, set the draw order, and mark hands and feet to get IK. Saved as Spine JSON with the images.
- Mix preview keeps several named mixes (tabs) in the project, each with its own speed, undoable; one click saves a mix as a GIF, and `kinetik_cli mix` writes them from scripts.
- Dopesheet: in a loop, keys moved past the end come back in at the start, and the loop stays closed; "offset cycle" (Alt+Shift+, and Alt+Shift+.) shifts whole rows, e.g. to let an arm trail the legs.
- Mirror pose and mirrored half carry every IK setting (mix, softness, stretch, compress) and the elbow or knee bend.
- Skins: outfits and variants as sets of parts; switch the shown skin in one click, pick a part's image from thumbnails, missing parts fall back to the default skin; export one skin or every skin into its own folder (`kinetik_cli --skin`).
- Import layers: drop a Photoshop (.psd) or Aseprite file and every visible layer becomes a part, in place and in order, with a bone to rig from; saving the drawing again updates the parts and keeps the rig.
- Motion from video: film a move, and pose tracking on your own PC (RTMPose with ONNX Runtime, nothing uploaded) turns it into keys on the rig: side-by-side preview of the tracked skeleton and the character, trim, find the cycle, one detail slider for how many keys, facing and travel options, new animation or replace frames, undoable.
- Colour and draw order keys: tint, fade or flash a part, and put an arm behind the body on one frame (Ctrl+] and Ctrl+[).
- Events on frames (footstep, hit) with optional values, and hitboxes on bones; both go to Spine JSON and, per frame, into the sheet JSON exports.
- Show and hide hitboxes with Shift+H; H alone marks a hand or foot in Rig mode.
- Paths: draw a curve in Rig mode (Shift+P), one click makes a tail or rope follow it; position, spacing and mixes are keyed, solved exactly like the Spine runtimes and kept in Spine JSON.
- Smooth output: one-click export presets; Spine JSON with a packed texture atlas any Spine runtime loads; full-size anti-aliased PNG sequences; MP4 or WebM videos through FFmpeg when installed, animated PNG otherwise (`kinetik_cli export --format`).
- Follow-through: one click makes hair, cloth, tails and ears sway and settle (Spine 4.2 physics), with styles and plain sliders, the same in every export, and baked to keys on request.
- Live link: one click in the status bar sends every edit to the running game at once and lets it follow the animation shown; an open protocol on this computer only (link/PROTOCOL.md) with drop-in clients for Godot, Unity and C++.
- Motion paths: the arc of the selected hand or foot as a dot per frame (keys bigger, earlier frames warm, later cool); drag a dot to move that pose, an in-between becomes a key, Alt-drag between two dots evens out the spacing.
- Copy animations from another character: bones are matched by name, naming style and hierarchy (fix any by hand), the walk is fitted to the new proportions with feet kept on the ground, previewed side by side and applied in one undoable step (`kinetik_cli retarget`).
- Meshes: one click in Rig mode makes a part bend (mesh from its outline, weights to the nearby bones); move, add and remove its points (M), paint weights (Shift+W), push points per frame while animating (D). Drawn in every export, read and written as Spine meshes, linked meshes and deform keys.
- Plugins: Lua scripts and compiled add-ons from a plugins folder add export formats, importers, panels and undoable commands; a Plugins panel lists them with their errors; `kinetik_cli --plugins`.
- Auto-rig: drop in one picture of a character (start screen, or Auto-rig in Rig mode) and Kinetik suggests the skeleton: bones at the joints the pose model finds, hands and feet with IK, and the picture cut into parts that overlap at the joints, or kept as one picture that bends with the bones; layered Photoshop and Aseprite files are rigged by their layer names; other shapes get a chain of bones along their middle. One undoable step, everything editable afterwards.
- Act it out (Shift+R or the red button in the timeline): after a count-in the animation plays, slower if wanted, and every bone, hand or foot you drag is recorded as keys, only on what you moved and only over the frames you held it; each loop is one undo step and can add another limb; a red frame and the dragged path show the recording; afterwards a Detail and a Smoothing slider clean up the keys.
- Docs: a short page with a picture for every feature; the README and the start screen describe the whole tool.
- Polish: export runs beside the editor with progress and Cancel; the live link remembers its port and keeps only the newest character for a stalled game; plugins stay off between sessions; the mix preview plays colours, draw order and sway; pixel output keeps colour-key fades.
- Copying animations onto an auto-rigged character works: front and back limbs go to the left or right limb drawn in the same place, and knees and elbows bend the way the animation was made for.
