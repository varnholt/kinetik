# Colour, draw order, events and hitboxes

![A hurt frame: the torso flashed red, a hitbox on the torso](media/part-keys.png)

Select a bone while animating; its part's settings are in **Properties**.

## Colour

- **Colour**: tint and transparency of the part, keyed on this frame. Keys fade into each other.
- One-click looks next to it: as drawn, **hit** (tinted red), invisible (faded out).

## Draw order

- **Ctrl+]** brings the part forward, **Ctrl+[** sends it back, on this frame only. An arm can go
  behind the body for one frame.

## Events

![New event: name it, or pick footstep, hit, spawn or sound](media/events.png)

- **Shift+E** or the flag in the timeline adds an event on this frame: footstep, hit, spawn.
- Optional values (a number or text) go with it, e.g. how much damage a hit does.

## Hitboxes

- **Add hitbox** under **Hitboxes** in Properties puts one on the selected bone.
- Drag its corners on the stage. Double-click an edge for one more corner, right-click a corner to
  remove it.
- **Shift+H** shows or hides them.

Events and hitboxes go into Spine JSON and, per frame, into the sheet JSON exports.
