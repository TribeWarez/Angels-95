### Downloads
**Recommended — single self-contained installer (Windows):**
- `Angels95-Setup-<tag>.exe` - installs the client, the AngelEd editor and
  the servers with the packaged game data. Download this one file, run it,
  and play; no loose `GameData/` checkout is required.

**Self-contained Linux bundle:**
- `System-<tag>-linux-x86_64.tar.gz` - the client, the servers and the
  packaged game data (`System/Data`). Extract and run `System/run.sh`;
  no loose `GameData/` checkout is required.

**Launcher / Patcher (also bundled in the installer and both bundles as `System/Angels95Patcher[.exe]`):**
- `Angels95Patcher-<tag>-windows-x86_64.exe` - slim MMO-style launcher/updater;
  checks for updates, shows patch notes and AetherNet forum news, installs and
  launches the game. `--cli --check|--update|--play` for terminal/script use.
- `Angels95Patcher-<tag>-linux-x86_64` - console launcher/updater for the Linux bundle.

**VS Code extension:**
- `angels95-vscode-<version>.vsix` - OZONE / OZLS / pawn `.cfg` / OZMAT language support plus Build & Run actions.
  Install with `code --install-extension angels95-vscode-<version>.vsix` (see `tools/vscode/README.md`).

**Runs directly (binary only; AngelServ additionally needs a game-data checkout to serve):**
- `AngelServ-<tag>-<platform>` - dedicated game server (self-contained; point `--dir` at a `GameData/` with `Worlds/<Name>/World.ozone`)
- `AngelMaster-<tag>-<platform>` - master/listing server
- `OzPack-<tag>-<platform>` - asset packer CLI

**Requires the full `System-<tag>.zip`** (raylib/GLFW DLLs, the packaged
assets in `System/Data`, INI templates, run scripts,
`angels95-serv.service`). The client loads everything from the packages,
so the zip needs no loose GameData tree:
- `Angels95-<tag>-windows-x86_64.exe` - game client
- `AngelEd-<tag>-windows-x86_64.exe` - editor (Windows only; Win32 native panels)

Platform notes:
- Linux binaries are dynamically linked against the distro's glibc; run on a modern x86_64 Linux.
- `AngelEd` is Windows-only (Win32 API); there is no Linux build.
- `AngelServ` reads loose world files, so it needs a game-data checkout
  (`--dir <GameData>` containing `Worlds/<Name>/World.ozone`); the zip's
  packaged data serves the client and the editor's asset browser.
- For VPS deployment the bundle carries `System/angels95-serv.service`,
  `System/angels95-master.service` and `System/deploy-remote.sh`; a
  `b*` tag also deploys both daemons over SSH to the configured host
  (see `Wiki/Building.md` -> "Automatic server deployment"). Config lives in
  `System/OzServer.ini` (`--bind 0.0.0.0` to accept remote clients).
