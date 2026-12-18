# Mix preview

See how your animations play together in a game, before you export.

![A mix: idle crossfading into run, with a punch on a second track](media/mix-preview.png)

- Open the **Mix preview** tab on the right. It shows the pixel art sprite when the project
  [exports pixel art](exporting.md), otherwise the smooth, full-size art.
- **One after another**: pick `idle`, press **Then**, pick `run`. The **mix** field is how long
  the crossfade takes (0.2 s is a good start).
- **At the same time**: **Add track** and pick `punch`. A higher track takes over the bones it
  moves; **strength** blends it with the tracks below.
- Each mix is a tab, kept in the project. **+** starts a new one; double-click a tab to rename it.
- The speed field sets how fast this mix plays. **GIF** saves it as a GIF in the export folder.
- `kinetik_cli mix <project> [mix ...]` writes the same GIFs from scripts.

Nothing here changes your animations. Game runtimes mix the same way (Spine's track entries and
mix durations), so set the same values in your game.
