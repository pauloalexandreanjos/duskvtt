# Scene and zoom controls

The scene selector stays centered at the top of the tabletop. Players see the
active scene name in the same 240 × 42 area, with white text over a black
background at 70% opacity. The name follows the existing scene synchronization.

The compact **Fit** button uses the alternate (`btn-alt`) style and sits
immediately left of zoom out. Zoom out is left of the centered scene selector
or label, and zoom in is on its right. Both zoom buttons are 32 × 32 and use the
provided SVGs, rasterized at their displayed size of 24 × 24, with the `zoom-icon` none style: white normally, gold
on hover, and grey while pressed. Hints and camera actions remain available.
On narrow windows, the Commands reopen button moves to the upper left to avoid
covering these controls.

DuskUI now accepts optional per-state `iconColors` in button styles. This uses
its existing renderer tint pipeline; DuskGPU needs no changes. The extension is
already applied to the local checkout and is preserved in
[duskui-button-icon-colors.patch](duskui-button-icon-colors.patch), including
loader validation, style editor support, documentation and focused tests.
After restoring the existing dependency patches, apply this incremental patch
from the application root:

```sh
git -C external/duskui apply ../../docs/duskui-button-icon-colors.patch
```
