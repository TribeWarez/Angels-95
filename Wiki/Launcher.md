# Launcher (Angels95 Patcher)

<img src="../GameData/Screenshots/Launcher_b161.png" width="100%" alt="Angels95 launcher (b161): patch notes over the Silent Pines slide" />

The launcher is `System/Angels95Patcher.exe` (Windows, GUI) and `System/Angels95Patcher` (Linux, console). It
lives in its own repository, [TribeWarez/angels95-patcher](https://github.com/TribeWarez/angels95-patcher), and is
checked out here as the `AngelPatcher/` git submodule. CI builds it from the commit the submodule records.

## What it does

1. **Checks for updates.** It reads the optional website manifest
   (`https://angels95.tribewarez.com/patcher/manifest.json`) first, then the GitHub Releases API
   (`repos/TribeWarez/Angels-95/releases`). The newest release wins; the installed version is `System/BUILD_VERSION`.
2. **Shows patch notes.** The *Patch Notes* tab lists the last releases on the left and renders the selected release
   body (Markdown) on the right. The release body is composed by CI from `releases/<tag>.md` plus
   `.github/release-downloads.md`, so **what you write in `releases/<tag>.md` is what players read in the launcher.**
3. **Shows news.** The *News* tab reads AetherNet forum threads (`https://angels95.tribewarez.com/api/threads`).
4. **Installs and patches.** It downloads the full bundle for the platform, checks the SHA-256 and unpacks it in
   place. `System/*.ini` files and saves are kept.
5. **Plays.** *Play* starts `System/Angels95.exe`.

## Background slideshow (b161)

<img src="../GameData/Screenshots/Launcher_b161_slideshow.jpg" width="100%" alt="The three launcher slides: Silent Pines, Northwind Refinery, Moonlit Hill" />

The window background cycles through three map previews, compiled into the exe so the launcher looks right on a fresh
machine with no `GameData/` yet:

| RCDATA id | File | Shows |
|---|---|---|
| 3 | `AngelPatcher/assets/slide_silent_pines.jpg` | Silent Pines (`Sektor_01_SilentPines_1.png`) |
| 4 | `AngelPatcher/assets/slide_northwind.jpg` | Northwind Refinery (`Northwind_Refinery_Night.png`) |
| 5 | `AngelPatcher/assets/slide_moonlit_hill.jpg` | Moonlit Hill campaign hub (`Moonlit_Hill_1.png`) |
| 2 | `AngelPatcher/assets/patcher_bg.jpg` | Old single key art; used only if no slide loads |

- **Timing:** each slide holds for 8 s, then crossfades into the next over 1.5 s (smoothstep). The state is a pure
  function of the clock (`slideState()` in `src/ui_win32.cpp`), so the desktop and every panel agree within a frame.
- **Cost:** the window repaints only on a slide change and, during a fade, on a 33 ms timer (id 2) that is killed when
  the fade ends or the window is minimised. Fades use bilinear filtering; still frames use bicubic.
- **Panels:** the release list, the notes and the settings dialog are darkened windows onto the same cover-fit
  picture (`drawArtPanel`), so they follow the slideshow.
- **Changing the slides:** replace the JPGs (1280x720, quality ~86), keep the ids in `src/patcher.rc`, and update the
  names in `initTextures()`. The Makefile rebuilds the resource object when any `assets/slide_*.jpg` changes.

## Command line

| Flag | Meaning |
|---|---|
| `--gui` / `--cli` | Force the window or the console mode (Linux is always console). |
| `--check`, `--update`, `--play` | Console actions: report, update, then optionally start the game. |
| `--json` | Machine-readable output for `--check`. |
| `--dir <path>` | Install folder. Without it: the path saved in Settings, else the folder that holds `System/` next to or above the exe, else the installer's registry entry. |
| `--manifest <url>`, `--github-api <url>`, `--forum-api <url>` | Override the feeds (testing, mirrors). |
| `--no-auto-update` | Do not start an update by itself. |
| `--version`, `--help` | |

## Building

```sh
make -C AngelPatcher                       # Linux console build
make -C AngelPatcher OS=Windows_NT \
     CXX=x86_64-w64-mingw32-g++-posix CC=x86_64-w64-mingw32-gcc-posix \
     WINDRES=x86_64-w64-mingw32-windres    # Windows GUI build from Linux
```

`build-patcher.cmd` does the Windows build natively. `WINDRES` defaults to `windres`.

## Releasing a launcher change

The parent repository only records a submodule **commit id**. Push order for a release that changes the launcher:

1. push the commit in `AngelPatcher/` to `TribeWarez/angels95-patcher`,
2. push `master` of this repository (it carries the new gitlink),
3. push the `b*` tag.

If step 1 is skipped, the tag build fails at checkout because the recorded commit does not exist on GitHub.
