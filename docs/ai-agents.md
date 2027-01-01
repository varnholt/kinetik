# AI agents

![An AI agent makes a greeting through the live link: each call shows in the open editor at once](media/clips/ai-agents.gif)

Let an AI agent like Claude Code build and animate characters with you. It works the way you
do: it adds parts, places joints, sets keys and looks at the result.

## Set it up

`kinetik_mcp` comes in the zip, next to `kinetik`. It speaks the Model Context Protocol (MCP),
so any agent that takes MCP servers can use it. For Claude Code:

    claude mcp add kinetik -- C:/Tools/kinetik/kinetik_mcp.exe

Use the path where you unzipped Kinetik (on macOS and Linux, the `kinetik_mcp` file there). Add
`--scope user` before `kinetik` to have it in every project.

Then just ask, for example: "Open a copy of the storm_mage example in C:/art/wave and make her wave
with her free hand. Render a few frames and check them."

## Watch it work in the editor

- In Kinetik, click **Live link off** in the status bar, tick **Send edits to running games**
  and **Let AI agents edit**.
- The agent's first step finds the open editor. From then on every change shows at once, and
  **Undo** takes it back like your own.
- Without an open editor, `kinetik_mcp` works on its own, in an editor without a window, and
  saves the files when the agent saves.
- Only an agent on this computer can edit, even when **Allow games on other computers** is
  ticked.
- Changed the live link port? Add `--port <number>` after `kinetik_mcp.exe`.

## What the agent can do

- **Characters**: start, open, save, and read what is in them (bones, parts, animations, hands
  and feet).
- **Examples**: list the sample characters that ship with Kinetik and open a copy of one in a
  new folder, to start from or learn from.
- **Rig**: add part images, place joints, move and turn bones, hang parts on each other, draw
  bones, rename; make parts bend, choose the bones a mesh follows and set exact weights.
- **Animation**: new animations, keys for turning, moving and scaling bones, colour, pictures,
  IK, draw order and events, with easing; list and delete keys. Give events a sound.
- **Motion from video**: turn a filmed person into a new animation in one call
  (`motion_from_video`), with the same choices as the editor's dialog: frames per second,
  detail, loop, facing and travel. The answer says which bone follows which body part, so the
  agent can check the match and look at the frames.
- **Every command** of the command palette (Ctrl+K), like mirror pose, flip a bend, close the
  loop or make a hand or foot; undo and redo.
- **Look**: a picture of any frame or of the rig, with the bones drawn on it, so the agent
  sees what it did.
- **Appearance**: switch the editor between dark, light and following the system, and set the
  text size and accent colour (`appearance`), for example before taking an `editor_screenshot`.
- **Export**: the same formats as [the command line](exporting.md#command-line), with the Spine
  version (`spine_version`) and the length videos loop to (`video_seconds`).

For programmers: the tools are in `src/agent`; the live link carries them to the open editor
([protocol](../link/PROTOCOL.md)).
