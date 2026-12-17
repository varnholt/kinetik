# Mix preview

See how your animations play together in a game, before you export.

![Idle crossfading into run, and a punch over a run](media/mix-preview.png)

- **One after another**: pick `idle`, press **Then**, pick `run`. The **mix** field is how long
  the crossfade takes (0.2 s is a good start).
- **At the same time**: **Add track** and pick `punch`. A higher track takes over the bones it
  moves; **strength** blends it with the tracks below.
- **Play**, **Start over** and **Repeat** work as in the timeline, at the timeline's speed.

Nothing here changes your animations. Game runtimes mix the same way (Spine's track entries and
mix durations), so set the same values in your game.
