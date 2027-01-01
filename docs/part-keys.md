# Colour, draw order, events, hitboxes, masks and picture sequences

![A hurt frame: the parts keyed with a red tint](media/part-keys.png)

Select a bone while animating; its part's settings are in **Properties**.

## Colour

![The fire breath with the fire drawn normally (top) and with Add (bottom): Add brightens what is behind it](media/clips/blend-modes.gif)

- **Colour**: tint and transparency of the part, keyed on this frame. Keys fade into each other.
- One-click looks next to it: as drawn, **hit** (tinted red), invisible (faded out).
- **Tint black**: the colour the part's black pixels take, for a flash that lights up the shadows
  too. Tick it to turn it on; pick the colour while animating to key it on this frame. Its keys
  show in the dopesheet as "<part> tint black" and are saved as Spine's two-colour keys.
- **Blend**: how the part is laid over the parts behind it. **Add** and **Screen** brighten them, for fire, glow and light; **Multiply** darkens them, for shadow and soot. It belongs to the part, not to a frame, and is saved as Spine's slot blend mode, so game runtimes draw it the same way. The animation view, the previews and every export show it; Rig mode shows parts plainly.

## Draw order

- **Ctrl+]** brings the part forward, **Ctrl+[** sends it back, on this frame only. An arm can go
  behind the body for one frame.

## Events

- **Shift+E** or the flag in the timeline adds an event on this frame: footstep, hit, spawn.
- Optional values (a number or text) go with it, e.g. how much damage a hit does.

### Sounds

![The footsteps of a walk in the timeline, with their waveforms, and the event's popup](media/event-sound.png)

- **Choose a sound...** in the event's popup picks a WAV, OGG or MP3 file. The event plays it on
  every frame it is on; **Volume** and **Balance** (left to right) belong to the one frame.
- You hear it while the animation plays and when you move onto the frame. The waveform in the
  timeline shows how long it lasts.
- The speaker button and the volume in the corner of the timeline set how loud Kinetik is. They
  also are in **Edit > Preferences** and do not change the exports.
- MP4 and WebM videos contain the sounds. Animated PNGs cannot.
- Saving copies the sounds into `<name>_sounds` next to the character, and the Spine export puts
  them next to the game's skeleton.
- The browser page shows and keeps sounds, but does not play them.

## Hitboxes

- **Add hitbox** under **Hitboxes** in Properties puts one on the selected bone.
- Drag its corners on the stage. Double-click an edge for one more corner, right-click a corner to
  remove it.
- **Shift+H** shows or hides them.

Events and hitboxes go into Spine JSON and, per frame, into the sheet JSON exports.

## Masks

A mask is an outline on a bone: of the parts it cuts, only what is inside shows. Use it for light
that stays on a blade, eyes behind a visor or a body rising out of the ground.

- **Add mask** under **Masks** in Properties puts one around the selected bone's picture. It cuts
  that picture only, until you choose other parts.
- Drag its corners on the stage, while animating or in Rig mode. Double-click an edge for one more
  corner, right-click a corner to remove it.
- **Cuts from** and **up to** choose the parts it cuts, in the draw order from back to front.
- The eye shows or hides the mask on this frame (keyed while animating). Hidden, it cuts nothing.
- Type in its name to rename it. The command **Toggle masks** hides the outlines; masks still cut.

Only one mask cuts at a time, as in Spine's runtimes: one that starts while another still cuts is
ignored. Masks are saved as Spine's clipping attachments.

## Picture sequences

A sequence is one picture that plays numbered images: a flame, a blink, a spinning star.

- From files: in Rig mode, **Add a picture sequence...** and choose the numbered PNG images, such
  as `flame_01.png` and `flame_02.png`. They become one part.
- From a part that already switches between numbered pictures: select it, then **Play ... as one**
  under **Attachments** in Properties. Its animations look the same afterwards. Pictures of
  different sizes get copies of one size.
- **image** chooses the image shown without animation, or on this frame while animating.
- **plays** chooses how the images go on: hold, once, loop, ping-pong, or backwards. Without an
  animation open (in Rig mode) it sets this for every animation at once.

Parts that bend have to be made rigid first, and a picture that a skin replaces cannot join a
sequence.
