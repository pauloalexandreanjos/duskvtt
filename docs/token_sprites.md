# Token sprites

The entity editor offers 76 static portraits: four characters and 72 portraits
from the monster sheets. Its scrollable image grid highlights the selected
portrait and shows its name. The same image appears in the entity list, during
dragging, on the table, and in the player roster when assigned.
See [Tabletop tokens](tokens.md) for placement and synchronization.

`assets/sprites/tokens.json` uses the shared `duskvtt-tokens` texture from
`assets/tokens.png` (1774 × 887 pixels). The sheet has eight columns and four rows:

| Row, top to bottom | Sprite prefix | Portrait |
| --- | --- | --- |
| 1 | `human-warrior` | Brown-haired human |
| 2 | `red-haired-elf` | Red-haired elf |
| 3 | `dwarf` | Red-bearded dwarf |
| 4 | `silver-haired-elf` | Silver-haired elf |

Every frame has a matching single-frame state, numbered `01` through `08`
from left to right, such as `human-warrior-03`. Each character also has:

- `<prefix>-idle`: the first frame, held still.
- `<prefix>-cycle`: all eight frames in order, looping at 100 ms per frame.

Frames use 222 × 222 source rectangles so each portrait has the same square
size. The image dimensions do not divide evenly into the grid; origins follow
the proportional grid boundaries, with at most one pixel of overlap in the
padding between portraits. All rectangles remain inside the texture.

```cpp
const auto id = renderer.sprites().load(
    "tokens", "assets/sprites/tokens.json", renderer.textures());
renderer.textures().execute();
const auto &tokens = renderer.sprites().access(id);
dusk::SpriteState state;
state.play(tokens, "human-warrior-idle");
// Other choices: "human-warrior-03", "red-haired-elf-cycle", etc.
```

`assets/sprites/monsters1.json`, `monsters2.json`, and `monsters3.json` each
define 24 single-frame portraits from their matching 1536 × 1024 PNG. Each
frame has a `<name>-idle` state that holds still without looping. Names, labels,
and sheet assignments are listed in `vtt::TokenPortraits` in `src/tokens.hpp`.

| Definition | Texture | Portrait indices | Contents |
| --- | --- | --- | --- |
| `monsters1.json` | `duskvtt-monsters1` | 4–27 | Goblins, orcs, dragons, undead, and other monsters |
| `monsters2.json` | `duskvtt-monsters2` | 28–51 | Animals, giant insects, and a werewolf |
| `monsters3.json` | `duskvtt-monsters3` | 52–75 | Bandits, soldiers, knights, cultists, and assassins |

All three sheets have six columns and four rows, ordered left to right, then
top to bottom. The first two sheets use 256 × 256 frames on a regular
256-pixel grid. The third sheet has closer vertical spacing: its 256 × 240
frames start at y = 40, 280, 520, and 760 to keep each medallion inside its
crop without including the neighboring rows.

Portrait indices 0–3 retain the original character choices. New choices are
appended so saved campaigns keep their images. The existing byte-sized portrait
field supports all 76 choices in campaign files and network snapshots without
a format change. The application preloads every sheet by absolute path.

For example, load `monsters1.json` with the `duskvtt-monsters1` texture and play
`goblin-hooded-idle`, or load `monsters3.json` and play `guard-idle`.
