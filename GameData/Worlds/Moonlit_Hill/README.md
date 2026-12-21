# Moonlit_Hill (showcase world)

Night-time rebuild of the reference shot: violet cloud sky, pale full moon behind a stone-ringed hill,
dead tree + scarecrow on the plateau, pine ridge, wrought-iron fence on the approach.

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
Extra pieces: `standing_stone`, `lantern_post` (+ a light each), `fallen_log`. 6 spawns, 9 pickups.

## Known limits
- `Mesh.Static` has no collision: walls, fences and trees are cosmetic. Terrain collision is the heightmap's.
- Moon/sky/fog values are mirrored in `skyzone_moonlit_hill.ozls`; keep the two in step.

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
