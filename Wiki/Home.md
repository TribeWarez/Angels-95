# Angels95 — AngelTech Engine

![Angels95 Title Splash](../GameData/Tex/Title/splash.png)

Angels95 is a **multiplayer game world** built on **AngelTech**, the engine that began life as the OmegaTech Engine — a persistent, server-authoritative realm where players explore partitioned worlds, collect power-ups, level up, and fight NPCs alongside other connected players.

Built on [raylib](https://www.raylib.com/) 5.5 with PS1-inspired retro aesthetics and a custom OZONE world format. Current release: **b161** (Christmas special, 24 Dec 2026).

The player is an **AngelPlayer** built from behaviour modules (GameUi bridge, InventoryBehaviour, WeaponBehaviour, PlayerController); the **SlotBar** object-bar HUD renders a data-driven atlas with click-to-select. **ZoneManager** owns zone volumes, portals and environment overrides; **SoundManager** is the single facade for every sound/music call; the menu's Internet browser talks to the official HTTPS master; and `--shot` captures deterministic in-engine screenshots.

## b161 — Christmas special

New in b161: the reworked [Northwind Refinery and the new Moonlit Hill DM](Deathmatch-Maps), the Moonlit Sanctuary
hub, [baked lightmaps](Lightmaps) for static shadows, the new HUD and player models, the [launcher](Launcher) with its
map slideshow, and the [VS Code extension](VSCode-Extension) as a release download.

<img src="../GameData/Screenshots/Launcher_b161.png" width="100%" alt="Angels95 launcher (b161)" />

<img src="../GameData/Screenshots/Northwind_Refinery_Night.png" width="49%" alt="Northwind Refinery '98 at night" />
<img src="../GameData/Screenshots/Moonlit_Hill_DM_1.png" width="49%" alt="Moonlit Hill DM" />
<img src="../GameData/Screenshots/Showcase_HUD_Multiplayer.png" width="49%" alt="New HUD in multiplayer" />
<img src="../GameData/Screenshots/Showcase_PlayerModels.png" width="49%" alt="New player models" />
<img src="../GameData/Screenshots/Moonlit_Hill_1.png" width="49%" alt="Moonlit Sanctuary hub" />
<img src="../GameData/Screenshots/Showcase_Lightmap_SilentPines.png" width="49%" alt="Silent Pines with its baked lightmap" />

Full notes: [`releases/b161.md`](https://github.com/TribeWarez/Angels-95/blob/master/releases/b161.md).

## Showcase

In-engine `--shot` renders: the six showcase worlds, then the campaign arc
(eleven of its worlds were rebuilt in b111 - two frames each, at the spawn
and at the landmark the level is built around).

<img src="../GameData/Screenshots/CitadelRuins_1.png" width="22%" alt="Citadel Ruins 1" />
<img src="../GameData/Screenshots/CitadelRuins_2.png" width="22%" alt="Citadel Ruins 2" />
<img src="../GameData/Screenshots/CitadelRuins_3.png" width="22%" alt="Citadel Ruins 3" />
<img src="../GameData/Screenshots/Dessert_Dreams_1.png" width="22%" alt="Dessert Dreams 1" />
<img src="../GameData/Screenshots/Dessert_Dreams_2.png" width="22%" alt="Dessert Dreams 2" />
<img src="../GameData/Screenshots/Dessert_Dreams_3.png" width="22%" alt="Dessert Dreams 3" />
<img src="../GameData/Screenshots/Dust_Ravine_1.png" width="22%" alt="Dust Ravine 1" />
<img src="../GameData/Screenshots/Dust_Ravine_2.png" width="22%" alt="Dust Ravine 2" />
<img src="../GameData/Screenshots/Dust_Ravine_3.png" width="22%" alt="Dust Ravine 3" />
<img src="../GameData/Screenshots/EngineTest_1.png" width="22%" alt="Engine Test 1" />
<img src="../GameData/Screenshots/EngineTest_2.png" width="22%" alt="Engine Test 2" />
<img src="../GameData/Screenshots/EngineTest_3.png" width="22%" alt="Engine Test 3" />
<img src="../GameData/Screenshots/Sektor_01_SilentPines_1.png" width="22%" alt="SilentPines — arrival ledge over the gorge" />
<img src="../GameData/Screenshots/Sektor_01_SilentPines_2.png" width="22%" alt="SilentPines — waterfall and plunge pool" />
<img src="../GameData/Screenshots/Sektor_01_SilentPines_3.png" width="22%" alt="SilentPines — shrine terrace and pines" />
<img src="../GameData/Screenshots/KryoArchipel_Severny_1.png" width="22%" alt="Dusk Falls — upper terrace" />
<img src="../GameData/Screenshots/KryoArchipel_Severny_2.png" width="22%" alt="Dusk Falls — cascade and aqueduct" />
<img src="../GameData/Screenshots/KryoArchipel_Severny_3.png" width="22%" alt="Dusk Falls — basin and stepping stones" />

<img src="../GameData/Screenshots/Sektor_02_MegacityGrid_1.png" width="22%" alt="Campaign - Megacity Grid 1" />
<img src="../GameData/Screenshots/Sektor_02_MegacityGrid_2.png" width="22%" alt="Campaign - Megacity Grid 2" />
<img src="../GameData/Screenshots/Sektor_03_AegisBaseAlpha_1.png" width="22%" alt="Campaign - Aegis Base Alpha 1" />
<img src="../GameData/Screenshots/Sektor_03_AegisBaseAlpha_2.png" width="22%" alt="Campaign - Aegis Base Alpha 2" />
<img src="../GameData/Screenshots/AlShaddai_Metropolis_1.png" width="22%" alt="Campaign - AlShaddai 1" />
<img src="../GameData/Screenshots/AlShaddai_Metropolis_2.png" width="22%" alt="Campaign - AlShaddai 2" />
<img src="../GameData/Screenshots/Chasm_ForgottenMemories_1.png" width="22%" alt="Campaign - Chasm 1" />
<img src="../GameData/Screenshots/Chasm_ForgottenMemories_2.png" width="22%" alt="Campaign - Chasm 2" />
<img src="../GameData/Screenshots/Refinery_Complex_02B_1.png" width="22%" alt="Campaign - Refinery 1" />
<img src="../GameData/Screenshots/Refinery_Complex_02B_2.png" width="22%" alt="Campaign - Refinery 2" />
<img src="../GameData/Screenshots/Digital_Purgatory_1.png" width="22%" alt="Campaign - Digital Purgatory 1" />
<img src="../GameData/Screenshots/Digital_Purgatory_2.png" width="22%" alt="Campaign - Digital Purgatory 2" />
<img src="../GameData/Screenshots/Phantom_Hubs_1.png" width="22%" alt="Campaign - Phantom Hubs 1" />
<img src="../GameData/Screenshots/Phantom_Hubs_2.png" width="22%" alt="Campaign - Phantom Hubs 2" />
<img src="../GameData/Screenshots/SoulEater_Vaults_1.png" width="22%" alt="Campaign - Soul Vaults 1" />
<img src="../GameData/Screenshots/SoulEater_Vaults_2.png" width="22%" alt="Campaign - Soul Vaults 2" />
<img src="../GameData/Screenshots/Citadel_AstralMind_1.png" width="22%" alt="Campaign - Astral Mind 1" />
<img src="../GameData/Screenshots/Citadel_AstralMind_2.png" width="22%" alt="Campaign - Astral Mind 2" />
<img src="../GameData/Screenshots/Esoteric_Altar_Chambers_1.png" width="22%" alt="Campaign - Altar Chambers 1" />
<img src="../GameData/Screenshots/Esoteric_Altar_Chambers_2.png" width="22%" alt="Campaign - Altar Chambers 2" />
<img src="../GameData/Screenshots/NearDeath_Threshold_1.png" width="22%" alt="Campaign - Threshold 1" />
<img src="../GameData/Screenshots/NearDeath_Threshold_2.png" width="22%" alt="Campaign - Threshold 2" />

## Contents

| Page | Description |
|---|---|
| [Core Game](Core-Game) | Gameplay mechanics, controls, HUD, inventory, save system |
| [Engine Overview](Engine-Overview) | Architecture, source tree, key classes, package system |
| [Engine & Game Limits](Constraints) | Hard limits: movement, collision, lights, network, authoring |
| [Editor Usage](Editor-Usage) | AngelEd panels, toolbar, CSG, workflow, known gaps |
| [LightningScript](LightningScript) | Scripting language reference, opcodes, entity definitions |
| [World Format (OZONE)](World-Format-OZONE) | OZONE syntax and world directory layout |
| [World Design Pass](World-Design-Pass) | Campaign-map design standard, per-level intent and the authoring traps |
| [Building](Building) | Build instructions, prerequisites, test targets, CI |
| [Launcher](Launcher) | Angels95 Patcher: updates, patch notes, map slideshow, CLI, release order |
| [VS Code extension](VSCode-Extension) | OZONE / OZLS / pawn / OZMAT support, install from the release `.vsix` |
| [Engine Roadmap](Engine-Roadmap) | Gap analysis and prioritized roadmap by tier |
| [Master Server](Master-Server) | Master server protocol, HTTPS uplink, client browser |
| [Aethelgard Ruins changes](Aethelgard-Ruins-Changes) | What the mission-world pass changed, line by line |
| [Deathmatch maps](Deathmatch-Maps) | Northwind Refinery '98 and Moonlit Hill DM (b161) |
| [Baked lightmaps](Lightmaps) | Static sun/moon shadows: bake, file format, worlds that have one |
| [Outdoor maps](Outdoor-Maps-Changes) | SilentPines / Dusk Falls: terrain, water, sky seams, and the UV traps behind them |

## Related repositories

- [**Angels-95**](https://github.com/TribeWarez/Angels-95) — this repository: the game client, the
  AngelTech engine, the AngelEd editor, the dedicated server and the master server.
- [**angels95-master-server**](https://github.com/TribeWarez/angels95-master-server) — the hosted master
  server (heartbeat intake and the public server list). The in-repo `AngelMaster` implements the same
  protocol; this is the deployed service.
- [**OmegaTech**](https://github.com/paganswrath/OmegaTech) and
  [**OTEditor**](https://github.com/paganswrath/OTEditor) — the original engine and editor that Angels95
  was built on top of. If you want to know where this codebase came from, start there.
