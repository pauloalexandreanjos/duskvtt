# Event protocol demo

Follow [the build prerequisites](../README.md#requirements), then build and run
from the repository root:

```sh
cmake --preset vcpkg
cmake --build --preset vcpkg --target event_demo duskvtt_tests
./build/vcpkg/event_demo
./run_tests.sh
```

The demo has a client ENet host, a server ENet service thread, and a game thread.
The client sends `LOGIN` and `PING`. The server validates each packet and puts
the typed event into an SPSC queue. The game thread drains and handles both
events. The session number comes from `PeerSessions`, never from packet data.

The wire header is eight bytes, all in network byte order: version `u16`,
event type `u16`, payload length `u32`. A packet must contain exactly the
declared payload length. Version 1 supports at most 65535 payload bytes; keep
ordinary UDP messages around 1200 bytes. ENet reliable delivery can fragment
larger messages. Text fields have explicit `u16` lengths and fixed maximums.

To add an event, add a value to `EventType`, define its structure and
`EventCodec<T>` specialization (see `demo_events.hpp`), and include the type in
the `EventManager<QueueSize, Events...>` list. The manager list is the parser
registration table. Existing event codecs and handlers need no edits.

Each manager is owned by one network producer and one game consumer. The
network thread alone calls `route`/`enqueue`, and the game thread alone calls
`drain`/`buffer`. A buffer has at most `QueueSize - 1` items and is reused each
tick. Queue overflow is reported by `RouteResult::overflow`; callers can count
or disconnect repeat offenders. If the server uses multiple network threads,
give each producer its own manager and merge on the game thread, or use an
explicit synchronized fan-in before a single producer enqueues events.

## VTT application events

`duskvtt` uses the same packet framing, codecs, and typed event manager. VTT
payloads are in `src/vtt_events.hpp`; the ENet session is in `src/vtt_session.*`.

| ID | Event | Direction | Payload |
| --- | --- | --- | --- |
| 10 | Join | Client → server | Name, at most 32 printable ASCII bytes |
| 11 | Welcome | Server → client | Nonzero player ID (`u64`), followed by the UTF-8 campaign name (1–128 bytes) for stored campaigns |
| 12 | Roster | Server → clients | Count (`u8`, 1–17), then ID (`u64`) and name for each player |
| 13 | ChatSubmit | Client → server | Valid UTF-8 text, at most 256 bytes, without control characters |
| 14 | ChatMessage | Server → clients | Sender ID (`u64`), sender name, UTF-8 text (same constraints as ChatSubmit), optional kind (`u8`: 1 = system, 2 = roll), optional roll groups (see below) |
| 15 | Reject | Server → client | Reason, at most 256 printable ASCII bytes |
| 16 | AssetSync | Both directions, restricted by subtype | Subtype (`u8`), generation (`u64`), then subtype fields below |
| 17 | SceneSync | Server → clients | Subtype (`u8`), scene revision (`u64`), then Begin/Entry/End fields below |
| 18 | ChatHistorySnapshot | Server → joining client | Count (`u8`, 0–100), then length (`u16`) and complete ChatMessage packet for each entry |
| 23 | TokensSync | Server → clients | Nonzero revision (`u64`), format (`u8`, now 7), count (`u16`, 0–512), DM icon (`u8`), visibility flags, then token/entity records; format 7 adds emission radius (see [Entities](entities.md) and [Lighting](lighting.md)) |
| 26 | MusicState | Server → clients | Revision (`u64`), playback (`u8`), asset path length (`u16`) and UTF-8 bytes, position/duration/volume (three binary64 values in network-order `u64`) |
| 28 | Measurements | Server → clients | Revision (`u64`), count (`u16`, 0–64), then circle ID/scene ID (`u32` each), center X/Y (two binary64 values in network-order `u64`) and diameter in tiles (`u16`, 1–4096); see [board measurements](measurements.md) |
| 29 | ItemsSync | Server → clients | Nonzero revision (`u64`), format (`u8`, 1), count (`u16`, 0–400), then item records: ID/scene (`u32` each), sprite (`u8`), flags (`u8`: pickable=1, draggable=2), X/Y/light radius (three binary64 values), name and owner (each a `u8` byte length plus bytes) |
| 30 | ItemRequest | Client → server | Item ID/active scene ID (`u32` each), operation (`u8`: move=0, pickup=1, drop=2), X/Y (two binary64 values). The host checks current location, inventory ownership and player permissions using the authenticated peer. |

Item names contain 1–48 UTF-8 bytes; owners use the existing 32-byte player-name
rules. An item has either a board scene or an inventory owner, or neither while
stored in the DM's item list. Item snapshots include inventories on initial join
and after accepted changes. Board positions snap to tile centers. Inventory
owners are compared case-insensitively, so reconnecting with different name
capitalization retains access. Failed or unauthorized requests keep the saved
state and return the authoritative snapshot.

Other strings use the existing `u16` byte-length prefix. The DM has ID zero; network
players receive nonzero IDs from `PeerSessions`. Join requests do not include
credentials, and ChatSubmit does not include a sender identity. Reserved name
DM and duplicate names (case-insensitive), including the chosen host name, are
rejected. The host can choose a name when creating or continuing a campaign;
blank uses `DM`. The chosen name follows the same 32-character ASCII limit and
travels in the existing roster/chat sender fields. Host identity and permissions
remain tied to ID 0, regardless of that name. A peer must complete
login before its chat packets are queued. All accepted chat and roster events
are delivered reliably on ENet channel zero. Unsupported event directions are
ignored; application state never uses client-supplied roster/sender data.

Player presentation colors come from the fixed eight-entry palette in
`src/player_colors.hpp`: coral, orange, yellow, lime, green, teal, sky blue and
blue. ID zero always uses the separate purple DM color. Nonzero server-issued
IDs cycle through the palette using `(id - 1) % 8`, without a random-number
generator. `Player::color()` derives the same color from roster and chat sender
IDs on every client, including for departed senders. Colors repeat after eight
IDs; reconnecting receives a new ID and may change color. Neither Join nor
ChatSubmit accepts a color, and the wire format is unchanged. Online names and
ordinary chat lines use these colors; system notices and roll results retain
their dedicated blue and gold styles.

Chat limits count encoded bytes, so multibyte characters consume more than one
byte. Chat serialization, packet parsing and session handlers validate UTF-8,
rejecting malformed sequences and C0/C1 controls. Other text fields retain their
printable ASCII validation. Packet framing and byte-length prefixes are unchanged.
Plain player messages omit the kind byte and retain their original payload.
System and roll messages append a kind byte. New roll messages then append a
zero marker (`u16`), group count (`u8`, 1–20), and each group's dice count (`u8`)
and sides (`u16`, 2–1000), chosen by the host from the parsed command. Counts
must be positive and sum to at most 20. Current hosts then append the individual
result count (`u8`, equal to the total dice count), followed by one `u16` value
per die in expression order. Each value must be between 1 and its term's side
count; the host uses these same values to calculate the chat total.
Unknown markers, invalid/truncated groups or results, mismatched counts,
roll metadata on non-roll messages, or trailing data are rejected. Legacy rolls
with a nonzero single-side-count field still decode as one die. Group metadata
without values can animate, but has no numeric overlay; rolls without metadata
decode as chat but do not animate. Older clients without individual-result
support cannot decode the extended messages. ChatSubmit still carries only text and rejects a kind byte. The server
ignores all client-sent ChatMessage events, so text cannot select system styling.

Chat text beginning with `/` is parsed as a command. `/roll NdM [+ NdM ...]`
accepts 1–20 dice in total and 2–1000 sides per die, with optional spaces around
`+` (for example `/roll 2d4 + 1d6` or `/roll 1d6+1d4`). Clients send
the command text in ChatSubmit; only the host generates random die values and
broadcasts the resulting text in ChatMessage, attributed to the submitting
player with the roll kind. Results show the total and dice expression, e.g.
`Alice rolled 20 (1D20)` or `Alice rolled 9 (2D4 + 1D6)`, in a distinct gold system
style, without a player-message colon. Local syntax errors preserve
the input and use the application's error display. The host independently
validates every submission; errors from a modified client are sent only to that
client as a Server chat message with the system kind, without ending its session.

The DM archives the latest 1,000 accepted shared messages, including roll results,
in `<campaign>/chat-history.bin`. Local server logs and private command errors are
excluded. Each successful login receives exactly one ChatHistorySnapshot containing
the newest 100 entries (or all entries when fewer exist), oldest first. Only the
joining peer receives it. Records are bounded to 512 bytes and use the existing
ChatMessage framing and validation. Empty histories send a zero count. Unknown
types, oversized counts/records, truncation and trailing data are rejected.
Clients process this snapshot before any live chat in the same poll and reject
repeated snapshots. Historic rolls retain text, authors, colors, dice and results
without generating new roll notifications, animations or sound. Clients cannot
submit history snapshots. The normal on-screen chat buffer remains 200 entries.

The archive uses the nine-byte magic/version `DUSKCHAT` followed by byte `1`, a
big-endian message count (`u16`, at most 1,000), and length-prefixed (`u16`) complete
ChatMessage packets. Writes use a temporary file beside the archive and atomic
replacement. The reader bounds file/record sizes and rejects corrupt files or
links. Continue restores the archive and the newest 200 display entries before
hosting; campaigns without an archive start empty. Archive-save errors are shown
while messages remain available in memory; a later message retries saving the
retained history. This file stays outside `assets/` and is not asset-synchronized.

The bottom dice bar permits 0–20 of each supported die type. Its Roll action
splits selections exceeding 20 total dice into valid `/roll` commands; a full
selection sends six commands for 120 dice. Each batch uses the existing host
validation and result broadcast, with no new event or payload format.

Receiving a live roll-kind message increments local roll counters and records each
animated die's side count, individual value and monotonic sequence in a bounded
120-entry notification history. Expression order is preserved even across
unsupported die types. Presentation consumes new notifications independently of
chat history size. Each D4, D6, D8, D10, D12 or D20 gets its own animation and
random direction; other side counts have no animation and do not fall back to
D20. At the end of the two-second roll, the final sprite stays in place while
its actual result appears over it, fitted to the die's dimensions. The gold,
dark-outlined number holds for 350 ms and fades to transparent over 1200 ms;
then the effect is removed. Numbers render from a separate 96-point glyph atlas,
fitted to the die's screen bounds without replacing the default UI atlas.
The number follows local pan/zoom. Each client
chooses only cosmetic directions; the host's individual values are shared by
all clients and are never inferred from the chat text or generated again.

Stopping the DM server disconnects all peers with ENet disconnect data `1`,
then releases the host. Clients clear their assigned identity and roster and
return to login with a server-stopped message. The DM retains the campaign and
can restart on the same port. Start/stop chat logs are local presentation entries
with a system style; they are not broadcast. Clients cannot submit a system kind.

The application services a bounded number of ENet events per tick with timeout
zero, then drains typed buffers on that same thread. No SPSC queue is shared
between multiple producers. The original threaded demo remains unchanged.

## Campaign asset synchronization

Stored campaigns share only their `assets/` directory. The DM's `campaign.json`
and other files outside that directory remain local. The Welcome campaign name
creates `<campaign name>-client/` under the client's working directory. Its local
`campaign.json` describes the client and server; `.duskvtt-client` identifies the
cache owner. An existing folder is reused only when this marker matches the
campaign and server address. In-memory test/demo sessions omit the name and retain
the original immediate Welcome behavior. Older clients that do not understand a
named Welcome cannot join these stored campaigns; run matching application builds.

All AssetSync messages use reliable ENet channel zero and one typed FIFO per
session. Unlike separate event types, their subtypes retain their arrival order.
Every message carries a nonzero inventory generation (`u64`). File indices are
zero-based `u32` values into a sorted inventory. Text paths use a `u16` byte length.

| Subtype | Value | Direction | Additional fields |
| --- | --- | --- | --- |
| Begin | 0 | Server → client | File count (`u32`, 0–1024) |
| Entry | 1 | Server → client | Index, relative UTF-8 path (≤512 bytes), size (`u64`, ≤64 MiB), SHA-256 (32 raw bytes) |
| ManifestEnd | 2 | Server → client | None |
| Need | 3 | Client → server | Index of missing or changed file, strictly increasing |
| RequestsEnd | 4 | Client → server | None |
| FileBegin | 5 | Server → client | Requested index |
| Chunk | 6 | Server → client | Index, sequential byte offset (`u64`), length (`u16`, 1–16384), raw bytes |
| FileEnd | 7 | Server → client | Index |
| Complete | 8 | Server → client | None |
| Ack | 9 | Client → server | None |

After ManifestEnd the client checks cached sizes and SHA-256 digests and requests
only mismatches. The server streams requested files in order and sends Complete.
The client rejects unexpected generations, indices, offsets, lengths, duplicates,
trailing bytes and invalid stage transitions. Total declared asset size is capped
at 256 MiB. Each file is staged separately in `.asset-sync/` and committed by rename
only after its advertised length and digest match. Separate temporary names allow
multiple local clients to use the same campaign cache. Cancellation or disconnect
closes streams and removes the session's incomplete staging file.

The client maintains `.asset-index` outside its assets directory. A new inventory
removes only previously indexed files absent from that inventory, including empty
parent directories as needed for file/directory changes; unrelated local files
remain. The index is replaced after successful completion. Absolute paths,
traversal, invalid UTF-8, backslashes, invalid filename characters, trailing dots
or spaces in components, symlinks and non-regular files are rejected. A client
cannot choose server filesystem paths: Need refers only to a current inventory
index, and server-side handlers accept only Need, RequestsEnd and Ack from logged-in
peers. Server data/inventory subtypes sent by a client reject that connection.

Initial synchronization uses Connection::Synchronizing; only successful Complete
opens the player's game screen. Already joined players receive later inventories
without leaving the game. The host checks file metadata every two seconds and
hashes a new inventory only when it changes. `Session::refreshAssets()` explicitly
rescans for future DM import tools. Each peer finishes and acknowledges its current
inventory before starting a newer one. A source file changed mid-transfer produces
an error or fails client verification; reconnecting retries from verified cache.

Transfers emit at most four messages per peer per poll and stop queuing chunks
when 256 KiB of reliable data is pending. ENet's maximum packet size matches the
framing limit (65535 payload bytes plus header), and waiting receive data is capped
at 2 MiB per peer. Sync inactivity times out after 30 seconds. Metadata scans and
hashing currently run on the application thread; chunk reads and network sends
are bounded per poll. SHA-256 verifies file contents; the existing transport still
has no authentication or encryption.


Continuing a DM campaign loads the selected version-1 `campaign.json` locally,
restoring its `name` and `serverPort` without changing the file. Its canonical
parent directory supplies `assets/`, including after a campaign folder is moved
or renamed. The loader accepts the current flat schema (required `version`,
`name`, `serverPort`, optional false `client` flag), validates UTF-8/JSON escapes,
rejects duplicate/unknown fields, unsupported versions, invalid ports and client
caches, and bounds metadata to 16 KiB. The session stays offline until Start Server;
resumed sessions then use the existing Welcome/inventory synchronization protocol.
No gameplay state beyond the currently saved metadata and asset files is restored.


## Character sheets

Reliable events carry the app-managed state described in
[character_sheets.md](character_sheets.md):

| Type | Name | Direction | Payload |
| --- | --- | --- | --- |
| 19 | CharactersSync | Server → client | JSON byte count (`u32`), version-1 `players.json` snapshot (at most 60 KiB) |
| 20 | CharacterValueSubmit | Client → server | Legacy single-value API: sheet ID (`u32`), field ID (`u32`), UTF-8 byte count (`u16`), value (0–256 bytes) |
| 21 | CharacterSaveSubmit | Client → server | Request ID (`u32`), sheet ID (`u32`), field count (`u16`, 0–128), then unique field IDs (`u32`) and length-prefixed UTF-8 values (`u16`, 0–256 bytes) |
| 22 | CharacterSaved | Server → client | Request ID (`u32`), error byte count (`u16`, 0–256), UTF-8 error; empty error means saved |

The host sends character state after Welcome/chat history and after accepted
layout, assignment or value changes. The JSON schema is validated before clients
replace their character state. PDFs use the existing asset inventory and transfer;
no PDF rasters are sent. The Character Sheet command waits for an assignment and
verified PDF assets. Snapshots contain shared campaign character data.

Only the DM creates templates/attributes and assignments. Field positions/sizes
are normalized fractions of a 1-based page. Clients submit no player name: the
server derives ownership from the logged-in peer, requires a matching sheet
assignment, validates the field/value, resolves attribute links, then atomically
saves `players.json` and broadcasts the resulting snapshot. Empty text values
are allowed; checkbox submissions must be `true` or `false`. Invalid submissions
do not change stored state. The fillable sheet keeps edits locally until Save;
then event 21 validates the entire batch and writes once. Conflicting values for
one linked attribute reject the batch. Success broadcasts state before sending
the event-22 acknowledgement to the submitting player. Failures acknowledge with
an error so the draft remains available for retry. Event 20 remains supported for
single-value callers and resends authoritative state on rejection.
No character submissions are routed before login. Values are preserved across
reconnects by case-insensitive login name.

## PDF Library

A top-right Library button toggles a panel between Players Online and Commands;
only the DM can use Add PDF. The scrollable file explorer uses `pdf.svg` and
wrapped filenames. Dropping an icon outside Library onto the tabletop opens the
PDF at the drop position; double click also opens it. Library stays visible
while reading, and its title-bar close button hides only the panel. Imports copy
validated files into `assets/library/`, retaining readable filenames and using
numeric suffixes for collisions. Identical PDFs reuse the existing asset. All
`.pdf` assets, including files added manually to other asset subdirectories,
are listed from the inventory. Client listings become available only after
the current inventory is complete and verified. Original PDFs use the existing
AssetSync events, SHA-256 validation, caching and live-update flow; there is no
PDF-specific wire event or metadata file. Existing asset limits still apply.

Opening a PDF is local presentation: each user independently selects pages,
moves and zooms a frameless paper element over the tabletop, beneath the
command/chat panels. The board camera and the DM's scene selection stay
independent. Poppler (`pdfinfo` and `pdftoppm`, provided by `poppler-utils` on
Debian/Ubuntu) reads and rasterizes one page at a time in
a cancellable worker. Temporary rasters are not campaign assets and are never
transferred. A background worker prefetches the nearest five pages before and
five after the current page into a local GPU texture cache (at most eleven
pages including the displayed page). Each page uses a 1024-pixel preview when
fitted and a 3072-pixel detail render when zoomed beyond the viewport or the
preview's pixel resolution, accounting for display density. Detail renders load
in the background while the preview remains visible, preserving paper geometry
and controls. The current page's detail takes priority over nearby previews;
nearby details are then prefetched while zoomed in. Both variants remain cached
until page eviction, so zooming back out immediately reuses the preview.
Cached navigation switches immediately;
uncached requests take priority over prefetch. Textures outside the sliding
range are evicted. Closing, changing documents/campaigns, or receiving a changed
PDF asset clears the cache. Wheel input over the paper zooms around the pointer, and left/middle
drag moves it. Left-clicking within 15% of an edge (capped at 60 logical pixels)
turns back on the left or forward on the right, without wrapping. A floating
`current / total` page counter stays above the paper; clicking it opens a modal
page-number input with Confirm and Cancel. Confirm or Enter accepts only whole
numbers from 1 through the last page; invalid input shows an error in the dialog.
Cancel or Escape dismisses the dialog without closing the PDF. This navigation
is available to DM and players and sends no network messages. Position and zoom persist
between pages; the close icon or Escape dismisses the PDF without opening Library.
Invalid or protected
documents fail with an error while the application remains usable.

## Tabletop token state

`TokensSync` (event 23, server → client) carries a nonzero revision (`u64`),
format byte `4`, entity count (`u16`, 0–512), DM icon index (`u8`, 0–7), and one
atomic snapshot of all campaign entities, including unplaced ones. The icon selects a static expression
from `assets/sprites/dm.json`, independently of token ownership; zero is `idle`.
Each record contains:

- Unique nonzero entity/token ID (`u32`) and scene ID (`u32`, zero when unplaced).
- Portrait index (`u8`, 0–3) and center X/Y (IEEE 754 binary64 in network-order
  `u64`), finite and between 0 and 1,000,000 image pixels.
- Owner name byte count (`u8`, 0–32), followed by printable ASCII name bytes;
  zero denotes an unassigned token.
- Selected roster-token flag (`u8`, 0 or 1). An unassigned token cannot be
  selected, and an owner can have at most one selected token, comparing names
  without ASCII case distinctions.
- Entity name byte count (`u8`, 0–48), followed by UTF-8 bytes. Unplaced entities
  require a name; legacy placed tokens may use an empty name and their portrait label.
- Maximum health (`u32`, 1–1,000,000), current health (`u32`, 0–maximum) and
  entity kind (`u8`: 0 = NPC, 1 = Player, 2 = Monster).

Records are 37–117 bytes; the largest payload is 59,916 bytes, within the reliable
packet limit. Empty snapshots clear all remote entities/tokens and still update the DM
icon. Invalid icon indices, versions,
lengths, duplicate IDs, owners, preferences and coordinates are rejected.
Clients ignore snapshots older than their latest applied revision. This payload
format replaces the earlier 25-byte token records. New clients also decode
format 2 (ownership records without a DM icon), defaulting the icon to zero,
and format 3 (with a DM icon). Legacy formats default to 1/1 health and NPC kind.
Older clients must update to receive format 5. Existing version-1 `tokens.json`
files remain compatible.

The host sends snapshots at login and after successful placement, movement,
removal, assignment, roster-token selection or DM icon selection. Only the GM
can change the DM icon; client token-selection requests cannot select it.
`TokenSelect` (event 24,
client → server) contains only a nonzero token ID (`u32`). The host derives the
player from the logged-in peer and permits selecting only that player's assigned
tokens. No owner identity is accepted from the request. Invalid requests retain
state and return the current snapshot. Only GM session methods can place,
remove, assign or unassign tokens. The GM can move every token; players can move
their assigned tokens with `TokenMove` (event 25, client → server).

`TokenMove` contains nonzero token and scene IDs (`u32` each), then destination
X/Y (IEEE 754 binary64 in network-order `u64`, finite and in the range
0–1,000,000). The payload is exactly 24 bytes; invalid IDs/coordinates, truncated
data and trailing bytes are rejected. No player identity is supplied. The host
derives the owner from the logged-in peer, rechecks current ownership, requires
the requested scene to be active and gridded, snaps the destination to the grid,
and saves atomically before broadcasting `TokensSync`. Rejected requests leave
saved positions intact and return the current snapshot. The client does not
change positions optimistically. Moves are rejected if ownership was lost or
the active scene changed before the host processed the request. Existing
snapshot formats and token storage are unchanged.

Ownership, selected flags and the independent `dmIcon` index are saved atomically
in `tokens.json` beside
`campaign.json`. Player names provide persistent identity across reconnects;
players' session IDs remain the stable choice IDs while menus are open.
Portrait textures remain bundled with the application. See
[Tabletop tokens](tokens.md) for controls and storage.

## Music playback

`MusicState` (event 26) is sent at login and after GM playback changes. Revisions
are nonzero and clients ignore older/equal revisions. Playback is 0 = stopped,
1 = playing, 2 = paused. The path is empty for no selection, or a valid music
asset under `music/` (at most 512 UTF-8 bytes). Position and duration must be
finite, with `0 <= position <= duration <= 86400`; a selected track must have
positive duration. A stopped track has position zero; an empty selection must
also be stopped with zero duration. Volume is finite between zero and one.
Invalid enum values, paths, lengths, floating-point values and trailing bytes
are rejected. Only clients register this event; the server ignores client-sent
music snapshots. Audio files travel through the existing asset sync protocol.

The host snapshots its current position for late joiners. Clients advance from
the received position with a monotonic clock and wait for verified assets before
opening audio. On pause/seek/volume changes, the host publishes a new snapshot.
Playlist completion advances to the next filename or stops at the end. Playback
state is session-only; imported tracks persist in campaign assets. See
[Campaign music](music.md) for controls, storage and rendering.

## Scene editor storage

The DM's Scene Creator stores a separate `scenes.json` alongside `campaign.json`:

```json
{
  "version": 1,
  "scenes": [
    {"id": 1, "name": "Forest", "image": "scenes/scene-1.jpg", "tileSize": 64, "gridless": false, "mainScene": true}
  ]
}
```

Image paths are relative to the campaign's `assets/` directory. Scene creation
copies the chosen file into `assets/scenes/` with a generated, unused filename,
then atomically replaces the metadata index. A failed save rolls back that copy.
Source files and campaign.json are not rewritten. Continue loads scene metadata
from the selected campaign directory; older campaigns with no scenes.json open
with an empty list. Metadata validates version, IDs, unique names, safe paths and
finite tile sizes and rejects unknown/duplicate fields, links and oversized files.
Optional boolean fields `gridless` and `mainScene` default to false in older
files. At most one scene can be marked main; when none is marked, the first
scene becomes the default in memory without rewriting the old file. New saves
include both flags. Main-scene changes atomically clear the other scene's flag.

Tile sizes are in original image pixels. Zero is the stored unset value; editor
input must be finite and greater than zero to draw and save a grid. Fractional
sizes are supported. Invalid input suppresses the preview grid and keeps the last
valid setting. The grid pans/zooms with the image; dense grids sample aligned tile
boundaries rather than generating unbounded draw calls. A gridless scene always
suppresses grid lines in both the preview and game, disables the tile-size input,
and disallows token placement through the scene/session rules. Toggling gridless
preserves the last tile size; turning it off restores that setting. Token
placement also requires a configured positive tile size and a DM session.

Creation/editing is available only to a stored DM session. Editor selection and
preview cameras are independent of the active game scene. Imported images trigger
the existing asset inventory scan and reliable sync; scenes.json remains outside
the shared assets tree. Tile changes also update the game grid on every client.

## Gameplay scenes

The DM's game combo lists campaign scenes by stable ID and name. The first
imported scene becomes main automatically. The creation modal offers Gridless
(no tokens) and Main scene options; the selected scene's sidebar also offers a
Gridless checkbox and Set as Main Scene button. Continuing a campaign always
starts with its saved main scene, falling back to its first scene for older
campaigns. Marking a different main scene or importing more scenes preserves the
currently active scene; the default takes effect the next time the campaign opens.
Choosing a game-combo item still activates it for the whole party.
The active item appears first in the combo. With no saved scenes the combo reads
No scenes and is disabled. The game and empty scene editor show the application
background; no example board or grid is loaded. Dice effects can still play over
the empty game's background using the window size as their local area.

SceneSync streams an atomic library snapshot through one ordered typed queue:

| Subtype | Fields after subtype and nonzero revision |
| --- | --- |
| Begin (0) | Active scene ID (`u32`), scene count (`u32`, 0–128) |
| Entry (1) | Nonzero scene ID (`u32`), UTF-8 name (1–128 bytes), safe image path (1–512 bytes, under `scenes/`), tile size (IEEE 754 binary64 bits in network-order `u64`, finite and ≥0), flags (`u8`: bit 0 = gridless, bit 1 = main scene; no other bits) |
| End (2) | No additional fields |

Entries must match the declared count, IDs must be unique, and the active ID must
exist (zero only for an empty library). Partial, replayed, duplicate-ID and
out-of-order snapshots and multiple main scenes are rejected. Legacy entries
without flags decode with both flags false. Each entry fits in an ordinary packet,
including a maximum-length name/path; a complete library need not fit in one.
Clients cannot publish SceneSync packets; the server has no handler for them.

The host sends each player's snapshot after receiving that player's asset ACK,
and paces it alongside asset transfers. Clients apply complete snapshots only
when asset synchronization is complete. Initial login waits for both assets and
the initial scene snapshot. Late joiners receive the current selection and tile
settings, including gridless and main-scene flags. Asset replacements trigger a board reload after verification. Each
client loads the selected image from its own campaign folder, fits it when the
scene changes, and retains independent local pan/zoom controls. Ordinary chat and
tile updates preserve camera position. Scene changes clear old dice animations.
Missing or invalid scene images display an error rather than a different board.
