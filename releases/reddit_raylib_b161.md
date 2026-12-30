# Angels95 b161 — a PS1-style multiplayer RPG/FPS on raylib 5.5: 1600×1000 Silent Pines, Moonlit Hill, baked lightmaps, NPC merchants, new HUD and player models

![Angels95 b161 screenshot collage — Silent Pines, Moonlit Hill, Valendor Market, baked lightmaps, new HUD, player models and the Angels95 Patcher](https://raw.githubusercontent.com/TribeWarez/Angels-95/master/releases/reddit_raylib_b161_collage.jpg)

*Screenshot collage: Silent Pines, Moonlit Hill, Valendor Market, baked lightmaps, the new HUD, the six player models and the Angels95 Patcher.*

I'm the developer of **Angels95**, an open-source (MIT) PS1-style multiplayer RPG/FPS built on **raylib 5.5** in C++20. It began as a fork of OmegaTech and now has a custom **OZONE** world format, a **LightningScript** `.ozls` definition layer, a Win32 + raylib level editor (**AngelEd**), and a standalone **AngelServ** server that doesn't link raylib at all.

The latest release is **b161**, a "Christmas special" update. Here's what's in it, with the engine-side details I think this sub will appreciate.

## Angels95 Patcher

![Angels95 Patcher b161 — Win95-style launcher with patch notes over the Silent Pines slide](https://raw.githubusercontent.com/TribeWarez/Angels-95/master/GameData/Screenshots/Launcher_b161.png)

The installer and both bundles now ship **Angels95Patcher**, a slim native Win32 launcher from its own repo. It checks the website manifest first and falls back to the GitHub Releases API, then shows patch notes and **AetherNet** forum threads. Updating downloads the full bundle, checks SHA-256, extracts through miniz (or system `tar` on Linux), overlays transactionally while preserving `System/*.ini`, `GameData/Saves/` and `System/Data/imported_*`, and rolls back on failure. It handles fresh installs, a configurable install path, self-update, and a `--cli --check|--update|--play` mode.

The background is a crossfading slideshow of Silent Pines, Northwind Refinery and Moonlit Hill, compiled into the exe as RCDATA so the launcher still looks right before `GameData/` exists.

## Silent Pines and large-scale maps

The original pine-gorge mission is now the centre of a **1600 × 1000** regional zone (x −1000..600, y −500..500): a 321 × 201 heightmap at 5-unit cells, the Ranger Outpost, the Scar, Greyhorn Cave, Choir Hall and Pandora Grove. The art pass batches roughly 3,300 pines, 450 rocks and 145 crystal clusters into cell-based GLB meshes and uses **172 LOD cells** with `lod=` / `loddist=` swaps. Combined with `maxdist=` and skipping point/spot lights whose pool ends more than 160 units past the camera, a wide-view software benchmark dropped from **615 ms to 304 ms per frame**. The **M** key opens a painted region map (warped through 16 landmark points) and then the continent map.

## Moonlit Hill

Moonlit Hill is now two worlds. **Moonlit_Hill_DM** is a walled **186 × 192** deathmatch arena around the hill, manor, hedge labyrinth, graveyard, stone circle and windmill: 16 spawn pads, seven weapons placed by area, the Powerup in the maze centre, solid tree trunks, ruined-wall cover, 12 players / 30 frags / 10 minutes and a baked moon lightmap. **Moonlit_Hill** itself is the **Moonlit Sanctuary** campaign hub: crystal spire, Valendor Market, forge, job board, Hall of Disciplines, Artisans' Row, Moonrest Inn, floating islets, ley lines and two rings of 14 portal arches (single-player and co-op) that unlock as you reach campaign worlds.

## Baked lightmaps

![Silent Pines without and with its baked ground lightmap](https://raw.githubusercontent.com/TribeWarez/Angels-95/master/GameData/Screenshots/Showcase_Lightmap_SilentPines.png)

The engine still has no shadow maps. Instead, b161 adds **one baked top-down lightmap** over the ground plane, late-90s style. Channels: **R** soft sun/moon visibility, **G** sky-visibility ambient occlusion, **B** reserved, **A** ground height. Ground height packs into alpha so the shader fades the lightmap out 2–9 units above the ground and a tree crown is not darkened by its own trunk shadow. The heightfield and every world triangle occlude; alpha-cut foliage cards are partly transparent, which gives forests dappled shade instead of black squares.

Bake with `Angels95 --world Sektor_01_SilentPines --bake-lightmap 1.5` or **AngelEd → Tools → Build Lightmap**. The baker (`Source/World/LightmapBaker.hpp`) is header-only and raylib-free, so the client, editor and `test_lightmap` share the same code. Silent Pines, Northwind Refinery, Moonlit Hill DM and Moonlit Sanctuary ship with one.

## Scriptable NPCs, quests, buying and selling

NPCs, dialogue, quests, loot, gathering, flight/portal routes and merchants are all `.ozls` data under `GameData/Global/Npc/` — add a file and it is picked up without a rebuild. The entity types are `: character`, `: dialogue`, `: quest`, `: catalog`, `: loot`, `: gather`, `: route` and `: hub` (safe circles where monsters will not attack or enter).

A merchant catalog is just stats:

```
entity "catalog_quartermaster" : catalog {
    title = "Quartermaster's Stores"
    stats {
        sell_rate = 0.25
        item1 = "HealthVial price=120"
        item3 = "Ammo price=80 stock=20 restock=240"
        item4 = "Powerup price=900 stock=2 restock=600 level=3"
    }
}
```

Dialogue nodes have choices, conditions and actions: `quest:ID=available|active|ready|done|not_started`, `level>=N`, `class=X`, `faction=X`, `rep:F>=N`, `money>=N`, `item:Name>=N`, with actions like `accept:`, `turnin:`, `shop:`, `travel:`, `teleport:`, `event:`, `join:` and `rep:`. Merchants have stock, restock timers, level gates and buyback; items carry `sell_price`, and `quest_item = 1` items cannot be sold. In co-op **AngelServ** is authoritative: the client sends `NPC_REQUEST` and mirrors `NPC_REPLY`, with one ledger per player in `GameData/Saves/Ledgers.sav`. Offline, quests save to `Quests.sav`. Press **E** to talk and **J** for the quest log; markers (`!`, `?`, `$`, `>`) show on the minimap and world map.

## New HUD and UI

![Two clients on one AngelServ in Northwind Refinery, showing the new HUD and another player's model](https://raw.githubusercontent.com/TribeWarez/Angels-95/master/GameData/Screenshots/Showcase_HUD_Multiplayer.png)

The new data-defined HUD adds winged HP/MP/PE/XP bars, a heading-up minimap with a zone plate, the hotbar and quick backpack, and a weapon panel. **M** opens the world map, vials and crystals can be dragged onto the hotbar, and the inventory supports drag-to-merge, swap and drop. The quest log is on **J**.

## New player models

![The Character page showing all six playable models](https://raw.githubusercontent.com/TribeWarez/Angels-95/master/GameData/Screenshots/Showcase_PlayerModels.png)

Six playable models now: **Plague Arcanist, Killer, Seraph, Dissociate, Reincarnate and Sentinel**. The four new angels have painted textures, leg armour swaps in robe-less legs, and all characters are scaled by body height. Gear levels 1–4 are worn on the model (with set bonuses and belts that add backpack slots) and synced in multiplayer.

## Also in b161

- **Northwind Refinery '98 pass:** same layout and collision, rebuilt with textured GLB props, glowing yard signs, icicles, drifts and a baked moon lightmap; estimated draw calls fall from about 1,710 to about 68, with a 15-minute time limit and three new weapons.
- **GLB and material support:** alpha cut-out, double-sided materials, self-lit `oz_glow` materials and shared textures.
- **Data-driven defs:** `.ozls` files can now use `extends` and `abstract`.
- **Fixes:** co-op joiners take the server's spawn pad and the server stops dropping its first position updates; packaged installs resolve a world's own package first; `TF.sav` restores the hotbar and gear; heightmap sampling is centred; the Killer model has its real texture.
- **VS Code extension 2.1.2** ships as a `.vsix` with OZONE, `.ozls`, `.cfg` and `.ozmat` highlighting, diagnostics, Outline and Build & Run actions.

## Links

- **Repo (MIT):** https://github.com/TribeWarez/Angels-95
- **Download b161:** https://github.com/TribeWarez/Angels-95/releases/tag/b161 — Windows `Angels95-Setup-b161.exe` or `System-b161.zip`, Linux `System-b161-linux-x86_64.tar.gz`, standalone `Angels95Patcher-b161-*` assets, and the VS Code extension.
- **Forum / AETHERNET:** https://angels95.tribewarez.com — bug reports, maps and feedback; the same host serves the master server list for the in-game Internet browser.
- **Docs:** `Wiki/` and `AGENTS.md` in the repo.

Client and server must both be b161 for co-op. If you try it, I'd especially like feedback on the renderer/perf path and the data-driven NPC layer — happy to answer questions about how any of it is wired into raylib.
