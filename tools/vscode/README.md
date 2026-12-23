# Angels95 VS Code extension

One unified extension (`tools/vscode/angels95`) replaces the previous separate
`angels95-ozone` and `angels95-ozls` packages. It supports all four Angels95 /
AngelTech data languages plus the project build/run workflow.

| Item | Value |
|---|---|
| Folder | `tools/vscode/angels95` |
| Extension ID | `tribewarez.angels95` |
| Languages | `ozone` (`.ozone`), `ozls` (`.ozls`), `ozpawn` (`.cfg`), `ozmat` (`.ozmat`) |
| Extension details | [`angels95/README.md`](angels95/README.md) (includes screenshots) |

The extension is plain JavaScript with no npm build step.

---

## Install

### Option A — junction (recommended for this repo)

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools/vscode/install.ps1
```

This junction-links `tools/vscode/angels95` into `%USERPROFILE%\.vscode\extensions`
and removes junctions for the old split extensions (`tribewarez.angels95-ozone-*`
and `tribewarez.angels95-ozls-*`). Edits take effect after **Developer: Reload Window**.

```powershell
# remove all Angels95 extension junctions (the repo is never touched)
powershell -File tools/vscode/uninstall.ps1
```

### From a release (no checkout needed)

Every Angels95 release from b161 on has `angels95-vscode-<version>.vsix` attached:

```sh
code --install-extension angels95-vscode-2.1.2.vsix
```

or *Extensions* view > *...* > *Install from VSIX...*. CI builds it with
`python3 tools/vscode/package_vsix.py --out release --name-suffix=-vscode`, the
cross-platform twin of `package-vsix.ps1` (same manifest and file list).

### Option B — build and install a `.vsix`

```powershell
# writes tools/vscode/dist/angels95-2.1.2.vsix
powershell -NoProfile -ExecutionPolicy Bypass -File tools/vscode/package-vsix.ps1

# build + install through the VS Code CLI
powershell -File tools/vscode/package-vsix.ps1 -Install
```

Then **Developer: Reload Window**.

### Workspace settings

`.vscode/` is gitignored, so this is a per-checkout change. The current
`.vscode/settings.json` maps:

```jsonc
"*.ozone": "ozone",
"*.ozls": "ozls",
"*.ozmat": "ozmat",
"**/Pawn/PawnDefs/*.cfg": "ozpawn",
"**/Pawn/Player/characters.cfg": "ozpawn"
```

A previous minimal extension in `.vscode/angels-ozls/` is superseded and left
untouched.

---

## Features

### OZONE / OZLS / OZMAT highlighting

- **OZONE (`source.ozone`)**: grammar follows `Source/World/OzoneParser.cpp` —
  CSG/primitive brushes, entities, zones/lights, mesh props, emitters,
  PathNodes, WindZones, doors, surface/zone/mesh kwargs, flags and paths.
  Faithful quirks: `#` only comments in column 0, `//` is not a comment, and
  `surfAlpha=` / `surfCutoff=` / `surfGlowScale=` are marked deprecated.
- **OZLS (`source.ozls`)**: entity types including the data-driven
  `item`/`gearset`/`gearrules`/`equipslot`/`hudelement`/`gearfit` defs,
  `extends "BaseDef"` inheritance, top-level `title`/`description`/`abstract`,
  stats, vec3 tuples, strings/booleans, hooks and opcodes.
- **OZMAT (`source.ozmat`)**: material graph directives, node types, gates,
  channel suffixes, unset markers, quoted paths and node references.
- **OZpawn (`source.ozpawn`)**: PawnDefs and the character roster `.cfg`.

The extension README contains the highlighting screenshots:
`media/screenshots/ozls-highlighting-description.png`,
`ozls-highlighting-stats.png`, `ozone-highlighting.png`,
`ozmat-highlighting.png`.

### Outline / Symbols

- **OZONE Outline**: flat or grouped by kind (`Brushes: box 61`, `Brushes: cyl 9`,
  `light (12)`, …). Grouped categories are now genuinely expandable —
  `groupSymbol` sets the `DocumentSymbol.children` property instead of passing
  it as a non-existent 6th constructor argument. Controlled by
  `angels95Ozone.outline.grouped` (default `true`; `false` = flat list).
- **OZLS OZMAT OZPawn Symbols**: `Ctrl+Shift+O` shows the entity root, Properties,
  stats, actions/hooks with lines, variants, Bake/nodes/gates for OZMAT, and
  Problems (`media/screenshots/ozls-outline.png` in the extension README).
  Hover docs cover all stats including gear/HUD stats from
  `GameData/Global/Defs`. CodeLens shows counts and hook line totals.
- **Angels95 Defs & Materials** explorer view: active document structure plus
  workspace indexes of `.ozls` defs by type, `PawnDefs/*.cfg`, and
  `GameData/Materials/*.ozmat`.

### Hover and diagnostics

- OZONE: primitive/entity signatures, positional argument docs, `flags=`
  bitmask decoding, kwarg docs, deprecated surface kwargs.
- OZLS: stat/hook/opcode/entity-type docs, inheritance (`extends`), top-level
  keys; diagnostics for silent engine pitfalls (malformed header, unquoted
  `extends`, `vec3` prefix, missing `=`, unquoted stat spaces, unknown keys,
  invalid action labels, unclosed blocks).
- OZMAT: directive/node/gate/channel docs and parse-error diagnostics.
- OZPawn: non-numeric `std::stof` crash values and fractional integer fields.

### Jump to Definition and Documentation (`.ozls`)

- **Jump to Definition** (`angels95.jumpToDefinition` / F12 `DefinitionProvider`)
  resolves `extends` parents, def-name stat values (`drop_def`,
  `starting_weapon`, `requires`, `target`, `sector`, `next`, `objectives`,
  `game`, `allowed_*`), `world=` / `change_world` world paths, action def refs
  (`spawn_pawn`, `spawn_pickup`, `grant_item`, `emit_event`, `objective`), and
  `goto`/`jump` labels; resolves pawn `.cfg` defs as a fallback.
- **Jump to Documentation** (`angels95.jumpToDocumentation` /
  `angels95.openDoc`) opens a right-side (`ViewColumn.Beside`) **Angels95 Docs**
  webview with a searchable component sidebar, schema docs from `data.js`, and
  generic reference sections copied from `Wiki/LightningScript.md` /
  `Wiki/Game-Hierarchy.md` (bundled in `angels95/docs/`). Components include
  entity types, top-level properties, keywords, hooks, opcodes, stat prefixes,
  stats and workspace defs. Hovers add an *Open Angels95 documentation* link;
  editor title/context menus expose both commands.

### Build and Start

In any workspace containing `build.cmd`:

- Floating **Build** (`$(tools)`) editor-title button runs `build.cmd`; output
  streams to **Output → Angels95 Build** with status-bar feedback.
- Floating **Start Game** (`$(play)`) appears after a successful build (or when
  `System/Angels95.exe` already exists) and launches `System/Angels95.exe` from
  the repo root.
- Dockable **Angels95 → Build & Run** panel tab with clickable Status, Build,
  Start Game, Run Game and Build Output rows and title-bar buttons.
- Status bar Build / Start Game buttons.
- Commands: `Angels95: Build (build.cmd)`, `Angels95: Start Game`,
  `Angels95: Run Game (System/Angels95.exe)`, `Angels95: Show Build Output`.
- VS Code tasks `build-cmd` and `run-game`; debug configuration
  `Launch Angels95 (game)` points at `System/Angels95.exe`.
- Settings: `angels95.build.args`, `angels95.game.args`,
  `angels95Ozone.outline.grouped`.

The extension README has the provided Build & Run screenshot:
`media/screenshots/build-and-run.png`.

---

## Testing

```powershell
node tools/vscode/test/smoke.js
```

The smoke test stubs the `vscode` module and:

- parses `GameData/Worlds/TestMap/World.ozone` (230 boxes, zero diagnostics),
  checks flat and grouped Outline + expanding group children, `flags=16` hover
  and OZONE diagnostics
- parses `Pistol_01.ozls`, checks stats/hooks/symbols, hover text and CodeLens
  titles; parses every `.ozls` in `GameData/Global/Defs` cleanly
- parses `RustyMetal.ozmat`, checks nodes/gates/bake/hash, hover, CodeLens,
  channel handling and deliberate parse errors
- parses `Walker.cfg` and checks numeric crash diagnostics
- checks unified manifest contributions (4 languages/grammars/snippets, all
  commands/views/settings/README screenshots), build helper logic, and an
  activation pass with both OZONE and OZLS/OZMAT providers
- compiles every TextMate regex in all four grammars
- walks the TreeView provider (active document + workspace/material indexes)

---

## Layout

```
tools/vscode/
├── install.ps1                  junction install (removes old split junctions)
├── uninstall.ps1
├── package-vsix.ps1             zip-based .vsix (includes README details)
├── test/smoke.js                headless verification
├── angels95/
│   ├── package.json
│   ├── README.md                extension details + screenshots
│   ├── language-configuration.json          (ozls)
│   ├── pawn-language-configuration.json
│   ├── ozmat-language-configuration.json
│   ├── ozone-language-configuration.json
│   ├── media/angels95.svg
│   ├── media/screenshots/*.png
│   ├── docs/{LightningScript,Game-Hierarchy}.md   copied generic Wiki docs
│   ├── syntaxes/{ozone,ozls,ozpawn,ozmat}.tmLanguage.json
│   ├── snippets/{ozone,ozls,ozpawn,ozmat}.json
│   └── src/
│       ├── extension.js         main activate + build/run + OZLS/OZMAT/ZP providers
│       ├── ozone.js             OZONE providers (Outline/hover/diagnostics)
│       ├── ozone-parser.js      OZONE line parser
│       ├── ozone-data.js        OZONE keyword/kwarg/flag docs
│       ├── parser.js            OZLS/OZMAT/OZpawn parsers
│       ├── data.js              OZLS/OZMAT/OZpawn definitions/docs
│       ├── navigation.js        cursor -> component classification (def/docs)
│       ├── docs.js              docs catalog + right-pane webview renderer
│       ├── markdown.js          dependency-free Markdown renderer
│       ├── assist.js            hover + CodeLens
│       ├── symbols.js           DocumentSymbol/Outline builders
│       ├── tree.js              Structure TreeView + workspace indexes
│       ├── diagnostics.js
│       ├── cache.js
│       └── build.js             build.cmd / System/Angels95.exe helpers
└── dist/                        built .vsix output (gitignored)
```

---

## Extending

| Change | Where |
|---|---|
| new OZONE keyword / entity / argument | `angels95/src/ozone-data.js` + `syntaxes/ozone.tmLanguage.json` |
| new surface flag | `angels95/src/ozone-data.js` (`FLAG_BITS`), mirroring `Source/World/SurfaceFlags.hpp` |
| new OZONE Outline group | `angels95/src/ozone.js` (`buildSymbols` — set `sym.children`, never a constructor arg) |
| new LightningScript entity type | `angels95/src/data.js` (`ENTITY_TYPES`) + `syntaxes/ozls.tmLanguage.json` type alternation |
| new opcode / hook | `angels95/src/data.js` (`OPCODES` / `KNOWN_HOOKS`) + `syntaxes/ozls.tmLanguage.json` |
| new `.ozls` top-level key | `angels95/src/data.js` (`TOP_KEYS`) + `syntaxes/ozls.tmLanguage.json` `top-keys` |
| new pawn `.cfg` key | `angels95/src/data.js` (`CFG_KEYS`, plus `NUMERIC_CFG_KEYS` / `INT_CFG_KEYS`) |
| new `.ozls` stat key / stat prefix | `angels95/src/data.js` (`STAT_DOCS` / `STAT_PREFIXES`) |
| new `.ozmat` directive / node type / gate | `angels95/syntaxes/ozmat.tmLanguage.json` + `src/data.js` (`OZMAT_*`) + `src/parser.js` + `src/assist.js` |
| build/run button behaviour or game executable path | `angels95/src/build.js` + `src/extension.js` (`runBuild` / `startGame`) |

Authoritative sources: `Source/World/OzoneParser.cpp`,
`Source/World/OzOzoneLoader.cpp`, `Source/World/SurfaceFlags.hpp`,
`Source/Script/LightningScriptParser.cpp`,
`Source/Script/LightningScriptContext.cpp`, `Source/World/ZoneTypes.hpp`,
`Source/World/LevelSettings.hpp`, `Source/Material/OzMaterial.cpp`,
`Source/Material/MaterialRegistry.cpp`, `Source/Pawn/GearTable.hpp`,
`Source/UI/HudDefs.hpp` and `Source/Core.hpp`'s `.cfg` loader.
