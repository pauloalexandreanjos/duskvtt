# DuskVTT checkpoint — 2026-11-26

The initial DM/player experience is implemented in `duskvtt`, using the existing
`assets/ui/vtt.json` theme and DuskUI components. The board preview uses DuskGPU
directly, beneath the UI.

## Implemented

- **Character Sheet Builder** in DM Commands is a GM-only layout/default editor,
  separate from the fillable **Character Sheet** view. Opening the builder
  refreshes the campaign assets so saved PDFs load after Continue without first
  opening Library or starting the server; missing PDFs show a builder message.
  The GM draws and resizes text/checkbox fields over imported PDFs, defines
  defaults and links attributes.
  Players open their own sheets from Player Commands; the GM clicks an online
  player's name to open that player's sheet. New players automatically receive
  the first saved template, while existing assignments and values survive.
  Fields follow PDF pan, zoom, pages and raster resolution changes. Text scales
  to fit both dimensions of each field, including small number boxes, with
  proportional padding and matching caret/selection hit positions. The opt-in
  DuskUI API and default-atlas DuskGPU scaling extension are preserved in
  `docs/duskui-input-auto-fit.patch` and `docs/duskgpu-scaled-default-glyphs.patch`.
  GPU pixel regressions compare full values against an independent fitted atlas
  at native and double pixel density. Edits stay in
  local drafts, including linked fields across pages, until **Save** below the
  sheet submits a validated batch. A failed batch leaves stored state unchanged
  and preserves the draft; success is acknowledged by the host. Back/Escape
  discards unsaved edits. Campaign `players.json` stores layouts, optional field
  defaults, attribute defaults, assignments and per-player values atomically.
  Existing version-1 metadata remains readable. Ownership is derived from the
  logged-in connection. Reconnect and Continue preserve values. Independent
  viewer textures preserve PDFs already open on the tabletop. See
  `docs/character_sheets.md` for workflow, schema and bounds. Tests cover role
  enforcement, roster access, defaults, layout editing, multipage drafts, explicit
  saves, ownership, disk failures, synchronization and reconnects.

- A top-right **Library** toggle shows a draggable, resizable panel between
  Players Online and Commands. The default panels share the available height;
  manual panel moves and resizes are preserved. The file explorer uses
  `assets/pdf.svg`, with wrapped filenames beneath the icons and a scrollable
  grid. The SVG's intrinsic canvas and sprite frame match the 48-pixel icon size,
  preserving rasterizer antialiasing rather than downsampling an 800-pixel canvas.
  The grid reflows on resize. Drag a file outside Library and release it on the
  tabletop to open it at the drop position, or double click its icon. Library
  remains available while viewing a PDF; there is no Open button.
  The DM's Add PDF control uses the `new` sprite with no button backdrop, a
  15-degree hover hue shift and an **Add PDF** hint. Its picker validates documents in a
  background worker and copies them to `assets/library/` without overwriting
  existing files. Identical documents are reused; name collisions get a suffix.
  PDFs anywhere under `assets/` appear in the Library. The existing SHA-256,
  inventory and chunk-transfer path synchronizes them on join and after live
  imports; players see only a completed, verified inventory. No new network
  event or campaign schema is required.
  Documents appear over the tabletop as frameless paper elements beneath
  command/chat controls. Wheel
  input over the paper zooms around the cursor; left/middle drag moves the whole
  element. Clicking within 15% of either edge (capped at 60 logical pixels)
  turns pages left/back or right/forward; a drag starting near an edge never
  turns a page. A floating `1 / 350` counter follows the paper above its top edge.
  Clicking the counter opens a Go to page dialog for both DM and players.
  Confirm (or Enter in the input) jumps to a whole-number page from 1 through
  the document's last page; invalid input leaves an error in the dialog.
  Cancel or Escape dismisses only the dialog. The modal blocks tabletop input
  and stays centered on resize.
  Loading messages appear centered over the PDF in a translucent black rectangle.
  Page changes preserve position and zoom. The close icon beside the page count
  or Escape dismisses the PDF without opening Library. PDF
  interaction leaves the board camera unchanged. Rendering runs outside the UI
  thread and prefetches five pages before and five after the current page,
  nearest first, into a sliding cache of at most eleven pages. Each page has
  a 1024-pixel preview and an optional 3072-pixel detail texture. Fitted pages
  use the preview; pages exceeding the viewport or the preview's native pixel
  resolution (including display pixel density) use detail. The preview stays
  visible during background upgrades; the current page's detail render takes
  priority, followed by nearby previews and, while zoomed in, nearby details.
  Resolution switches preserve paper geometry, position, zoom and input, and
  zooming back out immediately restores the cached preview. Up to 22 textures
  are retained when both resolutions of the entire page range have been used.
  Both PDF resolutions use linear sampling through DuskUI's image-level
  `setImageSampler`; other UI artwork retains its default nearest sampling.
  Cached edge turns and page jumps switch textures immediately. Foreground
  requests interrupt prefetch; background loading leaves controls enabled.
  Pages outside that range are released, temporary rasters are removed after
  upload, and closing/changing documents or campaigns cancels workers and clears
  cached textures. Asset replacement invalidates the cache. Failed prefetches
  leave the current page usable. Password-protected/damaged PDFs show
  an error. Existing 64 MiB/file and 256 MiB/campaign asset limits apply.
  Poppler's `pdfinfo` and `pdftoppm` tools are required at configure/runtime
  (`poppler-utils` on Debian/Ubuntu); CMake locates both. Pages rasterize at a
  maximum dimensions of 1024/3072 pixels, with no PDF developer headers required.
  DuskUI adds `setResource` to replace a texture/source rectangle while images
  keep their handles; this avoids allocating a resource for each page change.
  Preserve the ignored dependency change with
  `docs/patches/duskui-dynamic-texture-resource.patch`.
  Apply it with `git -C external/duskui apply ../../docs/patches/duskui-dynamic-texture-resource.patch`.
  The image sampler API, renderer changes, documentation and GPU pixel test are
  preserved in `docs/patches/duskui-image-sampler.patch`; apply with
  `git -C external/duskui apply ../../docs/patches/duskui-image-sampler.patch`.
  Validation passes 212 CTest entries and real Vulkan application checks for
  docking, icon rendering, file drag/drop, independent toggles, import,
  double click, page rendering/navigation, camera isolation, and closing the
  PDF with Escape. PDF tests also cover live sync to two
  clients, saved-campaign reuse, malformed/oversized files, cache bounds at the
  first/middle/last page, immediate cached navigation, resolution changes without
  geometry drift, resize, invalidation and cancellation.
- DuskGPU supports multiple named glyph atlases via
  `TextManager::createAtlas(name, font)` and `FontAtlasId`. Existing atlas creation,
  glyph drawing and measuring keep using the default atlas. Explicit
  `drawTextGlyphsFromAtlas` and `measureTextGlyphsFromAtlas` calls select an atlas;
  drawing supports native coordinates, clipping and destination rectangles.
  Dice results use a separate 96-point Quest atlas, preserving gold tint,
  outline, screen-space fit and timed hold/fade without per-result text textures.
  The dependency API, tests and documentation are saved in
  `docs/patches/duskgpu-multiple-font-atlases.patch` for the ignored checkout.
  Apply it with `git -C external/duskui/external/duskgpu apply
  ../../../../docs/patches/duskgpu-multiple-font-atlases.patch` after replacing
  DuskGPU with a checkout lacking this API.
  Validation passes all 182 CTest entries, application and dependency demo builds,
  and Vulkan checks of atlas switching, scaling/clipping/tint, and dice result
  reveal, fitting and fading while default UI glyphs remain unchanged.
- The game has an unstyled, compact bottom dice bar for D4, D6, D8, D10, D12
  and D20. Each button uses its sheet's new single-first-frame `idle` state.
  Counts appear to the left: left click adds and right click removes, clamped
  independently to 0–20. Roll is disabled for an empty selection; counts reset
  after a successful roll and on entering/leaving a campaign. Larger selections
  are split into existing 20-die commands, supporting all 120 selected dice
  without a wire-format or dependency change. The dice buttons are 32 pixels
  wide with counts immediately to their left. Chat and commands align 16 pixels
  above the bottom edge; the bar fits between them, using two rows and a narrower
  chat panel at small window sizes, including the 900×600 minimum.
  Validation passes all 179 CTest entries and Vulkan checks of static sprites,
  mouse controls, empty-selection disabling and all 120 animations at both
  900×600 and 1280×800.
- Initial role selection, a DM setup dialog, and a player login dialog.
- DM setup includes an optional name used for new and continued campaigns.
  Blank names use `DM`; other names are trimmed and follow the existing
  32-printable-ASCII-character player-name limit. The host retains ID 0, DM
  permissions, purple coloring and the roster's `(DM)` marker. Chat and rolls
  use the selected name, including on remote clients and after server restarts.
  The name is remembered in `[dm] name` in `vtt.ini` beside the executable, with
  no campaign-manifest or network-format changes. Continuing preserves saved
  messages' original author names while new messages use the current DM name.
- The game scene image casts a soft black rectangular shadow, offset 8 logical
  pixels right and 12 down. Nested alpha layers approximate a Gaussian blur
  (8-pixel sigma, 24-pixel spread, 0.65 interior opacity) behind the image and
  grid, following board pan/zoom with consistent screen-space softness. This
  needs no extra textures, render targets, shaders or dependency changes.
- Zoom in/out buttons use a solid black background at 0.7 alpha and 32×32
  controls (previously 42×42), with 24×24 icons and a compact 8-pixel gap.
- All VTT checkbox controls are 48×48 (previously 24×24), with centered labels
  and spacing adjusted in the scene sidebar and New Scene dialog. The CMake
  application target and executable are named `duskvtt`.
- Sprite and nine-slice button states accept HSV filters as well as sprite names.
  `states.hover: {"type":"hsv","hueShift":120}` filters the main animated sprite;
  saturation and brightness are nonnegative multipliers (defaults 1), with
  `saturation:0` producing grayscale. The default VTT button demonstrates hue
  hover, brighter press and grayscale disabled states. DuskUI's style creator
  edits and previews all four state filters. Captions/icons retain their existing
  behavior, and all nine-slice patches keep nearest sampling and alpha.
  The DuskUI implementation, documentation, examples and tests are preserved in
  `docs/patches/duskui-button-hsv-states.patch` because `external/` is ignored.
  Apply it after replacing DuskUI with an older checkout using
  `git -C external/duskui apply ../../docs/patches/duskui-button-hsv-states.patch`.
  Validation passes all 164 CTest entries, Vulkan pixel checks for HSV sprites
  and nine-slice patches, and style-creator edit/mode-switch/save/reload checks.
  DuskUI's CTest entry now uses its source working directory for relative assets.
- DuskGPU's sprite loader reuses registered texture IDs before attempting a new
  load. Absolute-path preloads and UI sprites sharing a sheet no longer emit
  misleading `Cannot load texture` messages. The dependency fix and regression
  test are saved in `docs/patches/duskgpu-reuse-sprite-textures.patch` because
  `external/` is ignored. After replacing DuskGPU with a checkout lacking the fix,
  run `git -C external/duskui/external/duskgpu apply ../../../../docs/patches/duskgpu-reuse-sprite-textures.patch`.
- Empty input and textbox placeholders render in light gray (`#CCCCCC`);
  entered text and IME composition use their configured style text color.
- DuskUI submits sprites, texture resources and nine-slice patches with nearest
  sampling, including disabled grayscale states. Per-draw DuskGPU sampler
  overloads preserve the selected sampler for text and application rendering;
  keep these overloads when refreshing the nested DuskGPU checkout.
- `vtt.ini` beside the executable remembers `[player] name` and `address` after
  a valid login attempt starts, and `[dm] name` and `port` when a campaign is
  created or continued. Startup prefills the login/setup fields; missing or
  invalid values retain the defaults (blank player name, DM name `DM`,
  `127.0.0.1:20912`, port `20912`).
  Role-specific saves preserve the first-launch marker, comments, unknown keys
  and the other role's settings. Writes use a temporary file and rename;
  read/save failures are logged without blocking the session.
- DuskUI hints wait 500 ms over the same component, then fade their cached text
  and background in over 200 ms. The VTT passes elapsed frame time to
  `UIContext::update`; repeated layout-only updates do not advance the animation.
  Changing targets/text, leaving the window, losing focus, hiding/disabling a
  component or changing views resets the delay. Mouse capture suppresses hints.
  DuskGPU's `Renderer::drawText(..., Color tint)` overload reuses its existing
  glyph tint pipeline to fade text textures without rasterizing each frame;
  preserve this API when refreshing the nested DuskGPU checkout.
- Players use a fixed eight-color palette (coral, orange, yellow, lime, green,
  teal, sky blue and blue); purple is reserved for the DM. Server-issued player
  IDs cycle through the list without random numbers. Every client derives the
  same color for online names and ordinary chat messages, including old messages
  after a disconnect. Roster entries use separate colored labels and remain
  scrollable. Colors repeat after eight IDs; reconnecting can change color.
  Roll results stay gold and system notices stay blue. No protocol fields change.
- Dialog title bars have icon-only close buttons using `button.none` and the
  existing `close` sprite. Each button has a 32×32 hit area and a 24×24 icon on
  the Outer layer, 5 pixels from the top and right edges. Setup/login return to
  welcome, New Scene cancels creation,
  the exit dialog dismisses its overlay, and the welcome close exits the app.
- Players Online and DM/Player Commands also have title-bar close icons. Closing
  either panel reveals its Players/Commands button at the top right to reopen it.
  The roster sits below that row; closing a panel preserves its state and does
  not affect the server or network updates. Hidden panels stay hidden on resize
  and refresh in both roles.
  Both panels drag by their title bars and resize from edges/corners, with a
  260×112 minimum size. Their content scrolls with the mouse wheel or scrollbar;
  titles and close buttons remain fixed. User positions and sizes survive
  refreshes, closing/reopening and application window resizing. The untouched
  roster panel keeps its automatic initial height. UI resize grips consume
  pointer events so resizing does not also pan the board. This uses existing
  DuskUI APIs without dependency changes. All 185 CTest entries pass.
- DM Commands includes **End Session** below the server controls. It opens the
  same styled confirmation overlay as closing the application, with an
  **End Session?** title. Confirm stops the server, disconnects players, clears
  local session state and returns to welcome while keeping the application open.
  Cancel, Escape and the dialog's close icon preserve the active session.
  Vulkan checks with a connected player verify that cancellation keeps the
  server active and Confirm ends the session without quitting the application.
  Player Commands includes **Logout**, which disconnects that player and returns
  to welcome while the DM and other players continue. Both paths release the
  loaded scene image, stop dice audio/animations and clear the chat draft; saved
  campaign files and client caches remain available for later sessions.
- DuskUI combo popup options use plain state-colored rectangles and text; the
  skin and arrow are drawn only on the main control. The scene selector's
  `combo-arrow` frame removes excess transparent padding, roughly doubling the
  visible arrow without changing the control's dimensions or text clipping.
- Closing the window in the game view opens a confirmation overlay in that same
  view: a full-root container at (0, 0), with a half-opacity black background and
  a centered themed window. Confirm exits; Cancel or Escape dismisses it. Game
  controls, chat input, open combos and board gestures are blocked while it is
  visible; rendering and network polling continue. Resizing preserves visibility,
  input blocking and centering. Other views retain immediate window closing.
- First launch automatically plays `assets/welcome.mp4` over the entire window
  using DuskGPU's video player (cover scaling, with audio when present).
  `vtt.ini` beside the executable marks the app as opened; it contains
  `[application]` and `opened=true`. The location comes from `SDL_GetBasePath`,
  independent of the launch working directory. Existing settings are preserved;
  exclusive creation prevents concurrent launches from both claiming first use.
  Later launches open the welcome menu directly. Removing vtt.ini enables the
  automatic intro again. Marker-write failures are logged and do not prevent
  playback or startup. Source-root vtt.ini is ignored by Git; build directories
  are already ignored.
- On the welcome screen, **R** plays/restarts the same welcome movie, including
  on later launches. The menu returns when playback ends or **Escape** is
  pressed. Hidden welcome controls do not receive input during the movie.
- DM setup requires a campaign name. Starting creates
  `<launch working directory>/<campaign name>/campaign.json`, containing format
  version 1, the UTF-8 campaign name and configured `serverPort`. Names are trimmed,
  limited to 128 UTF-8 bytes and validated as a single folder name; path separators,
  control characters, invalid filename characters and trailing dots are rejected.
  Existing files, folders and symlinks with that name cause an error rather than
  being reused. Filesystem failures keep the setup open, and failed creation
  preserves any existing session state. The session retains the absolute campaign
  directory for subsequent campaign files, including a new `assets/` subdirectory.
  Canceling or stopping the server keeps
  the campaign's files on disk.
- New campaigns enter the main screen after their folder and manifest are saved,
  without binding a network socket. The DM
  explicitly presses **Start Server** in the DM Commands panel. The configured UDP port
  defaults to **20912**. The button becomes **Stop Server** while hosting;
  stopping disconnects every player and returns their clients to login. The DM
  keeps the campaign and chat, and can restart the server on the same port.
  **Continue Campaign** opens the native file picker for a saved campaign JSON.
  The selected file restores its version-1 campaign name and server port and uses
  the file's actual parent directory for assets, so moved or renamed campaign
  folders continue correctly. Loading never rewrites the manifest or creates a
  duplicate campaign folder. The DM enters the game offline and presses Start
  Server to host again. Legacy manifests without an assets directory still load;
  starting the server creates that directory when needed.
  Malformed/unsupported JSON, invalid names/ports and player cache manifests show
  an error in setup and preserve any active session. Picker cancellation keeps
  setup open. Async picker results are consumed on the application thread and
  late callbacks after cancellation or application shutdown cannot access UI.
- Player login takes a name and an IPv4 `ip:port` address. The player stays in
  the dialog until the server accepts login. Cancel/Escape cancels connection;
  rejection, bind failures, and disconnects display actionable status messages.
- Named campaign login creates `<launch working directory>/<campaign name>-client/`
  with client `campaign.json`, a server ownership marker, and an `assets/` cache.
  Reconnecting reuses only a cache for that campaign and server address. Existing
  unrelated folders and symlinks are rejected without overwriting their contents.
  Multiple local clients can share the same cache using separate download files.
- Campaign assets synchronize from the DM's `<campaign>/assets/` tree to the
  corresponding client `assets/` tree. Nested UTF-8 paths, binary data and empty
  files are supported. Root campaign metadata and DM notes are not published.
  New players remain in the login dialog with sync progress and an enabled Cancel
  until the initial transfer completes. Later updates keep them in the game.
- The server publishes a sorted inventory with file sizes and SHA-256 digests.
  Clients request only missing or changed files, receive reliable 16 KiB chunks,
  verify size and digest, and rename staged files into place. Cancellation,
  disconnects and checksum failures discard partial downloads and preserve the
  previous version of each unfinished file. An index tracks server-managed cache
  files so removing a DM asset also removes its cached copy, while unrelated
  player files remain. Empty managed directories can be pruned to support changing
  a file into a directory or the reverse.
- While hosting, a metadata scan every two seconds detects asset additions,
  modifications and removals. An unchanged inventory is not repeatedly hashed. Future
  DM import tools can call `Session::refreshAssets()` for immediate publication.
  Each transfer retains its inventory generation; newer generations follow after
  its acknowledgement. Files changed during transfer fail verification and can
  be retried by reconnecting. Asset events share one typed FIFO so inventory,
  chunk and completion order is preserved.
- Asset paths reject traversal, absolute paths, invalid UTF-8 and symlinks.
  Limits are 1,024 files, 64 MiB per file, 256 MiB per inventory, 512-byte relative
  paths and 30 seconds without sync activity. Transfers send at most four messages
  per peer per poll and pause at 256 KiB of queued reliable data. Packet and ENet
  receive-buffer limits bound incoming data. Clients can request inventory entries
  but cannot publish or upload files to the server.
- Server-assigned player IDs, case-insensitive unique names, up to 16 players
  plus the DM, and roster snapshots on successful joins and disconnects.
- Bottom-left chat with RGBA `(0, 0, 0, 0.5)`, a bottom input, Enter/Send actions,
  wrapped and scrollable messages above it, and a bounded 200-message history.
  The server attributes messages using the connected session and broadcasts
  them, including the sender. The DM can also chat before starting the server.
  Server start/stop messages appear in light blue in the DM's chat instead of
  a status label. Chat entries render as individually styled rows, grouped to
  support the full history within DuskUI's per-container child limit.
  Chat accepts valid UTF-8, including accented text and emoji, within the existing
  256-byte limit. Wrapping preserves whole Unicode code points; glyph availability
  depends on the selected font.
- The DM archives the newest 1,000 shared chat messages in the campaign's
  `chat-history.bin`, retaining UTF-8 text, author IDs/names/colors, kinds, dice
  and individual results. Each successful login receives the newest 100 in
  chronological order, followed by live chat. Existing clients get no repeated
  history. Local server logs/private command errors are excluded. Restoring or
  receiving old rolls does not trigger sound, animations or roll notifications.
  Continue restores the archive; missing archives are supported. Atomic bounded
  binary files reject corrupt data and links, and failed loads preserve the
  current campaign. The file stays outside assets and is kept when ending a
  session. The on-screen buffer remains 200 messages; the saved list holds 1,000.
- Chat commands start with `/`. `/roll NdM [+ NdM ...]` rolls groups of dice;
  `/roll 1d20` rolls one D20, `/roll 2d6` rolls two D6s, and
  `/roll 2d4 + 1d6` rolls two D4s and one D6. Spaces around `+` are optional.
  Repeated die types can appear in separate groups. The host
  generates the results once and broadcasts a gold system result such as
  `Alice rolled 20 (1D20)` or `Alice rolled 9 (2D4 + 1D6)`, summing all dice.
  The DM can also roll offline.
  Roll messages carry a server-assigned kind; typing the same text produces a
  white player message with the usual `Alice:` prefix. Clients cannot submit
  system/roll kinds or forge a result by sending a server message event.
  Limits are 1–20 dice total per command and 2–1000 sides per die.
  Invalid syntax and unknown commands give
  usage feedback; remote invalid submissions receive a private error without
  disconnecting. The chat placeholder and hint show the command syntax.
- Each individual D4, D6, D8, D10, D12 or D20 in a confirmed roll triggers its own
  cosmetic animation using its matching sheet, including other players' rolls
  and offline DM rolls. For example, `/roll 2d4 + 1d6` creates three animations
  with independently chosen directions. The server includes each group's count,
  sides and individual die values in the result metadata; clients never infer
  animations from text or generate another result for presentation.
  DuskGPU plays the 40 frames in `assets/sprites/dice{N}.json` left to right,
  top to bottom from `assets/dicerolling{N}.png` (8 columns, 5 rows, 50 ms/frame,
  two seconds total). Each definition partitions its sheet's actual dimensions,
  and rendering preserves the selected cell's aspect ratio. Other die types keep
  their chat result without an animation; the D20 sheet is exclusive to D20.
  The die travels from the board center in a random local direction, slows to a
  stop within the board and finishes its settled frames. Its individual value
  then appears in gold with a dark outline over the settled die, fitted to the
  die's dimensions. The number holds for 350 ms and fades over 1200 ms before
  the effect is removed. Its center uses board coordinates so pan/zoom move the
  effect with the board, while the sprite stays 128 logical screen pixels wide
  with its original aspect ratio, independent of scene resolution and zoom.
  Result numbers use the dedicated 96-point glyph atlas and fit the same screen
  bounds. It renders above the grid but
  below the UI. All clients receive
  the same individual values used for the chat total; dice sheet faces remain
  cosmetic. Legacy messages without values retain their roll-only animation.
  Up to 120 effects can play at once. A bounded, sequenced notification history
  keeps rolls working when chat fills up and prevents text imitations from
  triggering animations. Unsupported die types still consume their result slot,
  keeping mixed expressions aligned. Leaving the game or creating a campaign
  clears active effects.
- Confirmed rolls play `assets/diceroll.wav` locally, including offline DM,
  remote-player and unsupported-sheet dice rolls. Simultaneous dice share the
  sound; rapid successive rolls restart it instead of queuing delayed playback.
  One SDL3 audio stream and the decoded WAV are reused. Leaving the game stops
  playback; audio initialization failure is logged without blocking the game.
  Playback/retrigger/stop/destruction passed a dummy-device smoke check; actual
  single/mixed rolls produced non-silent output through SDL's disk audio driver.
- Top-right online roster and a bottom-right commands panel whose title follows
  the local role. DM Commands now includes **Scene Creator**; player controls do
  not expose the editor.
- Scene Creator lists the campaign's scenes in a scrollable sidebar, supports
  selection and highlights the selected scene. When a scene is selected, its
  DuskGPU preview has a black canvas, fits/centers the scene image, and supports independent pan, wheel zoom,
  and Fit Scene. Back to Game keeps the campaign/server running. Editor preview
  selection does not activate a scene in the game or change player cameras.
- The tile-size field uses image pixels and supports square tiles only. Every
  finite positive value, including fractions, immediately redraws horizontal
  and vertical lines anchored to the scene image and saves the scene's setting.
  Empty, zero, negative and nonnumeric input hides the preview grid without
  replacing the last valid saved setting. Dense grids sample real tile boundaries
  at least four screen pixels apart, capped at 2,048 lines per axis; invalid or
  tiny values cannot stall rendering. Grid/image drawing is clipped to the preview.
- The sidebar **+** opens a modal with scene name, native image picker, Create
  and Cancel. The backdrop blocks mouse/keyboard access to editor controls,
  including during window resize. Escape cancels a draft or returns to the game.
  Choosing an image or canceling creates no campaign files. Create validates the
  image, copies it to `assets/scenes/scene-<id>.<extension>`, adds the scene and
  selects it for preview. Duplicate names are rejected; copied filenames never
  overwrite existing assets. Failed metadata saves remove the new copy.
- `scenes.json` beside `campaign.json` stores version 1 and each scene's stable ID,
  UTF-8 name, relative image path, tile size (zero means not configured), gridless
  flag and main-scene flag. Old files without flags load without being rewritten;
  the first scene becomes main. Invalid flag types or multiple mains are rejected.
  Changes use temporary files and rename. Continue loads this file automatically;
  missing scene metadata means an empty scene list. Invalid scene metadata keeps
  the current session intact. Original campaign JSON and source images stay
  unchanged. Supported limits are 128 scenes, 128-byte names, 64 MiB image files,
  and decoded images up to 16,384 pixels per side / 64 megapixels.
  Imported images use the existing asset synchronization while hosting. The DM
  keeps scene definitions on disk; players receive validated scene snapshots.
- DM-only scene combo at the top center lists saved campaign scenes, with the
  active scene first. Continued campaigns start at the saved main scene, falling
  back to the first scene for older campaigns. Later imports preserve the current
  choice. Empty libraries show a disabled No scenes combo and only the application
  background in both the game and editor; the bundled example board is no longer
  preloaded. Dice effects and sounds still work over an empty game's background.
- Scene creation offers **Gridless (no tokens)** and **Main scene** checkboxes.
  The first scene is automatically main. The selected scene's sidebar offers a
  gridless toggle and **Set as Main Scene** button; the preview title identifies
  the main scene. Only one main scene is saved, and marking another does not
  switch the scene currently in play. Its image is first on the next campaign open.
- Gridless scenes render no overlay grid in either preview or game. Their tile
  input is disabled, and scene/session token-placement rules disallow tokens.
  The configured tile size is retained for turning gridless off. Token placement
  also requires a positive tile size and a DM session; the token UI is still future work.
- Choosing a scene loads its campaign image and saved square-grid size in the
  game, including zero/unconfigured and fractional sizes. Scene changes fit the
  board and clear old dice; ordinary chat/tile changes retain the local camera.
  Edited grid settings reach the game immediately. Invalid/missing images show
  an error instead of displaying another scene.
- The DM publishes complete scene snapshots after each player's assets are
  acknowledged. Initial login waits for assets and scene state. Live imports,
  selection/grid changes, late joins and reconnects share the same DM-controlled
  state. Players retain independent pan/zoom and cannot publish scene changes.
  Verified asset replacements reload the board image.
- The VTT JSON theme defines reusable input, combo, checkbox, label, image-frame,
  scrollbar and chat-container styles. The application uses the JSON styles for
  its controls, text, scrolling lists and chat; the combo's `indicatorSprite`
  references `combo-arrow`.
- Vendored DuskUI fits sprite combo indicators to the control's available height
  while preserving frame aspect ratio. This fixes padded 24x24 indicator sprites
  being reduced to nearly invisible artwork by the previous 12-unit cap. Library
  regressions cover sizing, text clipping, loaded sprites and animated resizing.
- Application background uses `assets/background.jpg` behind all UI and the
  board, with centered cover scaling that fills the window without distortion.
- Centered campaign scene images with their configured grid (unless gridless),
  local left/middle mouse dragging, cursor-anchored mouse-wheel zoom,
  a Zoom label with simple minus/plus icon buttons, and Fit Board. UI interaction
  does not manipulate the board.
  Zoom controls stay at the top left for both roles. Server controls are in
  the DM Commands panel below Scene Creator and remain hidden for players.
  Cameras are independent between clients. Grid snapping math is available for
  future tokens; this checkpoint does not create or move tokens.
- Resizable window, 900×600 minimum, with panels anchored to their corners.

## Code map

- `src/vtt_session.*`: campaign state, validation, ENet lifecycle and game handlers.
- `src/campaign.*`: DM folder creation, client cache ownership and metadata files.
- `src/campaign_manifest.cpp`: bounded, schema-validated version-1 DM manifest loading.
- `src/campaign_file_dialog.hpp`: asynchronous campaign/image pickers and safe result lifetime.
- `src/json_reader.hpp`: shared schema-driven metadata parser.
- `src/scenes.*`: scene persistence, image import, tile validation and bounded grid math.
- `src/scene_editor.*`: DM editor controller, image validation and DuskGPU preview.
- `src/scene_sync.hpp`: bounded scene snapshot protocol and atomic receiver.
- `src/campaign_assets.*`: safe asset paths, inventory scanning and streaming SHA-256.
- `src/asset_sync.*`: ordered inventory/request/chunk codecs and file transfer state.
- `src/chat_commands.*`: chat command validation, dispatch and host dice rolls.
- `src/campaign_library.*`: PDF inventory filtering and safe campaign imports.
- `src/pdf_document.*`: cancellable Poppler metadata/page rendering and temporary-file ownership.
- `src/pdf_library.*`: Library and frameless tabletop PDF elements, edge navigation and local drag/zoom.
- `src/vtt_events.hpp`, `src/asset_sync.hpp`: bounded payloads and codecs; IDs 10–16 extend
  the existing protocol without changing the demo event IDs.
- `src/board.hpp`: rendering-independent local camera and grid snapping.
- `src/roll_animation.hpp`: bounded dice motion and timed result reveal/hold/fade.
- `src/dice_types.hpp`: dice group metadata, validation and supported animation types.
- `src/dice_selection.hpp`: per-type dice bar counts and bounded command batches.
- `assets/sprites/dice{4,6,8,10,12,20}.json`: DuskGPU frame rectangles and one-shot
  roll states plus static `idle` states for all six supplied dice sheets.
- `src/app_ui.*`: theme-backed views, layout, chat and roster presentation.
- `src/main.cpp`: SDL callbacks, action routing and direct DuskGPU board rendering.
- `src/roll_sound.hpp`: owned WAV data and reusable SDL3 dice audio stream.
- `src/first_launch.hpp`: first-launch detection and exclusive vtt.ini creation.
- `test/vtt_tests.cpp`, `test/app_ui_tests.cpp`: core and presentation tests,
  alongside the existing packet, event, queue and ENet tests.
- `test/first_launch_tests.cpp`: marker persistence/location, Unicode folders,
  preserving existing settings and handling write failures.
- `test/campaign_tests.cpp`: UTF-8 names/manifests, path validation, collisions,
  symlinks, filesystem failures, named session lifetime and saved manifest loading.
- `test/campaign_file_dialog_tests.cpp`: picker results, cancellation, worker-thread
  errors and callbacks after cancellation/destruction.
- `test/campaign_asset_tests.cpp`: asset inventories, cache ownership, transfer
  validation, checksums, cancellation and real ENet synchronization.
- `test/chat_command_tests.cpp`: command syntax, roll bounds/totals, offline
  execution, shared network results and private remote error responses.
- `test/scene_tests.cpp`: scene import/copy rollback, metadata validation, reopening,
  per-scene tile persistence, grid geometry and bounded work for tiny tiles.
- `test/roll_animation_tests.cpp`: directional motion, slowing/settling, expiry,
  time-step independence, small boards, large elapsed times and result/fade phase
  boundaries.

The app polls ENet without blocking on the application thread, routes packets to
`EventManager` typed queues, and then drains game handlers. There is no separate
network thread in `duskvtt`; the existing `event_demo` still demonstrates that
pattern. ENet runtime initialization must outlive all `vtt::Session` instances.
The server accepts Join, ChatSubmit and the request/acknowledgement AssetSync
subtypes; clients cannot publish asset inventories, rosters, sender identities,
scenes or token positions. Chat and asset requests are gated at packet receipt
so pre-login messages cannot be reordered behind Join by typed queues.

## Build troubleshooting

The current DuskGPU checkout has no `Renderer::drawTextGlyphsScaled`. Dice results
use cached white text textures with `Renderer::drawText(..., Color tint)` instead;
the destination rectangle supplies scaling, and tint supplies outline color and
fade opacity. No dependency changes are required.

If linking reports stale symbols after refreshing the external checkouts, rebuild
generated objects:

```sh
cmake --build --preset vcpkg --clean-first -j 4
```

The UI test fixture also needs the `button.alt` style now
used by Send, matching `assets/ui/vtt.json`.

## Build and verify

Set `VCPKG_ROOT` to a bootstrapped vcpkg checkout and keep DuskUI (with DuskGPU)
under `external/duskui`. The root manifest supplies library dependencies; see
[README.md](README.md) for setup and native prerequisites.

Install Poppler's `pdfinfo` and `pdftoppm` tools before configuring; on
Debian/Ubuntu the package is `poppler-utils`. PDF rendering uses SDL subprocesses
with explicit arguments, without invoking a shell.

```sh
cmake --preset vcpkg
cmake --build --preset vcpkg --target duskvtt duskvtt_tests event_demo -j 4
./run_tests.sh
./build/vcpkg/event_demo
./build/vcpkg/duskvtt
```

To try two clients, start `duskvtt`, choose DM, enter a campaign name and optional
DM name, create
the campaign, then press
Start Server. To resume, choose DM → Continue Campaign and open the saved
`campaign.json`; the setup's DM name is used and Start Server uses the saved
port. Launch another instance, choose Join as Player, enter a unique
name and `127.0.0.1:20912`, then Login. For another machine use the DM machine's
reachable IPv4 address and allow the selected UDP port through its firewall.

First-launch verification used a copied executable in an isolated application
folder and a different working directory: the intro played automatically and
vtt.ini appeared only beside the executable. Escape, R replay and natural video
completion returned correctly to the menu. Relaunch skipped autoplay, preserved
the marker and retained R replay. Unit tests cover the same marker decisions,
existing settings, Unicode paths and write errors.

Validation completed: all **129 tests** pass through `./build/duskvtt_tests`;
`event_demo` delivers LOGIN and PING successfully. The Vulkan application was
launched and its role selection, DM setup/server start, player login and
two-instance chat were exercised with the rendered UI. The server toggle and
colored chat logs were also checked in the Vulkan application, including opening
and closing its UDP socket.
All six dice sprite definitions were checked against their actual sheet dimensions;
rendered screenshots verify frame changes, movement and disappearance after
playback in the Vulkan application. Each of the six roll commands was visually
checked for its matching die; D100 was checked to have no fallback animation.
The compound example `/roll 2d4 + 1d6` was visually verified to animate two D4s
and one D6 in separate directions and remove all three after playback.
Named campaign setup was checked in the rendered UI, including the required-name
error and successful creation from a separate temporary working directory. The
resulting JSON was parsed to verify its name, version and port. Application theme
textures are now preloaded from absolute asset paths so launch location does not
prevent the UI from loading.
Asset synchronization was also exercised in two rendered Vulkan instances launched
from a shared temporary working directory: named DM setup, player login, creation
of the `-client` folder, byte-for-byte binary transfer, live updates and additions,
and chat after synchronization all succeeded.
Continue was verified in the rendered Vulkan application with the native file
picker: canceling returned to setup, invalid JSON displayed an error, and a valid
manifest in a renamed folder opened the DM game. Start Server bound its saved
port; the original manifest and asset contents stayed unchanged.
The rendered Scene Creator was exercised with two real image files: Create and
Cancel, native image pickers, copied-image byte equality, selecting both scenes,
64-pixel and fractional grids, invalid tile input, panning, zooming, Fit Scene and
returning to the editor all succeeded. Preview screenshots were compared to
confirm grid and camera changes. Per-scene tile settings remained in scenes.json.

Automated tests cover validation, codecs/malformed input, camera math and grid
snapping, queue-based local chat and history bounds, actual ENet loopback joins,
two-player roster/chat synchronization, authoritative message attribution,
duplicate-name rejection, disconnects, cancellation, port conflicts, forged
server events, the Continue action, role-specific controls and resized layouts.
Server-stop tests verify two connected players are logged out, player identities
and rosters are cleared, and restart accepts a returning player. UI tests cover
toggle actions, colored log rows and scrolling across multiple chat groups.
UTF-8 regressions cover input/editing and wrapping, local and two-client chat,
codec round trips, byte limits, malformed sequences and control characters.
Command regressions verify D20 and multiple-die rolls, total ranges, result
length bounds, malformed/overflowing arguments, offline DM execution, matching
results and sender attribution across two clients, and host validation of raw
remote submissions without broadcasting errors or logging out the sender.
Roll styling tests verify the system format and distinct color, plain styling
for copied result text, server-only kinds, and invalid wire marker rejection.
Animation tests also verify notifications after the chat history fills or is
cleared, matching counters across clients, and no notifications for forged rolls.
Mixed-dice regressions verify each die type survives a burst across clients,
invalid/truncated wire metadata is rejected, unsupported dice never select D20,
and each sheet's aspect ratio is preserved.
Compound-roll regressions verify total sums, normalization, repeated types,
20-die limits, malformed groups/metadata, identical server results across clients,
per-die animation counters and the full expression in the gold chat result.
Individual-value tests verify deterministic expression order, the chat total,
wire count/range/truncation validation, shared values across clients, bounded
notifications and unsupported-die alignment. Result animation tests verify exact
reveal/hold/fade boundaries, frame-step independence and saturated elapsed time.
The rendered application also checks a single D20 and a mixed 2D4 + 1D6 roll
through motion, numeric reveal, fading and removal.

Asset-sync regressions cover client folder ownership and reuse, shared local
caches, nested UTF-8/binary/empty files, SHA-256 standard vectors, cache corruption,
size/count limits, unsafe paths, symlinks, protocol validation and transfer state
ordering. ENet tests cover initial login gating, two-client updates and deletions,
automatic publication, cancellation and retry, server restart, folder conflicts,
and rejection of client uploads. Cache tests verify that replacements preserve
unfinished files and that obsolete managed files can become directories or vice
versa without deleting unrelated player data.

Continue regressions verify UTF-8 names and JSON Unicode escapes, strict schema
validation, malformed/truncated files, invalid ports, unsupported versions, player
cache rejection, moved folders, file preservation and failed-load session
preservation. Picker tests cover main-thread polling of worker results, cancel,
backend errors and late callbacks. An ENet test resumes a moved campaign, binds
its saved port and syncs its existing assets to a player.

Scene regressions cover creation, independent image copies, UTF-8/quoted names,
duplicate names, limits, filesystem failures, rollback, unsafe metadata and links,
DM-only mutation, and Continue restoring scene definitions. UI tests cover long
lists across child groups, selection/scrolling, role visibility, modal blocking,
resize state and minimum-window layout. SceneSync tests cover UTF-8/fractional
metadata, invalid fields, atomic snapshots, replay/order/duplicate checks and
maximum-sized libraries. ENet tests verify live imports, image readiness before
activation, DM-only selection, grid edits, late joins, stop/restart/reconnect and
verified image replacements. The game combo is tested through real UI events.
The Vulkan game check also switches two saved scenes and verifies image/grid
changes and propagation of editor grid changes to the game.

Dice result textures are created once at startup for values 1–20 using the theme's
glyph font. The current DuskGPU `Renderer::drawText` API fits them to the die and
draws the black outline and fading gold result through tint, with no per-frame
text rasterization. DuskGPU owns these textures for the renderer's lifetime.

Rendered verification covered an empty campaign against the cover-scaled
background, creating a gridless main scene through the native image picker,
toggling gridless in the preview and game while retaining its tile size,
exclusive main-scene changes through the sidebar button, and reopening the
campaign to confirm the saved main scene appears first.

Scene-option regressions verify gridless/main creation and persistence, restoring
main scenes through Continue, legacy files, rejecting malformed/duplicate flags,
failed-save rollback, token-placement rules, restoring tile sizes and live updates
to current/late clients. UI tests cover disabled controls, exclusive main-scene
selection actions and both creation checkboxes at the minimum window size.

Exit-overlay regressions cover clearing chat focus, blocking background mouse and
keyboard actions, confirmation/cancel actions, live scene-combo replacement, and
hidden/visible resize state. The rendered application check covers OS window close,
Escape, Cancel, repeated close requests, resizing, Confirm exiting successfully,
and immediate exit from the welcome view. Title-bar close tests check Outer-layer
placement at both window sizes, no-background styling, icons and the respective
dismiss actions. Panel tests cover close/reopen actions, role changes and hidden
state across refresh/resize. Session-exit tests cover role-specific button actions
and layout, ending a host session with two connected players, released port reuse,
and player logout clearing local state while others stay connected and the player
can rejoin. Palette tests verify eight distinct non-purple choices, the DM color,
cycling beyond eight players, maximum IDs and roster round trips. UI/network
tests verify matching roster/chat colors from host and client perspectives,
distinct system/roll styling, departed senders and reused roster rows on rejoin.
History tests cover persisted retention at 1,000 messages, ordered 100-message
snapshots, maximum-sized wire payloads, malformed/truncated files and packets,
UTF-8/author/result round trips, failed-save recovery and link rejection, Continue
and named-campaign asset sync, replay/live ordering, reconnects without duplicate
roll effects, and ignored client-supplied history. The full suite passes 151 tests.

DuskUI popup regressions cover solid, sprite and nine-slice combos: the control
keeps its skin/indicator, options emit only solid rectangles and text, and
selection, keyboard highlight and press colors remain distinct. DuskUI core
tests pass when run from `external/duskui` (an existing GPU text-selection test
uses a fixture with paths relative to that directory). The cropped scene-arrow
frame preserves all visible pixels and doubles the visible width at the same
42-pixel control height.

Hint regressions cover delay boundaries, partial/full opacity, stable layout,
movement within/between components, unchanged/changed hint text, visibility and
enabled state, mouse capture, focus loss, view switches and invalid frame deltas.
The Vulkan integration check submits a partially transparent hint and verifies
that its text texture is reused when it becomes fully opaque.

Settings regressions cover default and restored values, role-specific updates,
first-launch marker preservation, unknown settings/comments, CRLF/BOM files,
Unicode application folders, INI punctuation in names, repeated/missing keys,
invalid input, and file errors that preserve the previous configuration.

## Remaining work

Saving/loading further gameplay state, authoritative tokens and further DM/player
commands remain deferred. The main scene is persisted and selected on campaign open.
Scene images can be imported in Scene Creator and PDFs in Library; management
of other asset types remains deferred. Files under the DM campaign’s `assets/` directory synchronize
while hosting.
Chat supports `/roll` with dice groups joined by `+`; numeric modifiers,
subtraction and other arithmetic operators remain deferred.
All clients render the DM-selected scene from their synchronized assets, including
its gridless setting. Campaigns without scenes show only the application background.
Scene creation/settings are DM-only; token editing remains deferred.
Names (1–32 bytes) use printable ASCII validation; chat (1–256 bytes) uses UTF-8
validation without control characters. Connections use ENet reliable UDP, without passwords or
transport encryption. New players receive the current roster and latest 100
shared chat messages from the DM's saved 1,000-message archive. Connection/login timeout is
six seconds, with ENet dead-peer detection configured for 3–6 seconds. Initial
asset syncing has a separate 30-second inactivity deadline. Inventory scans and
checksum calculations currently run on the application thread, so very large
asset sets can cause a pause; chunked file transmission is paced per frame.
