# Pixel art

Kinetik can turn your smooth animation into pixel-art sprites. You animate the large art as
usual; Kinetik draws the sprite for every frame.

![The walk and the run as smooth frames and as the pixel-art sprite, scaled up 6 times](media/clips/pixel-art.gif)

## Switch it on

Tick a pixel art format in [Export](exporting.md) (**Ctrl+E**), or open
**View > Pixel preview**. The character in `tests/data/player` of the source code already exports pixel art.

## Pixel preview

- The **Pixel preview** tab on the right shows this frame as the game will draw it.
- Check it while you pose: a hand that reads well large can vanish at sprite size.
- The [Mix preview](mix-preview.md) shows the sprite too while pixel art is on.

## Palette and pixel scale

- Each sprite pixel takes the most common palette colour of its block of large-art pixels, then
  gets a fresh 1 px outline.
- **Pixel scale** is how many large-art pixels make one sprite pixel.
- Palette, pixel scale, sprite cell and origin are saved in the project file.

## Reference sheet and ghost

- Add a hand-drawn sprite sheet as a reference to compare against.
- The **Reference ghost** button on the stage lays the drawn frame over your character.
- The **Pixel grid** button shows one cell per sprite pixel.

## Export

<img src="media/export.png" alt="Export: pixel art sheet" width="380">

Pick **Pixel art sheet** at the top of Export. You get:

- a sprite sheet with an `animations.json` list, facing right and mirrored left (`_r`, `_l`)
- Aseprite / TexturePacker JSON for Phaser, Godot and other importers
- a GIF of each animation, like this jump:

  ![The jump: character and sprite](media/jump.gif)

- single sprite frames, if you tick them

Events and hitboxes of every frame go into the sheet JSON. From scripts:
`kinetik_cli export <project> --format engine,aseprite,gif,frames`.
