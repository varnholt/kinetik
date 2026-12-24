# Live link

![The live link popup in the status bar, switched on](media/live-link.png)

See every edit in your running game at once, without exporting.

- Click **Live link off** in the status bar and tick **Send my edits to running games**.
- The game needs a live link client. Ready-made ones for Godot, Unity and C++ are in
  [link/clients](../link/clients).
- The game gets the character after every edit and can follow the animation shown in Kinetik.
- Only games on this computer can connect, unless you tick **Allow games on other computers**.
- Tick **Let AI agents edit** to let an agent like Claude Code work in this editor
  ([AI agents](ai-agents.md)).
- The port and these choices are also in **Edit > Preferences** (Ctrl+,).

For programmers adding it to another engine: [the protocol](../link/PROTOCOL.md).
