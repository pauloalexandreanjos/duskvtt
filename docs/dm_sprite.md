# DM sprite

`assets/sprites/dm.json` defines the `duskvtt-dm` texture from `assets/dm.png`
(1774 × 887 pixels). The eight portraits form one horizontal row. Frames crop
the large transparent vertical margins using `y: 318`, `height: 245`.
Horizontal edges follow the sheet's proportional eight-column boundaries;
widths are 221 or 222 pixels, without overlapping neighboring portraits.

Each frame has a matching single-frame state, `dm-01` through `dm-08`.
Expression aliases, in left-to-right order, are:

1. `idle`
2. `thinking`
3. `eyes-closed`
4. `smiling`
5. `talking`
6. `laughing`
7. `laughing-hard`
8. `angry`

These states hold their frame without looping. `cycle` loops through all eight
at 100 ms per frame (800 ms total).

The application loads these eight static expressions as UI resources. The DM's
icon in Players Online defaults to `idle`; clicking it opens the expression
picker without requiring an assigned token. The selected expression is saved
in the campaign's `tokens.json` as the independent `dmIcon` index (0–7) and
synced to connected players. Only the DM can change it. This uses existing
DuskUI sprite resources and context menus, with no dependency changes.

```cpp
auto &textures = renderer.textures();
textures.load("duskvtt-dm", "/absolute/path/to/assets/dm.png");
const auto id = renderer.sprites().load(
    "dm", "/absolute/path/to/assets/sprites/dm.json", textures);
// Handle a failed sprite load or texture upload before drawing.
if (id != dusk::INVALID_SPRITE_ID && textures.execute()) {
    dusk::SpriteState state;
    state.play(renderer.sprites().access(id), "idle");
}
```
