# Sliders

A slider is a dial that plays an animation on top of whatever else plays. Use it for a flower that
opens, a head that turns, a blink, or a door that opens when a wheel is turned.

## Make one

1. Make the animation the slider plays, such as `open`, with keys only on the parts it moves.
2. Switch on Rig mode. Under **Properties > Sliders**, choose the animation in **Add a slider that plays ...**.
3. Drag **frame**: the character moves through the animation.

Without an animation open, **frame** and **amount** set how every animation starts. While animating,
they are keyed on the current frame, like a pose. Their keys have a row of their own in the timeline.

- **amount** says how much of the animation shows, from nothing to all of it.
- **add** adds its movement to the pose. Without it, the slider replaces the pose of the parts it moves.
- **loop** starts over past the last frame.

## Let a bone drive it

In Rig mode, choose a bone under **driven by** and what it does under **by its**: turning, moving,
scaling or shearing. **from, to** are the bone's values on the first and on the last frame of the
animation. At first a quarter turn or 100 pixels runs all of it.

Now animate that bone, and the slider follows.

## In games

Sliders need the Spine 4.3 runtime: choose 4.3 under **Export > Game runtime**. An export for an
older version leaves them out and says so. Sprite sheets, GIFs, videos and the web page show them
in any case. A character with sliders is saved as Spine 4.3 JSON; a binary `.skel` cannot hold them.

Renaming the animation keeps the slider. Deleting the animation deletes its sliders.
