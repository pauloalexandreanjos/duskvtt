# Board measurements

The GM and players can right-click a complete tile on a gridded board and
choose **Measure**. A green ruler starts at that tile's center and follows the
mouse. Green text beside the endpoint shows straight-line distance using the
scene's distance per tile and unit, with exactly two decimal places. By default,
the endpoint snaps to the center of the tile under the mouse. Hold **Ctrl** to
use the precise mouse position instead; release it to snap again. This works
for local and shared rulers, including when the mouse stays still. Pan and zoom
keep the ruler in board coordinates. This measurement is local to its user.

The GM also has **Measure shared**. Its line and distance appear live on every
player's board, including for players joining while it is active. A player can
use their own local ruler while the GM shares one. Only the GM can change or
clear the shared ruler.

Left- or right-clicking anywhere dismisses the user's active ruler and consumes
that click, including clicks over UI controls. Escape also dismisses it. When
the GM dismisses a shared ruler, it disappears for everyone. Scene changes,
removing the grid, modal dialogs, focus loss, and session cleanup also discard
an active ruler. Measurement lines are temporary and are not saved.

The GM can right-click a complete tile on a scene with a configured grid and
choose **Create circle**. The circle starts with a one-tile diameter, centered
on that tile. Its center label shows the diameter using the scene's configured
distance per tile and unit (`mt` or `inch`).

Scrolling inside a circle changes its diameter by one tile per wheel step.
Scrolling down stops at one tile; scrolling up is capped at 4096 tiles. Fractional
trackpad steps accumulate into whole-tile changes. Scrolling outside circles
continues to zoom the board. UI panels, open PDFs and modal dialogs retain their
normal pointer behavior.

Right-click inside a circle and choose **Remove measure mark** to remove it.
Token context menus also contain the measurement actions when a token occupies
the clicked tile. When circles overlap, the newest circle under the pointer
receives resize and removal actions.

Circles follow the board's pan and zoom and appear only on their own scene.
Players see the same markers, including when joining late; only the GM can
create, resize or remove them. Measurements are temporary session state and
clear when the session ends. They do not change campaign assets or saved scenes.
There can be up to 64 marks across the session's scenes.

The application renders circles with the existing DuskGPU quad and font-atlas
APIs. No dependency changes are required.

`VTT_MEASUREMENTS` (event 28) is a reliable, server-only snapshot: nonzero revision
(`u64`), count (`u16`, at most 64), then each mark's unique nonzero ID (`u32`),
scene ID (`u32`), center X/Y (finite nonnegative binary64 values carried in
network-order `u64`), and diameter in tiles (`u16`, 1–4096). A trailing presence
flag (`u8`, 0 or 1) optionally carries the GM's shared line: scene ID (`u32`)
and start/end X/Y (four finite nonnegative binary64 values in network-order
`u64`). A zero flag clears the shared line. Older circle-only snapshots still
decode. Cursor updates are limited to about 30 per second; starting and clearing
the line publish immediately. Clients accept newer revisions only. The server
does not register client-supplied measurement events.

Verification: `MeasurementGeometry.*`, `MeasurementProtocol.*` and
`MeasurementSession.*` cover circular hit testing, packet validation, GM
permissions, synchronization, late joins, session cleanup, context-menu actions,
whole-tile scrolling, ruler distance and mouse tracking, local versus shared
behavior, click dismissal, and stale menus after changing scenes.
