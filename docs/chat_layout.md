# Chat layout

Chat messages and the heading use a dedicated atlas generated from the
`quest-chat` font at 14 px. Glyphs render at their native size, with wrapping and
row spacing measured from that same atlas. The panel height is
220 logical pixels, reduced to 28% of the viewport height in smaller windows.
It stays 16 pixels from the left and bottom edges. The input and Send button
are 32 pixels tall; history remains scrollable and follows new messages only
while already scrolled to the bottom.

The local DuskUI checkout adds `setLabelFontAtlas`, which selects a renderer-owned
atlas for a label, including after its text changes. The default UI atlas and
dice result atlas remain independent. The change is preserved in
[duskui-label-font-atlas.patch](duskui-label-font-atlas.patch).
After applying the existing dependency patches, restore it with:

```sh
git -C external/duskui apply ../../docs/duskui-label-font-atlas.patch
```
