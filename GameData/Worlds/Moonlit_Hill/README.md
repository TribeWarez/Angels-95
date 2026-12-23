# Moonlit_Hill - Moonlit Sanctuary (hub world; also a Deathmatch arena)

Night-time rebuild of the reference shot: violet cloud sky, pale full moon behind a stone-ringed hill,
dead tree + scarecrow on the plateau, pine ridge, wrought-iron fence on the approach.
The world is also authored as a **Deathmatch** arena (up to 12 players, 30 frags, 10-minute limit,
3 s respawn) with weapon pickups and collision cover.

Everything here is generated - edit `tools/gen_moonlit_hill.py` and re-run it, do not hand-edit:

    python3 tools/gen_moonlit_hill.py          # rewrites this folder
    python3 tools/preview_moonlit_hill.py      # software preview -> .docs/Moonlit_Hill_preview/
    worldcheck GameData/Worlds/Moonlit_Hill/World.ozone --asset-refs

Load it with `Angels95 --world Moonlit_Hill` (spawn #1 looks at the hill; spawn #2 is on the plateau).

## Textures (`oztex/`)
| File | Use |
|---|---|
| `tileset/01_grass_night_64.png` | terrain overlay (heightmap), slot 1 |
| `tileset/02_stone_wall_64.png`, `03_stone_cap_64.png`, `04_dirt_path_64.png` | slots 2-4 (plinth, coping, path) |
| `sky_moonlit_clouds.png` (1024x512) | `levelinfo` sky, cap + sides, default dome mapping (poles fade to a flat zenith colour so there is no seam) |
| `moon_disc.png`, `moon_glow.png` | RGBA, on two UNLIT/ALPHABLEND/NO_FOG slabs |
| `stone_rough`, `fir_needles_night`, `bark_dead`, `iron_black`, `wood_weathered`, `burlap`, `grass_blade` | embedded in the GLBs |
| `grass_tuft.png` | optional alpha-card decal (not used by the GLBs) |
| `heightmaps/hill_hm.png` | 129x129, 240x240 units, 24 units of relief |

## Meshes (`Models/`, Y-up GLB, textures embedded, authored in OZONE Z-up then swapped)
Props: `fir_small/mid/tall`, `dead_tree_big`, `scarecrow`, `iron_fence_4m`, `iron_fence_post`, `wood_fence_4m`,
`grass_tuft`, `windmill_far`.
Terrain pieces: `stone_wall_arc_6deg` (ring wedge, origin = ring centre), `stone_wall_straight_4m`,
`stone_wall_corner`, `terrain_rock_outcrop_a/b`, `terrain_cliff_face_8m`, `terrain_mound_6m`,
`terrain_path_straight_4m`, `hill_path_ramp` (world-space, place at 0 0 0).

## Layout
Spawn #1 -> `path_main` -> ramp foot -> main hill (moon wall ring, scarecrow, dead tree). Branches: `path_west` to Hill B
(7 standing stones), `path_grove` to the grove clearing (ring of firs), `path_loop` back to spawn, `path_east` to Hill C
(windmill). Paths are world-space draped strips (`path_*.glb`, placed at 0 0 0); trees keep clear of them.
Extra pieces: `standing_stone`, `lantern_post` (+ a light each), `fallen_log`.
Spawns/pickups: 14 spawn pads (11 in the hill / manor / labyrinth / graveyard / grove core, 3 at Moon Pool,
Temple of Dawn and Weeping Cloister) and 53 pickups (the original 43 consumables plus 10 DM weapon pickups:
`rifle_01`, `smg_01`, `shotgun_01`, `flux_carbine`, `etheral_waver`, `selenite_blade`, `automag`).

## Known limits
- `Mesh.Static` has no collision by default. Terrain collision is the heightmap's; buildings, temple
  platforms, columns and the labyrinth are CSG brushes. Major cover props get collision-only `flags=16`
  (`SURF_COLLISION_PROXY`) proxies from `add_prop_colliders()` in the generator; thin dressing, fences,
  statues, crystals, halos and ivy remain cosmetic/walk-through.
- Moon/sky/fog values are mirrored in `skyzone_moonlit_hill.ozls`; keep the two in step.
- `worldcheck`'s reachability flood-fill only sees CSG brushes, not the heightmap; verify pad/pickup
  reachability in-engine rather than trusting its 0-reachable INFO lines on this world.

## Manor and hedge labyrinth (north of the spawn meadow)
- Manor at (22, 64): walkable stone house (door on the south side, lit windows, slate roof with chimney, ivy patches), ornate wrought-iron fence with a gate gap, warm interior light.
- Labyrinth at (-20, 64): 9x9 hedge maze (36 brushes, entrance on the east side facing the house), stone plinth with a HealthVial and Ammo at the centre.
- Paths: `path_manor` branches off the east path to the manor gate; `path_garden` leads from the gate to the labyrinth entrance.
- New textures: house_stone_64, slate_roof_64, hedge_leaf_64, window_lit_32, ivy_leaf, wrought_pale. New meshes: iron_scroll_fence_4m, iron_scroll_post, house_roof, ivy_patch.
- Brush note: `add box x y z w h d` takes the VERTICAL size as the 5th number (w = x extent, h = up, d = y extent).

## Lighting grade, ambience and detail pass
- Lighting (de-bleached): moon directional 0.42 (118,146,236), cold fill 0.11, ambient (0.095, 0.105, 0.23), fog (0.055, 0.055, 0.15) @ 0.0038. Sky clouds darker, moon disc warm cream. Values are mirrored in `skyzone_moonlit_hill.ozls`.
- Graveyard (iron fenced, gate on the south side, crypt, 3 gravestone types, dead trees, crows) at (40, 92), reached by `path_grave` (branches off `path_east`).
- Props: well, benches, signposts, barrels, crates, hay bales, door lantern, bushes along paths, violet flower beds, glow-mushrooms, leaf litter, crows.
- Ambience: fireflies (green-gold, blue-white in the graveyard), ground mist patches, chimney smoke, flickering lamp lights, and a synthesised 64 s night loop (`Music/Main.mp3`: wind, drone pad, crickets, owl, bell) from `tools/gen_moonlit_ambience.py`.
- Generated with `tools/gen_moonlit_hill.py` (world, meshes, textures) and `tools/gen_moonlit_ambience.py` (audio).

## Menu / patcher key art
- `tools/render_moonlit_menu_art.py` renders the map with real textures, fog, lighting, fireflies and bloom (software renderer, no engine). Default camera is above the labyrinth looking at the manor, windmill and moon: `python3 tools/render_moonlit_menu_art.py --size 1920x1080 --exposure 1.3`.
- Output is used as `GameData/Tex/Title/Title_Moonlit.png` (title menu, cover-fit; falls back to the tiled `Title.png` when absent) and `AngelPatcher/assets/patcher_bg.jpg` (embedded in the patcher exe as RCDATA 2).
- To use a real in-engine screenshot instead, overwrite those two files (any 16:9 image) and rebuild the patcher.

## Per-area ambience (zone sound)
Generated by `ambience_zone_lines()` in `tools/gen_moonlit_hill.py` and written after the sky zone. The loops play
UNDER `Music/Main.mp3`; the smallest sound zone the player stands in wins, so the outdoor bed is replaced inside the
smaller areas. The Atmo WAVs are quiet (about -38 dBFS), hence volumes above 1. Assignments are a first pass - tune by ear.

| Zone | Area | Loop | Volume |
|---|---|---|---|
| `moonlit_amb_outdoor` | whole map | `Audio/Ambience/Music_Atmo_1.wav` | 1.6 |
| `moonlit_amb_graveyard` | graveyard (40, 92) | `Music_Atmo_2.wav` | 1.8 |
| `moonlit_amb_labyrinth` | hedge maze (-20, 64) | `Music_Atmo_3.wav` | 1.4 |
| `moonlit_amb_manor` | manor interior | `Music_Atmo_3.wav` | 1.0 |
| `moonlit_amb_dawn`, `_cloister` | Temple of Dawn, Weeping Cloister | `Music_Atmo_2.wav` | 1.7 |
| `moonlit_amb_pool`, `_obs`, `_wings` | Moon Pool, Observatory, Sanctum of Wings | `Music_Atmo_3.wav` | 1.5 |

The lines were also inserted into the shipped `World.ozone` directly (the generator was not re-run for this change).



## Moonlit Sanctuary hub (tools/gen_moonlit_sanctuary.py)
The world is now the hub from the continent map. **Run `python3 tools/gen_moonlit_sanctuary.py`**; it drives
`gen_moonlit_hill.py` (the base world: terrain, manor, labyrinth, graveyard, five temples) and adds the hub on top.
`gen_moonlit_hill.py` alone gives back the plain showcase map. The districts are levelled sites registered with the base
generator's own site / keep-out / path code, so forest, grass and dressing stay off them by themselves.

| Area | Centre (x, y) | What is there |
|---|---|---|
| Crystal Spire | 46, -16 (hill plateau) | tiered dais, 17 u glowing crystal, shards, two halo rings, floating crystals, the Herald's lectern |
| Valendor Market | -14, 25 | flagstone plaza, six awning stalls (merchants), crystal fountain, banners, lanterns |
| Forge | -45, 30 | open smithy: hearth with live coals + smoking chimney, anvil, quench trough, grindstone, weapon rack |
| Job Board | 6, 40 | roofed notice boards and a contract desk (jobs TBD) |
| Hall of Disciplines | -128, 26 | sand training ground: sparring ring, five dummies, four archery butts, racks, dais with five skill steles |
| Artisans' Row | -66, -96 | long workshop shed, five bays: alchemy, tailoring, carpentry, tannery, cooking |
| Lone Ring (single player) | -24, -98 | one arch per campaign world (14), coloured by Sefirah, centre obelisk |
| Bound Ring (co-op) | 36, -98 | the same 14 arches, twin obelisks |
| Moonrest Inn | 22, 50 | terrace tables, benches, lanterns in front of the manor |
| Storyteller's fire | -30, -52 | stone ring with embers and log benches in the grove clearing |
| Ley lines | spire -> all | glowing ribbons from the hill to every district and temple, crystal clusters along them |
| Floating islets | r 190-250, z 38-70 | seven '98 islands (two with waterfalls) round the island; sky zone grown to +-340 |

### Portal rings and unlocks
Each arch is a `portal` line with the hub kwargs (engine: OzoneParser / ZonePortal / Core.hpp `PortalUsable`):

    portal Sektor_02_MegacityGrid x0 y0 z0 x1 y1 z1 bidir requires=Sektor_02_MegacityGrid mode=sp label=Megacity_Grid spawn=start

* `requires=<world>`: sealed until that world is in the campaign's **reached** set. A mission world counts as reached
  when it is loaded with a campaign mission active; the first mission world is always reached. Campaign.sav keeps the
  set as `reached=a,b,c` (older saves are back-filled along the mission chain up to the active mission).
* `mode=sp` arches only work offline, `mode=coop` arches only in a network (co-op) session. A refused arch prints
  why ("...is sealed - reach it in the campaign first", "co-op ring - host or join a co-op session").
* `spawn=start`: arrive at the target world's own playerstart (the hub cannot know every world's layout).
* `bidir`: the engine drops a return portal at the arrival point, so every trip leads back to the arch.
The arch list is read from `GameData/Game/Angels95/Missions/Sefirah_*/` in campaign order, so new missions get arches
on the next run.

### NPC anchor spots
Environment only: no NPC is placed by the world. These spots are also written as `# npc-anchor` comments at the end of
World.ozone. The RPG defs already placed in this world were moved onto them: `hub_valendor` (market, radius 36),
`route_valendor` (market south edge), `npc_citadel_portal` (fountain), `npc_citadel_armorer` (forge). Five safe
`: hub` circles were added (`GameData/Global/Npc/Hubs/hub_sanctuary_*.ozls`): spire, portal rings, Hall of
Disciplines, Artisans' Row, Moonrest Inn. Shadowfen (Moon Pool) is unchanged.

| Anchor | x, y, z | Use |
|---|---|---|
| `herald` | 52.9, -11.8, 12.88 | quest giver at the Herald's lectern (spire) |
| `spire_keeper` | 40.0, -8.5, 13.05 | dialogue NPC on the spire plateau |
| `merchant_1` | -25.0, 29.5, 1.72 | merchant at market stall 1 |
| `merchant_2` | -18.0, 31.0, 1.72 | merchant at market stall 2 |
| `merchant_3` | -10.0, 31.0, 1.72 | merchant at market stall 3 |
| `merchant_4` | -3.0, 29.5, 1.72 | merchant at market stall 4 |
| `merchant_5` | -25.5, 21.0, 1.72 | merchant at market stall 5 |
| `merchant_6` | -2.5, 21.0, 1.72 | merchant at market stall 6 |
| `portal_master` | -11.0, 21.0, 1.72 | Portal Master beside the fountain (route arrival is the south edge) |
| `town_crier` | -16.0, 15.0, 1.72 | dialogue NPC at the market entrance |
| `route_arrival` | -14.0, 14.0, 1.72 | fast-travel arrival point |
| `blacksmith` | -43.4, 31.0, 1.53 | blacksmith at the anvil |
| `armorer` | -43.5, 26.0, 1.53 | armorer by the hearth |
| `job_clerk` | 6.0, 38.0, 1.16 | job clerk behind the contract desk (jobs TBD) |
| `weapon_trainer` | -116.5, 26.0, 6.12 | weapon trainer at the sparring ring gate |
| `archery_trainer` | -123.0, 33.0, 6.12 | archery trainer on the shooting line |
| `skill_master` | -140.0, 26.0, 6.12 | skill master on the dais (five discipline steles) |
| `sparring_partner` | -124.0, 24.0, 6.12 | sparring partner inside the ring |
| `alchemist` | -53.2, -102.0, 9.49 | alchemist at the alchemy bay |
| `tailor` | -59.6, -102.0, 9.53 | tailor at the tailoring bay |
| `carpenter` | -66.0, -102.0, 9.53 | carpenter at the carpentry bay |
| `tanner` | -72.4, -102.0, 9.53 | tanner at the tannery bay |
| `cook` | -78.8, -103.5, 9.53 | cook at the cooking bay |
| `ring_warden_sp` | -10.0, -98.0, 7.31 | Lone (single player) ring warden at the ring entrance |
| `ring_warden_coop` | 22.0, -98.0, 7.59 | Bound (co-op) ring warden at the ring entrance |
| `innkeeper` | 22.0, 56.5, 1.60 | innkeeper at the manor door (Moonrest Inn) |
| `inn_patron` | 14.5, 50.1, 1.51 | patron seated at the terrace (dialogue) |
| `bard` | 31.0, 52.0, 1.60 | bard by the terrace lantern |
| `storyteller` | -27.6, -49.6, 2.14 | storyteller at the grove fire |

### Assets and lighting
* Every GLB references shared texture files in `oztex/` (no embedded images); hub models use the Silent Pines '98 kit
  textures (`spz98_*`, written here once) and new `mhs98_*` textures. Models folder: 51 MB, 123 GLBs (was 54 MB before the hub; the standalone copies of batched props are not shipped).
* New model support: a material extra `"oz_glow": <scale>` makes the engine add the diffuse texture back as emission
  (crystals, rune strips, embers, ley lines stay lit at night and under the lightmap).
* Baked lightmap (moonlight): `Angels95 --world Moonlit_Hill --bake-lightmap 1.0 --shot-res 640x360` or AngelEd
  Tools > Build Lightmap. The generator keeps the `lightmap` line on re-runs; re-bake after geometry changes.
* The Deathmatch rules, spawn pads and weapon pickups are unchanged (the centre pickup moved off the spire dais).
