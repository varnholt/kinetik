# Copy animations from another character

![Player and Relay walking side by side: the robot has the player's walk](media/clips/copy-animations.gif)

A walk made for one character fits another, even with other proportions and bone names.

To try the walk above, open **File > Open example > Relay**. Click the two-people button
above the animations list and choose `examples/player/spine/player.kinetik.json`.
Pick **walk** in the menu below the two previews. Relay takes longer steps in the same time.
The menu changes the preview only. The ticks under **Animations** decide what gets copied.
Relay has no separate eyes or hair, so the preview lists skipped keys for `eyes`,
`cowlick` and `hair_spike`. All 20 of Relay's bones have a match.

## Matching the characters

![Copying the player's animations onto Relay: the bones matched by name, both characters previewed](media/copy-animations.png)

- Click the two-people button above the animations list and pick the other character.
- Bones are matched by name, naming style and place in the skeleton. Front and back limbs (side
  view) go to the left or right limb drawn in the same place (front view). Bones with names that
  say nothing (`leg_upper_1`, `bone7`) are matched by where they are drawn.
- A character drawn facing the other way gets the mirror image of the motion: it walks the other
  way, and its knees bend the other way. **Mirror the motions** above the bone list shows what was
  found; change it if the preview walks backwards.
- Fix a wrong match: click the bone on this character, then its match on the other, or pick it in
  the list.
- Both play side by side. The motion is fitted to the new proportions, feet stay on the ground,
  knees and elbows bend the way the animation was made for.
- Untick the animations you don't want, then **Copy animations**. One undo takes it back.

From a script: `kinetik_cli retarget <from project> <to project> [animation ...]`. AI agents use
the `copy_animations` tool, which also answers how each bone matched.
