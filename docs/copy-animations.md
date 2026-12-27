# Copy animations from another character

![The storm mage and the ninja walking side by side with the same walk](media/clips/copy-animations.gif)

A walk made for one character fits another, even with other proportions and bone names.

The picture shows the storm mage's walk on the ninja. To try it yourself, open **File > Open example > Ninja**.
Click the two-people button above the animations list and choose
`examples/storm_mage/spine/storm_mage.kinetik.json`.
Pick **walk** in the menu below the two previews.
The menu changes the preview only. The ticks under **Animations** decide what gets copied.
The ninja has no staff, cape or skirt, so the preview lists their keys as skipped.

## Matching the characters

![Copying the storm mage's animations onto the ninja: the bones matched by name, both characters previewed](media/copy-animations.png)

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
