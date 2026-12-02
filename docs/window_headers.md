# Window headers

`src/window_header.hpp` contains the shared header helpers. All framed windows,
dialogs, and sidebar panels use them for their titles and close icons.

To move these controls across all windows, change the defaults in
`WindowHeaderLayout` near the top of that file, then rebuild and restart:

| Field | Effect when increased |
| --- | --- |
| `titleX` | Moves titles right from the window's left edge. |
| `titleY` | Moves titles down from the window's top edge. |
| `closeRight` | Moves close buttons left, farther from the right edge. |
| `closeY` | Moves close buttons down from the top edge. |
| `closeSize` | Enlarges the close button and adjacent header buttons. |
| `buttonGap` | Increases the gap between Close and the return-to-sidebar arrow. |
| `titleButtonGap` | Reserves more space between titles and header buttons. |

Positions are logical UI pixels, independent of sprite-sheet resolution. For
example, set `titleX = 20`, `titleY = 12`, `closeRight = 12`, and `closeY = 9`
to move every title right/down and every close icon left/down. `titleHeight`
controls the title's label height, while `titleRight` is its right margin when
there are no header buttons. Content margins and the window's drag region are
configured separately; reserve enough room for the header when moving it down.

From the repository root, rebuild with `cmake --build --preset vcpkg --target duskvtt -j 4`,
then restart the VTT to create the windows with the new defaults.

Create a new window's header with:

```cpp
const auto header = app_ui::createWindowHeader(
    ui, theme, window, "Inventory", CloseInventory, "Close inventory");
if (!header)
  return false;
```

The function creates a styled title and a close icon in the window's outer
layer, so content scrolling does not move them. `header.title` and
`header.close` are the normal DuskUI handles. The close button emits the action
you passed. Omitting the action creates a title-only header.

For a sidebar window, pass `1` as the final `extraButtons` argument to reserve
room for its return arrow. `windowHeaderButtonPlacement(1)` positions that arrow
next to Close using the same offsets and size.

After resizing a window, call `positionWindowHeader(ui, header)` to refit the
title width and reapply the shared positions. It preserves each control's
visibility and enabled state. Full-screen editor headings with Back buttons and
the floating PDF page controls retain their separate page layouts.
