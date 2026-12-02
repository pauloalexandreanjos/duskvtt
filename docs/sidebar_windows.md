# Sidebar windows

Library, Entities, Items / Inventory, Music Player, and Request Roll share the area on the left
between the music playback text and Chat. Docked windows slide in and out over
0.22 seconds using the Entities easing curve. The left frame is tucked 12 pixels
off screen. Opening another docked window replaces the one currently there.
Chat, Commands, and Players Online keep their separate layouts.

Drag a window by its header to give it a custom position. It then stays open
when another sidebar window opens. Closing and reopening it preserves its
position and size, including when the application window is resized. A button
with the `arrow-down-left` icon appears immediately left of Close. Click it to
return the window to the sidebar, replacing any window docked there and playing
the slide animation again.

Window positions and docked/custom states belong to each client's UI and remain
in memory when windows close. They are not synchronized with the campaign or
saved across application restarts. Both roles use the same behavior for their
available windows; Entities, music controls, and roll requests remain GM-only.
Entities now opens from DM Commands. Request Roll is a regular window, so the
board and other controls remain usable while selecting recipients.

`Views::sideWindows` stores each window's open state, animation progress, and
placement ownership. Register a new sidebar window with `registerSideWindow`,
open/close it with `showSideWindow`, and call `updateSideWindow` with elapsed
seconds each frame. Observe DuskUI placement changes with `layoutSideWindows`
after UI pointer dispatch, before automatic layout can overwrite a drag.
Window content follows its container's size. Full-screen character/scene editors
and PDFs placed on the tabletop keep their own layouts.

Titles and close icons use the shared [window header helpers](window_headers.md).
Their offsets and the return arrow's spacing are configured in
`src/window_header.hpp`.

The backpack button in Commands opens Items / Inventory. The DM uses **New Item**
to choose among the 93 sprites in `assets/sprites/items.json`, set its name and
light radius, and allow player pickup and dragging independently. Drag an item
from the grid onto a gridded board to place it; click it to edit. Right-click
offers editing, giving to an online player, removing from the board/inventory,
and deleting the item. The DM can move or remove items regardless of their
player permissions.

Players see only their own inventory in this window. Right-click a board item
and choose **Pick up item** when permitted. Drag inventory items onto the board
to drop them; the dragging permission controls both dropping and moving board
items. Giving or picking up an item removes it from the board. Items and saved
inventories persist in the campaign's atomic `items.json` file, with at most
400 instances per campaign.
