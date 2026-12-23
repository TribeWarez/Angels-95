# VS Code extension

**Angels95 / AngelTech Support** (`tribewarez.angels95`) adds editor support for the project's data languages and a
Build & Run pane. It is plain JavaScript with no npm build step; the source is `tools/vscode/angels95/`.

<img src="https://raw.githubusercontent.com/TribeWarez/Angels-95/master/tools/vscode/angels95/media/screenshots/ozone-highlighting.png" width="49%" alt="OZONE highlighting" />
<img src="https://raw.githubusercontent.com/TribeWarez/Angels-95/master/tools/vscode/angels95/media/screenshots/build-and-run.png" width="49%" alt="Build and Run pane" />

## Install

From a release (b161 and later): download `angels95-vscode-<version>.vsix` from the
[release page](https://github.com/TribeWarez/Angels-95/releases), then

```sh
code --install-extension angels95-vscode-2.1.2.vsix
```

or in VS Code: *Extensions* view > *...* menu > *Install from VSIX...*.

From a checkout (Windows), link the folder so edits apply after *Developer: Reload Window*:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools/vscode/install.ps1
```

The unified extension replaces the older `angels95-ozone` and `angels95-ozls` packages. `install.ps1` removes their
links; if you installed them from a `.vsix`, uninstall them by hand.

## What it covers

| Language | Files | Support |
|---|---|---|
| `ozone` | `.ozone` worlds | highlighting, Outline, hovers, diagnostics, snippets |
| `ozls` | `.ozls` LightningScript defs | highlighting, Outline, hovers, go-to-definition, diagnostics, CodeLens, snippets |
| `ozpawn` | pawn `.cfg` | highlighting, Outline, hovers, CodeLens, snippets |
| `ozmat` | `.ozmat` material graphs | highlighting, Outline, hovers, CodeLens, snippets |

The extension also adds floating **Build** (`build.cmd`) and **Start Game** actions and a dockable **Build & Run**
pane. Details and screenshots: `tools/vscode/angels95/README.md`.

## Packaging and release

| Tool | Use |
|---|---|
| `python3 tools/vscode/package_vsix.py` | Cross-platform packager. Writes `tools/vscode/dist/angels95-<ver>.vsix`. `--out DIR` and `--name-suffix=-vscode` change the target. |
| `tools/vscode/package-vsix.ps1` | Same package from PowerShell; `-Install` runs `code --install-extension`. |
| `node tools/vscode/test/smoke.js` | Headless smoke test (stubs the `vscode` module). |

CI runs the smoke test on every push. A `b*` tag also runs
`package_vsix.py --out release --name-suffix=-vscode`, so the `.vsix` is attached to the GitHub release next to the
binaries. To ship a new extension version, bump `version` in `tools/vscode/angels95/package.json`.
