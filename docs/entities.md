# Entities

The GM's **Entities** button in **DM Commands** opens the shared left
[sidebar area](sidebar_windows.md), from below the music text to above Chat.
Drag its header to keep it in a custom position; the arrow beside Close returns
it to the sidebar. **New Entity** opens an editor for a name,
token sprite, type (NPC, Player or Monster), maximum health and current health.
Choose the token sprite from a scrollable image grid containing the four
original characters and all 72 portraits from the three monster sheets. The
selected image is highlighted and its name appears above the grid. Editing an
entity scrolls to its current image; Cancel/Escape discards image changes too.

The Entities window has **Token names** and **Health bars** checkboxes that
independently control these labels for all tokens, including newly created
entities, on the GM's and players' tabletops. Both start enabled. Clicking a
checkbox applies immediately and saves the setting with the campaign. The GM's
entity list and health editing remain available when tabletop labels are hidden.

Turning off **Health bars** also stops sending current and maximum token health
to players for every entity. Damage, healing, and maximum health edits still save
on the host. Hidden health changes alone do not send a token update, and movement,
other entity changes, new entities, and late-join snapshots omit health values.
Connected players retain their last received health internally; a player who
joins while health is hidden has placeholder values. Turning **Health bars**
back on immediately synchronizes current health to every connected player.
Turning off **Token names** alone keeps health updates active.

Names can contain up to 48 UTF-8 bytes. Health uses whole numbers, with a maximum
of 1–1,000,000 and current health between zero and that maximum. Invalid entries
keep the editor open and show an error. Cancel/Escape discards editor changes.

Each entity has its own row: a draggable token icon on the left, its name and
current/maximum health on the right, with **-10**, **-1**, **+1** and **+10** buttons
below. Damage stops at zero; healing stops at maximum health. Click the name to
edit the entity's properties, sprite or type. Right-click its icon or row in
the entity window, or its token on the map, and choose **Edit** to open the
same editor. The entity list scrolls, while its
title, close button and New Entity button remain fixed. The window fits above
Chat at smaller supported viewport sizes as well.

Drag the row's icon onto a complete tile in a gridded scene to place that entity.
Each entity has one map token: dropping the same row again moves that placement
instead of creating a copy. It can also move between scenes. Create separate
entities for multiple monsters using the same portrait. Dragging on the map
retains the existing smooth movement, distance preview and ownership checks.
New placements retain the fade/scale and dust animation; moving an existing
placement does not play dust.

On the map, white text with a dark outline shows the entity's name above its
token. A red rectangle below the token represents maximum health, overlaid by a
green rectangle proportional to current health. Name and health bar follow the
token's animated position, size and fade, and draw beneath the application UI.
With scene lighting enabled, players see a monster's name and health bar only
when its animated center is within an unblocked scene or token light source.
Walls, including rotated walls, can hide these labels. They reappear as the
monster moves into light. This applies to Monster entities; NPC and Player
labels keep their usual visibility. The GM retains labels in darkness, and the
global name and health-bar settings still apply. Turning scene lighting off
restores the normal label visibility.

The existing token context menu still assigns control to an online player.
**Remove token** removes only the map placement and keeps the entity available
in the window. **Delete Entity** in the editor removes the entity and its map
token. Ownership and roster icon preferences survive removing/replacing a map
placement. Players can move their assigned map tokens and choose their roster
icon; entity creation, editing, health changes, placement and deletion remain
GM-only. Ordinary entity types are descriptive; player control uses the existing
assignment action. Each joining player also receives one permanent **Player**
entity, owned by their login and linked to their character sheet. Reconnecting
reuses its ID, portrait, current health, placement and roster selection.
The GM can place or remove its map token, but cannot delete the linked entity
or transfer/unassign its ownership. Players can move their own placed character
token; they cannot place or remove it themselves.

Entities and health save automatically to the host campaign's `tokens.json`.
Existing tokens become editable entities using their portrait name and 1/1
health until the GM edits them. Names, sprites, health, types, ownership and
placements synchronize to connected players, including late joiners. A linked
player entity gets its name and maximum health from the sheet's mandatory
**Name** and **Max Health** attributes, including their defaults. Saving sheet
values or defaults updates the entity on all clients. A lower maximum clamps
current health; a higher maximum does not heal. The editor keeps name and type read-only for these entities. Name changes in
the character sheet update the entity. The GM can edit maximum health here;
saving also updates the linked Max Health field in the player's sheet. Sprite
and current health remain editable by the GM. A player
connecting before any sheet exists gets their login as the name and 1/1 health;
the link starts using sheet values when the sheet becomes available.

The existing version-1 file format gains optional `name`, `maxHealth`, `health`,
`kind` and `characterLinked` fields on each record. The root-level
`showTokenNames` and `showTokenHealth` booleans store the global visibility
settings and default to true for older campaigns.
`kind` is 0 (NPC), 1 (Player), or 2 (Monster).
A named entity with `scene: 0` is unplaced. All existing records retain their
stable IDs; entity IDs also identify their optional map token. The campaign
supports up to 512 entities. Writes remain atomic; failed validation or writes
preserve the previous state. The metadata file limit is now 256 KiB.

`TokensSync` format 4 added name length (`u8`) and UTF-8 bytes, maximum/current
health (`u32` each), and kind (`u8`) after each record's selected flag. Format 5
appends a `u8` character-link flag (0 or 1). Format 6 adds one global visibility
byte after the GM icon (bit 0: token names, bit 1: health bars) and includes each
entity's two health integers only when bit 1 is set. Format 7 appends a double
light radius in scene distance units to every entity record, including when
health is hidden. The entity editor exposes this radius; zero emits no light.
See [Scene lighting](lighting.md). Formats 2–5 still decode with visible names and
health bars, and their other legacy defaults. A snapshot containing 512 entities
with maximum-length names and owners fits within the packet payload limit.
The server continues to accept only token movement/roster-selection requests
from clients; clients cannot submit entity settings or health changes.

No dependency changes are required. Rendering uses the existing sprite opacity,
font atlas and rectangle APIs.
