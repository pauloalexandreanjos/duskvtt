# Tabletop tokens

The token palette has been replaced by the GM's **Entities** window. See
[Entities](entities.md) for creating entities, assigning portraits, changing
health and dragging their token icons onto the map. Each entity has one optional
map placement; the underlying movement, assignment and roster controls described
below remain available.

Players without an assigned roster token display the default portrait from
`assets/noface.png`, defined with a tight square crop in
`assets/sprites/noface.json`. Removing their last assigned token restores this
portrait, keeping every roster row's icon visible on all clients.

The GM's **Entities** toggle sits on the left, above Chat. It opens and closes a
scrollable entity list with a 220 ms slide from the left edge. It stays above
Chat when the window is resized. Players can drag tokens assigned to them;
entity management, assignment and removal controls remain available only to the GM.

Choose a scene with a configured grid, then drag an entity's portrait onto the table. The
four portraits come from `assets/sprites/tokens.json`; each uses its idle state.
Repeated drops move the same entity; create another entity for an independent copy.
A preview at 50% opacity follows the pointer and
snaps to a grid cell when the drop is valid. One token occupies one tile and
follows the table's zoom and pan.

In the Scene Creator, set **Distance per tile** and choose **mt** or **inch**
when creating a scene, or edit those settings for an existing scene. Positive
fractional amounts are supported. The setting is saved in `scenes.json` as
`distancePerTile` and `distanceUnit` and synchronized with the scene library.
Older scenes default to 1 mt per tile until edited. Changing the unit uses the
entered amount in that unit without converting it.
Scenes saved with the previous `cm` label load as `mt`, preserving the configured
amount; future saves use `mt`.

Movement distances use exactly two decimal places. Dragging an existing token
shows its movement distance in green beside the
destination preview, with a green line connecting the current and destination
tile centers. The line and label follow pan and zoom and disappear together
as soon as the token is released, the drag is canceled, or the destination is
invalid. The token continues its 350 ms glide after release. Each horizontal, vertical or diagonal tile
step costs the same amount: distance is the larger of the column and row
differences times the distance per tile. For example, moving 3 columns and
2 rows costs 3 tiles. Invalid drops and palette placements have no distance
label. Text uses the existing 22px roster atlas with a green draw color and
a dark outline; no additional font atlas or dependency changes are needed.

Moving a placed token glides it from its current tile to the new tile over
350 ms, easing in and out. The original token stays visible while its controller drags
its translucent destination preview. Once released, the token travels across
the table without a dust burst. New placements from the palette still appear
at the chosen tile at 125% size and quickly ease down to the normal tile size
over 180 ms, staying centered and fading from 50% to full opacity over the same
interval. Connected players see the same drop animation;
existing tokens loaded with a scene start at their normal size.

Connected players animate position changes from the existing token snapshots.
Saved positions update immediately; interpolation affects drawing and hit
detection. Clicking or redirecting a moving token uses its visible position,
and a new move starts there. Concurrent tokens animate independently. Removal,
scene/campaign changes, and leaving the tabletop clear pending animations;
loading existing tokens establishes their saved positions without replaying
movement. Interpolation uses the existing position snapshots without additional
movement messages.

A newly added token plays the `drop` state from `assets/sprites/dust.json` once
underneath it, with concurrent additions animating independently. Moving or
re-dropping an existing token does not play dust. The effect spans two tiles,
follows the table's pan and zoom, and expires after 960 ms. Invalid/cancelled
drops and failed saves do not play it. Connected players play dust for new
placements from the existing token snapshots; joining or switching scenes does not replay
effects for saved tokens. Effects are temporary and are not saved to a campaign.

The GM can drag any existing token; players can drag any of their assigned
tokens on the active scene, including those not selected as their roster icon.
Only the GM can right-click a token and choose **Remove token**.
Escape cancels a drag; when no drag is active, Escape closes
the palette. Releasing over Chat, another panel, a PDF, outside the scene, or a
partial edge cell cancels the drop. Gridless scenes and scenes without a tile
size disable placement. Their existing token data is retained while hidden.

Right-click a token as GM and hover **Assign to player** to open a side menu
of online players, excluding the GM. Choosing a name assigns the token; choosing
**Unassigned** clears ownership. Character-sheet player entities keep their
owner permanently, so their assignment entry is disabled. Each token has one owner, and each player can
own multiple tokens across campaign scenes. Assignments use player names and
survive reconnects and campaign reloads.

The player's chosen token appears to the left of their name in **Players Online**
on every client. The first assigned token is selected automatically. Clicking
your own roster icon opens a picker with icons, portrait names, token IDs and
scene names for all your assigned tokens; `*` marks the displayed one. Choosing
an entry saves and syncs your choice. Other players' icons do not open a picker.
Reassigning or removing the displayed token selects a remaining token, or hides
the icon if none remain. Ownership and roster changes dismiss stale menus.
Assignment grants movement to the owner while the GM retains control of every
token. Ownership loss, removal, scene changes and modal dialogs cancel active
drags. Requests carry the token, scene and destination; the host checks the
logged-in player's current ownership and the active grid before saving and
broadcasting a snapped position. Players wait for the host's accepted position
and use the same smooth movement animation as the GM. Players cannot create,
remove, assign or unassign tokens.

The DM always has a roster icon from `assets/sprites/dm.json`, even with no
tokens in the campaign. Clicking their own icon opens a picker of all eight DM
expressions. The selection is saved with the campaign and shown to every player,
including late joiners. Players cannot change the DM's icon. This is independent
of token ownership and does not add the DM to the token-assignment submenu.

Players Online uses a transparent container with 48-pixel icons and a dedicated
22-pixel `quest-large` glyph atlas for names. Wrapping and row heights use that
atlas's measurements; names are centered vertically alongside their icons.
The panel retains its title, close button, dragging, resizing and scrolling.

Placements, moves and removals save automatically to the host campaign's
`tokens.json`, independently of character sheets and scene artwork. Other
players receive reliable state snapshots; joining and reconnecting players
receive the current tokens. All clients use the application's bundled portrait
sheet; token metadata also carries entity identity, health and ownership
(see [Entities](entities.md)).

```json
{
  "version": 1,
  "dmIcon": 0,
  "tokens": [
    {"id": 1, "scene": 1, "portrait": 0, "x": 96, "y": 160,
     "owner": "Alice", "selected": true}
  ]
}
```

Coordinates identify a token's center in the original scene image pixels.
Portrait indices follow sheet row order: human, red-haired elf, dwarf,
silver-haired elf. Token IDs are distinct from scene and character IDs.
Campaigns support up to 512 tokens across their scenes. Saves replace the file
atomically; failed saves preserve the previous state. Older campaigns receive
an empty index when opened. Continue validates metadata before replacing the
current session.

`owner` is empty for unassigned tokens. `selected` marks the roster choice, with
at most one selected token per owner. Old version-1 files without these fields
continue loading as unassigned tokens. Ownership names follow player-name limits
and compare without ASCII case distinctions. Token selection requests are
authorized against the logged-in peer; only the GM can assign or unassign.
The optional `dmIcon` is an index from 0 to 7 in `vtt::DmPortraits` order;
older files default to 0 (`idle`). Token changes preserve the icon. Invalid
icon settings and failed saves preserve the previous campaign state.

Drag previews use DuskGPU's `drawSpriteOpacity` and its texture opacity fragment
shader. The shader multiplies source alpha without changing its colors; placed
tokens use the normal sprite renderer. The dependency changes are preserved in
`docs/duskgpu-texture-opacity.patch` because the local dependency tree is ignored
by this repository.

Dust uses DuskGPU's positioned `drawTextureAdditive` overload so the sheet's
dark background does not darken the tabletop. This small dependency extension
reuses the existing light-composite shader and is preserved separately in
`docs/duskgpu-positioned-additive.patch` (apply after the opacity patch).

Hover submenus, per-entry context IDs and menu icons extend DuskUI. These changes
are preserved in `docs/duskui-context-submenus.patch`, applied after the earlier
DuskUI patches. No new DuskGPU changes are needed for assignment.
