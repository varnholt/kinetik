# Copy animations from another character

![Copying the player's animations onto a character with other bone names](media/copy-animations.png)

A walk made for one character fits another, even with other proportions and bone names.

- Click the two-people button above the animations list and pick the other character.
- Bones are matched by name, naming style and place in the skeleton. Front and back limbs (side
  view) go to the left or right limb drawn in the same place (front view). Fix a wrong one: click
  it on this character, then its match on the other, or pick it in the list.
- Both play side by side. The motion is fitted to the new proportions, feet stay on the ground,
  knees and elbows bend the way the animation was made for.
- Untick the animations you don't want, then **Copy animations**. One undo takes it back.

From a script: `kinetik_cli retarget <from project> <to project> [animation ...]`.
