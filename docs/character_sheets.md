# Character sheets

The DM opens **Character Sheet Builder** in DM Commands. Its PDF selector uses
PDFs already imported through Library. Opening the builder refreshes the campaign's
asset inventory, so saved sheets also load immediately after Continue, before
opening Library or starting the server. Missing PDFs show a message in the builder.
Each campaign has one character sheet layout. The builder has two independently
scrolling panels with fixed titles. **Character sheet** on the left holds the PDF
selection, Save, field-creation tools and **Campaign Attributes** button.
**Field properties** on the right holds the selected field, its name, default value,
attribute link, Apply and Delete. **Campaign Attributes** opens a separate window
with a scrollable list and New Attribute, Delete Attribute and Close buttons.
New Attribute opens a modal for its name and default value; Cancel/Escape closes
the modal without changing the draft. Empty or duplicate names show an error in
the modal. Selecting an attribute selects its linked field; close the manager
to position or edit that field. The PDF stays between the panels. Panel and
control widths adapt to the window size. Sheet naming and template selection
are no longer exposed.
A sheet is a reusable layout; each assigned player has independent values.

1. Select an imported PDF. A new layout starts with **Name** (default `Player`)
   and **Max Health** (default `1`) as linked text fields near the top-left of
   page one. Position and resize these fields on the sheet.
2. Click **Draw Text Field** or **Draw Checkbox**, then drag a rectangle on the
   PDF. Names appear centered above each field in a dark grey badge at 0.7
   alpha with white text. Drag an existing field to move it or its edges/corners
   to resize it.
   **Selected field** selects a field and navigates to its page. Escape cancels
   drawing. The page counter supports direct page jumps, and paper edges turn
   pages. Blank paper can be dragged; the mouse wheel zooms, including over inputs.
3. Open **Campaign Attributes**, click **New Attribute**, enter a name and
   default value, then click **Create**. Every attribute automatically gets a
   linked text field on page one, near the top-left. Attributes are also available
   under **Linked attribute** in Field properties: select one and apply it to
   another field. Several fields can share an attribute, including across pages.
   An attribute's last linked field cannot be deleted or unlinked until another
   field is linked, or the attribute is deleted in the manager. Deleting an
   attribute unlinks its fields. Saving also creates fields for older attributes
   that had no link. Changing the PDF retains IDs, links and player values and
   moves the fields to page one for repositioning on the new document.
4. Set **Default field value** and apply the field.
   A checkbox default is `true` or `false` (empty means unchecked). Linked fields
   share their attribute's default; applying a linked field's default updates that
   shared default. Click **Save Character Sheet** to publish the
   layout and defaults. The builder never edits a player's filled values.
   Back/Escape leaves the builder without saving pending layout edits.

The builder and fillable character sheet are separate views. Only the GM can
open the builder. New players receive the campaign's saved sheet when
joining; saving the layout also prepares sheets for players already
online. Existing assignments and filled values are preserved. Login names identify
saved characters case-insensitively, including after reconnecting.

Players open **Character Sheet** in Player Commands after their sheet and PDF
assets synchronize. The GM right-clicks a player's name in **Players Online** and
chooses **Open character sheet** (left-click remains a shortcut). The menu also
offers **Kick player** for remote players while hosting. Kicking disconnects that
player and updates everyone's roster; saved character values remain available
when they rejoin. Both roles use the same fillable view, with fields positioned on
the PDF exactly as configured in the builder. Filled text uses a dedicated 128px
atlas of the same Quest font, fitted with linear sampling, so zooming enlarges
high-resolution glyphs instead of the small default UI glyphs. The atlas is
created once and reused across fields, edits and sheet opens. Caret, selection
and pointer hit positions use its metrics as well. Field text and padding scale to
fit the field's width and height as the PDF is zoomed, keeping the full value
visible even in small stat boxes. Caret and selection follow the fitted text. The layout cannot be edited there.

Text edits, Enter, leaving a field and checkbox clicks update an unsaved draft.
Linked fields share the draft value, including across pages. Click **Save** below
the sheet to persist all changes together in `players.json`; while zoomed or
panned, Save remains reachable at the bottom of the viewport. The player waits for
server confirmation before the view reports success. Failed saves retain the
draft for correction or retry. Back/Escape discards unsaved edits. Updates from
other users refresh untouched fields without overwriting a local draft. Players
can save only their own sheet; the GM can save any player's sheet.

The server identifies the owner from the logged-in connection and sends saved
state to connected clients. Character names and values are shared campaign data.

PDFs retain their existing linear sampling, two rendering resolutions and
five-page cache on either side of the current page. Resolution changes do not
change field geometry. Field positions and sizes are normalized fractions of a
page, with a top-left origin. The original PDF is unchanged.

## Storage

The DM's campaign contains `players.json`, created for new campaigns and when
opening older campaigns that do not have one. Saves replace the file atomically.
Malformed metadata prevents Continue from replacing the current session.
A version-1 file has this structure:

```json
{
  "version": 1,
  "sheets": [{
    "id": 1,
    "name": "Adventurer",
    "pdf": "library/Character Sheet.pdf",
    "attributes": [{"id": 1, "name": "Strength", "default": "10"}],
    "fields": [{
      "id": 1, "name": "Strength", "page": 1, "attribute": 1,
      "kind": "text", "x": 0.15, "y": 0.3, "width": 0.12, "height": 0.04,
      "default": ""
    }]
  }],
  "players": [{
    "name": "Alice", "sheet": 1,
    "attributes": {"1": "18"}, "fields": {}
  }]
}
```

Pages start at 1. An `attribute` of 0 makes a field independent: its saved value
is stored in the player's `fields` map under that field's ID. Linked fields read
and write the player's `attributes` map. Missing values use the attribute default
or the field default (empty text/unchecked checkbox when omitted). The optional
field `default` property keeps existing version-1 files compatible. Values are strings; checkbox edits use
`"true"` or `"false"`. IDs are scoped to their sheet. Removing fields or attributes
prunes obsolete saved values when the template is saved.

The version-1 `sheets` array is retained for storage/protocol compatibility, with
at most one layout. Older files with multiple templates are converted on opening:
the first becomes the campaign layout, and players on other layouts keep values
whose attribute names or independent field names/types match. Before conversion,
the complete original file is backed up as `players-multiple-sheets-*.json` in the
campaign folder, retaining all previous layouts and values.

Bounds: one layout, 128 fields and 64 campaign attributes, 64 saved player
records, 256 UTF-8 bytes per value and 60 KiB for the complete file. Names and
values reject control characters. Field rectangles must stay inside their page.
PDF paths are relative to `assets/` and must refer to an imported PDF when saving
through the application. Symlink or non-file metadata destinations are rejected.
PDF assets use the existing asset transfer; character metadata uses reliable
state snapshots, atomic batch value submissions and explicit save acknowledgements,
identified by the server connection, with no PDF raster data transferred.

## Dependency patches

The field text fitting API is included in the local DuskUI and DuskGPU checkouts.
When replacing those dependencies, apply these patches on top of the existing
project dependency changes, from the application root:

```sh
git -C external/duskui/external/duskgpu apply ../../../../docs/duskgpu-scaled-default-glyphs.patch
git -C external/duskui apply ../../docs/duskui-input-auto-fit.patch
git -C external/duskui apply ../../docs/duskui-input-font-atlas.diff
```

DuskUI adds `setInputAutoFit`; DuskGPU adds a destination-rectangle overload for
drawing its default glyph atlas. Both preserve existing callers and defaults.
The input-atlas patch adds `setInputFontAtlas`, allowing sheet inputs to use a
separate high-resolution atlas without changing the default UI font. DuskGPU
already supports named-atlas drawing and requires no additional changes.

The Name and Max Health attributes are mandatory. Their saved `role` (0 ordinary,
1 player name, 2 maximum health) keeps the link stable when display names change.
The builder cannot delete either attribute or remove its last linked text field.
Name defaults and player values must contain 1–48 UTF-8 bytes and cannot be blank;
Max Health must be a whole number from 1 to 1,000,000. Invalid saves leave the
previous values in place. These values supply the automatically created player
entity's name and maximum health. Editing maximum health in the GM entity
editor also saves the new value to the sheet. Current entity health is managed
by the GM.
Existing campaigns gain missing required attributes/fields on load. Existing Name
or Character Name and Max Health, Maximum Health, Max HP or Health Points
attributes are adopted with their IDs, positions, links and saved values intact.
