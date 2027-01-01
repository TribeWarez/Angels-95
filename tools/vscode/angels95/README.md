# Angels95 / AngelTech Support

![Angels95 icon](https://raw.githubusercontent.com/TribeWarez/Angels-95/master/tools/vscode/angels95/media/icon.png)

One VS Code extension for the **Angels95 / OmegaTech / AngelTech** toolchain:
OZONE worlds, LightningScript (`.ozls`), pawn definitions (`.cfg`), OZMAT
material graphs, and the build/launch workflow.

**Extension ID:** `tribewarez.angels95`

---

## OZONE / OZLS / OZMAT Highlighting

Full TextMate grammars for all four languages:

- **OZONE (`.ozone`, scope `source.ozone`)** — brushes, CSG operators, entities,
  zones, lights, mesh props, particle emitters, PathNodes, WindZones, doors,
  surface kwargs, flags and paths, following `Source/World/OzoneParser.cpp`.
- **OZLS (`.ozls`, scope `source.ozls`)** — entity types including the
  data-driven `item` / `gearset` / `gearrules` / `equipslot` / `hudelement` /
  `gearfit` defs and the RPG `character` / `dialogue` / `quest` / `catalog` /
  `loot` / `gather` / `route` / `hub` defs, `extends "BaseDef"` inheritance,
  top-level `title` / `description` / `abstract`, stats, `$vars`, action hooks
  and every script opcode.
- **OZMAT (`.ozmat`, scope `source.ozmat`)** — material graph directives
  (`ozmat`, `material`, `node`, `output`, `bake`, `pos`, `hash`, `baked`),
  `texture` / `constant` / `multiply` / `normal` nodes, gates, channel suffixes
  and unset markers.
- **Pawn `.cfg` (scope `source.ozpawn`)** — PawnDefs and the character roster.

![OZLS description hover and highlighting](https://raw.githubusercontent.com/TribeWarez/Angels-95/master/tools/vscode/angels95/media/screenshots/ozls-highlighting-description.png)

![OZLS stats hover and highlighting](https://raw.githubusercontent.com/TribeWarez/Angels-95/master/tools/vscode/angels95/media/screenshots/ozls-highlighting-stats.png)

![OZONE highlighting in World.ozone](https://raw.githubusercontent.com/TribeWarez/Angels-95/master/tools/vscode/angels95/media/screenshots/ozone-highlighting.png)

![OZMAT material graph highlighting](https://raw.githubusercontent.com/TribeWarez/Angels-95/master/tools/vscode/angels95/media/screenshots/ozmat-highlighting.png)

Hover a keyword, kwarg, stat, hook, opcode, variable or entity type for the
runtime rule and argument meaning. Diagnostics mirror the silent engine
gotchas: indented `#` / `//` comments, malformed headers, unquoted `extends`,
`vec3` prefixes, missing `=`, short light/portal/trigger lines, unknown
top-level keys and more.

---

## OZONE Outline

The OZONE Outline lists every brush and entity as its own item, or groups them
by kind (`Brushes: box 61`, `Brushes: cyl 9`, `light (12)`, `npc (8)`, …) —
and **each category is expandable** to its individual brushes/entities.

![OZONE grouped Outline](https://raw.githubusercontent.com/TribeWarez/Angels-95/master/tools/vscode/angels95/media/screenshots/ozone-outline.png)

Grouped mode is controlled by the setting:

```jsonc
"angels95Ozone.outline.grouped": true   // default; false = flat list
```

Outline items open directly at their line when clicked; hover in the editor
explains primitives, positional arguments, flags and kwargs.

---

## Jump to Definition and Jump to Documentation

On `.ozls` files, component navigation works from the editor:

- **Jump to Definition** (`F12` / `Ctrl+Click`, Command Palette
  `Angels95: Jump to Definition`, or the editor context menu) resolves:
  - `extends "BaseDef"` — both the `extends` keyword and the parent name jump
    to the base `.ozls` def
  - stat values that name defs (`drop_def`, `starting_weapon`, `requires`,
    `target`, `sector`, `next`, `objectives`, `game`, `sectors`, `missions`,
    `allowed_*`)
  - `world = <World>` and action `change_world "<World>"` → the world's
    `World.ozone`
  - action arguments: `spawn_pawn`, `spawn_pickup`, `grant_item`, `emit_event`,
    `objective`
  - `goto` / `jump` labels inside action blocks
  - pawn `.cfg` defs when the referenced name is not an `.ozls` def
  - language components with no workspace file (entity types, properties/stat
    keys, keywords, hooks, opcodes) open a read-only virtual definition page on
    `F12`; from the `Jump to Definition` command they open that component's
    entry directly in the right-pane documentation viewer.
- **Jump to Documentation** (Command Palette, editor context menu, the book
  button in the `.ozls` editor title, or the **Open Angels95 documentation**
  link in every hover) opens the **Angels95 Docs** viewer in the right pane
  beside the editor.

The viewer has a searchable component index (Entity Types, Top-level
Properties, Keywords, Action Hooks, Opcodes, Stat Prefixes, Stats, Workspace
Defs) and renders component docs from the extension schema plus generic
reference sections copied from `Wiki/LightningScript.md` and
`Wiki/Game-Hierarchy.md` (bundled under `docs/`). Clicking a workspace def in
the index shows its type/parent/properties/stats/actions/variants/problems.

---

## Build and Start Features

In any workspace containing `build.cmd`:

- **Floating Build button** (`$(tools)`, editor title top-right) runs
  `build.cmd`, streams output to **Output → Angels95 Build**, and shows
  progress/result in the status bar.
- **Floating Start Game button** (`$(play)`) appears after a successful build
  (or when `System/Angels95.exe` already exists) and launches the game from
  the repo root, matching `System/run.bat`.
- **Dockable Build & Run pane** — the **Angels95 → Build & Run** tab in the
  bottom Panel (next to Terminal/Output/Problems) with clickable rows for
  Status, Build, Start Game, Run Game and Build Output. Drag the tab to the
  Secondary Side Bar or another view container to snap it elsewhere.
- **Status bar buttons** — `$(tools) Build Angels95` and `$(play) Start Game`.
- **Command Palette** — `Angels95: Build (build.cmd)`,
  `Angels95: Start Game`, `Angels95: Run Game (System/Angels95.exe)`,
  `Angels95: Show Build Output`.
- **VS Code tasks** — `build-cmd` (`build.cmd fast` + assemble `System/`) and
  `run-game` (`System/Angels95.exe` from the repo root); the
  `Launch Angels95 (game)` debug config points at `System/Angels95.exe`.

![Build & Run pane](https://raw.githubusercontent.com/TribeWarez/Angels-95/master/tools/vscode/angels95/media/screenshots/build-and-run.png)

Settings:

```jsonc
"angels95.build.args": "fast",                  // extra args for build.cmd
"angels95.game.args": "--world Moonlit_Hill"    // extra args for the game
```

---

## OZLS Outline and Symbols

![OZLS Outline symbols](https://raw.githubusercontent.com/TribeWarez/Angels-95/master/tools/vscode/angels95/media/screenshots/ozls-outline.png)

`Ctrl+Shift+O` on a `.ozls` shows the entity and its sections:

- **Properties** — top-level keys (`title`, `description`, `abstract`, `mesh`,
  `icon`, …)
- **stats** — every key/value with its parsed type (float, string, vec3)
- **actions** — each hook with its script lines and opcodes
- **variants** — `lvlN` tiers and `mesh_override` / `texture_override`
- **Problems** — diagnostics with line numbers

Hovering a stat explains what consumes it, including all gear/item/HUD stats
in `GameData/Global/Defs`; CodeLens above `stats { }`, `actions { }`,
`variants { }` and each hook shows counts and line totals. The
**Angels95 Defs & Materials** Explorer view lists every workspace `.ozls` by
type, every `PawnDefs/*.cfg`, and every `GameData/Materials/*.ozmat`, plus the
active document's clickable structure.

Pawn `.cfg` files get the same Outline symbol tree and hover docs in both flat
`PawnDefs/*.cfg` and `[Section]` roster forms.

---

## Installation

Install from the built `.vsix`:

```powershell
code --install-extension tools/vscode/dist/angels95-2.1.3.vsix
```

Or for repository development, junction-link it with:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools/vscode/install.ps1
```

Then run **Developer: Reload Window**.
