# Resize cursors

DuskUI selected the correct resize cursor on mouse motion, but `setVisible(false)`
and `setEnabled(false)` reset the cursor globally. Normal VTT frame updates hide
unrelated controls repeatedly, so hovering a container edge briefly selected a
resize cursor before the next update restored the arrow.

The fix belongs in DuskUI. Visibility, enabled-state and resizability setters now
ignore unchanged values. State changes refresh the cursor at the last pointer
position and preserve the edge direction while resizing. Hiding or disabling the
hovered container restores the normal cursor. Unrelated controls leave the resize
cursor intact. Headless contexts retain lazy layout behavior.

The incremental dependency fix, API documentation and SDL cursor regression tests
are saved in [duskui-resize-cursor.patch](duskui-resize-cursor.patch). Apply it to the
DuskUI checkout after the existing application patches:

```sh
git -C external/duskui apply ../../docs/duskui-resize-cursor.patch
```

Validation includes DuskUI's system-cursor integration test and a Vulkan VTT check
that hovers all edges and corners of Commands, Players Online and Library across
multiple frame updates. No DuskGPU changes are required.
