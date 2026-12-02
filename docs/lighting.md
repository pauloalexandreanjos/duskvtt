# Scene lighting

Open **Scene Creator** from DM Commands and select a scene. **Add Wall** and
**Add Light Source** are labeled buttons above its preview. They edit the
selected scene using the preview camera, without switching the players' active
scene. The **Turn lighting on/off** torch button remains in DM Commands and
controls the active game scene. Lighting starts off, showing the normal map.
Turning it on darkens the board and illuminates it with the configured sources.
The setting belongs to the scene and is shared with players.

Choose Add Wall and drag a rectangle in the preview. Rectangles block light and
cast shadows; they do not restrict token movement. The DM sees their outlines.
Click a wall or its outline to select it. Its left panel has Width and Height
in scene distance units and Rotation in clockwise degrees. Choose **Save wall**
or press Enter to apply those fields. Rotation uses the wall's center; wheel
scrolling over the preview rotates the selected wall by 5 degrees per step
instead of zooming. Angles wrap into the range 0–360 degrees.

Drag a wall to move it, preserving where it was grabbed. Its outline and shadow
preview the new position, and releasing saves it. **Delete** removes the wall.
Right-click or Escape cancels an unfinished rectangle or move. Releasing outside
the board or over a window cancels without saving. Close the properties panel
or press Escape again to deselect and resume normal wheel zoom.

Choose Add Light Source and click the preview. A light marker appears with a
default three-tile radius. Click a marker to open its properties in the creator's left panel;
edit its name and light radius, then Save light. Drag a marker to move the
source. Delete removes the selected light. Close the properties panel to return
to the scene list and tile settings. Light markers and wall outlines appear in
the creator preview. The preview shows configured light and shadows while
editing, independently of the live scene's lighting toggle. Editor changes are
saved and synchronized; changing the preview selection or camera stays local.

The entity editor has a Light field, including the current scene's distance
unit. Zero emits no light. Positive values are radii in the scene's distance
units: with 1.5 mt per tile, a radius of 3 mt illuminates two tiles around the
token. Lights stay at the token's current position while dragging, then follow
the movement animation after the move is accepted. Player tokens,
NPCs, and monsters support the same field. Changing health does not change
emission, and hiding health bars does not suppress light synchronization.

Each source fades smoothly to darkness at its configured radius. Walls affect
each source independently, so another light can illuminate an existing shadow.
Dark areas retain a small amount of ambient light. The board and tokens receive
the lighting mask; UI windows, editing handles, and measuring tools stay readable.
On players' boards, monster names and health bars are hidden when the monster's
animated center is outside all light radii or blocked by walls. The small ambient
brightness does not reveal labels. Scene lights, board items, and token emission count;
another unblocked light can reveal a monster in one source's shadow. DM, NPC,
and Player labels follow the existing global visibility controls.
All gridded scenes support lighting. Gridless scenes bypass it and disable the
DM's lighting commands, retaining settings for later use with a grid.

Walls, named light sources, and the enabled flag are stored atomically in each
scene's `lighting` member in `scenes.json`. Entities store `lightRange` in
`tokens.json`. Items store `lightRange` in `items.json`; only items placed on the
active board emit light. Their radius uses the scenario's distance units and
the same wall shadows as tokens. Inventory items emit no board light.
Existing metadata defaults to lighting off and zero emission.
Limits are 128 rectangular walls and 64 scene light sources per scene, 48 UTF-8
bytes per light name, and finite coordinates/radii from 0 to 1,000,000. Walls
must have positive dimensions and a finite rotation from 0 (inclusive) to 360
(exclusive). Old walls default to zero rotation. Invalid edits and failed writes
keep the previous saved state. Scene metadata is bounded to 16 MiB.

SceneSync entries append a version-2 lighting extension with the enabled flag,
wall count and wall records, then light count and light records. Each record
has a stable ID; coordinates, dimensions, and ranges use the existing encoded
double format. Wall records include a double clockwise rotation in degrees;
version-1 wall records default to zero rotation. TokensSync format 7 appends a
double light radius to each entity record, independently of health visibility.
Legacy snapshots remain readable.
Only the DM may edit lighting; players receive it through normal host snapshots,
including on join and reconnect.

Rendering follows DuskGPU's light demo: radial light masks and rectangular shadow
volumes. Three reusable intermediate targets accumulate any number of visible
lights. A small VTT shader applies the result as a darkness overlay clipped to
the board. This does not modify the DuskGPU checkout. Building requires `glslc`
(for example, the shaderc compiler package); CMake compiles
`assets/shaders/light-mask.vert` and `.frag` into the build's `shaders` directory.
