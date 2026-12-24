# Follow-through: hair and cloth that sway

![The same wing gust without and with follow-through: with it, the spines and wing tips swing behind and settle](media/clips/follow-through.gif)

Hair, cloth, tails and ears swing behind the movement and settle by themselves.

- Select the first bone of the strand and click **Sway** in Properties. It and the bones below it
  now sway whenever an animation plays.
- Pick a style: **Soft hair**, **Stiff cloth**, **Heavy chain**, **Bouncy**. Fine-tune with the
  sliders (stiff or floppy, how fast it settles, light or heavy).
- The sway controls show on a bone that sways. Selecting a bone above it (a head with two
  braids) lists the strands that sway below it; click one to select it.
- It looks the same in every export.
- Want to edit the motion by hand? **Bake the sway to keys** (Ctrl+K finds it) turns it into keys.
- Sway keys (wind, gravity, mix and the other settings, and resets that let the sway start over)
  show in the timeline as one row per swaying bone. Select, move, copy, paste and delete them like
  any other key.
- The [mix preview](mix-preview.md) works the sway out on the mixed movement, as a game does: it
  swings through a crossfade and carries on when the mix starts over. Hitboxes follow the sway.

The root bone and bones moved by IK cannot sway. Saved as Spine 4.2 physics: the sway runs in the
same place among the IK and path constraints and in the same steps as in Spine's runtime, so a new
sway runs after all IK, and a Spine file keeps its constraint order.
