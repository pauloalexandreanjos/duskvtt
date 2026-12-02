# Context menus

The GM can right-click a name in **Players Online** to choose **Open character
sheet** or **Kick player**. Sheet access requires an assigned character. Kicking
requires an active server and cannot target the GM. Players cannot access these
roster actions. Left-clicking a name continues to open its assigned sheet.

The menu closes with Escape, an outside click, a view change, or changes to the
roster or available actions. It consumes pointer and keyboard events so the PDF,
tabletop and dice bar beneath it do not respond. Actions use stable session IDs
instead of roster positions. A kicked client receives an explicit reason; other
clients receive the updated roster and remain connected. Saved character data is
preserved, and the player can rejoin.

Right-click a tabletop token and hover **Assign to player** to choose an online
player in a side menu. **Unassigned** clears the assignment. A player's selected
token appears beside their roster name; clicking your own icon opens a picker
of all your assigned tokens. Assignments and choices persist and sync. See
[Tabletop tokens](tokens.md).

## Reusable DuskUI API

```cpp
ui.openContextMenu(x, y,
    {{"Open", OpenAction}, {"Delete", DeleteAction, canDelete}},
    ownerComponent, objectId,
    {.width = 260, .rowHeight = 34});

// Route events to ui.processEvent before application pointer/shortcut handlers.
// ui.contextMenuOpen(), ui.contextMenuRect(), ui.closeContextMenu() expose state.
for (const auto &event : ui.drainEvents()) {
  if (event.type == dusk::ui::UIEventType::ContextMenuSelected) {
    // Resolve event.contextId, then perform event.actionId.
    // event.source retains the owner component's generational handle.
  }
}
```

Omit the owner and object ID for a menu on empty space. `ContextMenuStyle` accepts
an optional `StyleId` and font. Menu rows use solid normal, hover, pressed and
disabled colors; disabled options cannot be activated. Captions are cached across
openings. Menus clamp to the viewport and support scrolling, keyboard navigation,
and dismissal when the source is hidden, disabled or destroyed.

`ContextMenuItem::children` creates a hover-open submenu with an arrow. Children
open on the right or flip to the left at the viewport edge. Right/Left keys
open/close a submenu; Escape closes one level and Tab dismisses all levels.
Each level scrolls independently. `contextMenuRect(level)` exposes a level's
rectangle and `contextMenuDepth()` reports the number open. An entry's optional
`contextId` overrides the root ID when selected, including an explicit zero;
`icon` adds a UI resource beside its caption. Entries with children do not emit
an action themselves.

## Dependency change

The local DuskUI checkout includes the API, implementation, documentation and
regression tests. Since `external/` is ignored by this application, the changes
are preserved in [duskui-context-menu.patch](duskui-context-menu.patch). Apply
after the existing DuskUI patches, including the input auto-fit patch:

```sh
git -C external/duskui apply ../../docs/duskui-context-menu.patch
```

The submenu extension is preserved separately in
[duskui-context-submenus.patch](duskui-context-submenus.patch), applied after
the earlier DuskUI patches. Token ownership extends the token snapshot payload
and adds a player selection request; see [the protocol](event_protocol.md).
Kicking reuses the existing reliable rejection/disconnect and roster messages.
