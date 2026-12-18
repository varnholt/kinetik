# The dragon

![The dragon breathing fire](media/dragon/hero.gif)

An end boss for a side-view game, made in Kinetik to show what one character can do.
Open `examples/boss/spine/boss.kinetik.json` and press play.

The dragon's parts were drawn by scripts and painted over with the Stable Diffusion XL base model, all run locally.

## What it shows

- **A spine on a path**: tail, body and neck are one chain of 24 bones following a path
  ([paths](paths.md)). Six path points pose the whole dragon: lift the neck, curl the tail,
  drop the body to the ground. The chain ends at the neck, so the head turns on its own.
- **Legs on IK**: four legs, each a two-bone chain reaching for a target on the ground. The
  body moves, the claws stay planted.
- **Meshes**: the long body and both wings bend smoothly ([meshes](meshes.md)).
- **Follow-through**: wing tips, back spines and head fronds sway behind and settle
  ([follow-through](follow-through.md)).
- **Blend modes**: fire, embers, eye, throat and chest glow are drawn with **Add**, so they
  light up what is behind them ([colour and blend](part-keys.md)).
- **Colour keys**: the chest glows brighter before the fire, the body flashes red when hit and
  heats up orange in the phase change.
- **Skins**: `phase2` swaps body, head, jaw and legs for versions with glowing molten cracks
  ([skins](skins.md)).
- **Hit boxes and events**: the body and head carry hurt boxes; bite, fire, gust and tail each
  switch on their hit box for the frames that hit, and fire events (`bite`, `fire_start`,
  `gust`, `tail_hit`, `phase_2`, `fall`) a game can react to ([part keys](part-keys.md)).

## The animations

| Animation | Frames | What happens |
| --- | --- | --- |
| idle | 90, loop | slow breath, smoke from the nostrils, chest glow pulses |
| roar | 80 | rears back, wings spread, roars (`roar`) |
| bite | 40 | pulls back and snaps (`bite`, bite hit box) |
| fire_breath | 110 | breathes in with the throat glowing, then a stream of fire (`fire_start`, `fire_end`) |
| wing_gust | 60 | wings up, then a hard beat down (`gust`) |
| tail_sweep | 54 | tail rises and slams the ground (`tail_hit`) |
| hurt | 24 | flinches and flashes red (`hurt`) |
| phase_change | 100 | rears up, the body heats up, `phase_2`: switch to the `phase2` skin |
| death | 110 | staggers, wings collapse, the head falls, the eyes go dark (`fall`) |

![Phase 2: molten cracks glowing through the scales](media/dragon/phase2.png)
