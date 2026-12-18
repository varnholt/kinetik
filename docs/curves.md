# Shaping motion with curves

![The Graph: the hips' up and down move over a jump, with the handles of one key](media/graph.png)

- Select a bone, then switch the timeline to **Graph** (tab, or **Ctrl+G**).
- Each line is one value of the bone over time. Click a key to show its handles.
- **Drag a handle** to shape the motion: steep is fast, flat is slow, past the key overshoots.
- **Drag the curve itself** to bend it. Between two equal keys that raises a bump.
- **Right-click a key** for a preset: linear, hold, ease in/out, snappy, overshoot, anticipate.
- Move and scale: Y follows the easing of X. Click the chain next to **Move Y** to shape it on its
  own.
- **Pin** a bone to keep its curves in the Graph while you select others.
- Ctrl+wheel zooms the frames, Alt+wheel the values. Shift+wheel or the middle mouse button pans,
  the arrows button fits.

Curves are saved as Spine bezier curves and play back exactly as in the Spine runtimes.
