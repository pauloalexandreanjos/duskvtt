# Token drop dust

`assets/sprites/dust.json` defines the `duskvtt-dust` texture from
`assets/dust.png` (1774 × 887 pixels). Its eight columns and four rows contain
32 frames, ordered left to right and then top to bottom.

The `drop` state plays `dust_01` through `dust_32` at 30 ms per frame with
`loop: false` (960 ms total). Each source rectangle is 218 × 218 pixels, inset
two pixels from its proportional grid origin to exclude the sheet's grid lines.
The original image is kept intact.

The artwork includes a dark background rather than fully transparent pixels.
Render its current frame using additive blending, then draw the token above it:

```cpp
dusk::SpriteState dust;
dust.play(sprite, "drop");
// Advance with elapsed milliseconds; discard the effect after 960 ms.
dust.update(elapsedMs);
renderer.drawTextureAdditive(target, texture, dust.currentFrame()->source,
                             destination);
```

The application loads this texture by absolute path along with the other
bundled assets, so campaign working directories do not affect lookup.
