# Moonlit_Hill_DM (deathmatch)

The deathmatch cut of Moonlit Hill. `Moonlit_Hill` itself is now the campaign sanctuary (tools/gen_moonlit_sanctuary.py).
This world keeps the plain night hill: the violet sky and moon, the stone-ringed plateau with the scarecrow and dead
tree, the manor, the hedge labyrinth, the graveyard, the standing stones and the windmill. It drops the five temple
districts and the hub.

Everything is generated. Re-run the script instead of editing the files:

    python3 tools/gen_moonlit_hill_dm.py [repo_root]           # rewrites this folder (drives tools/gen_moonlit_hill.py)
    Angels95 --world Moonlit_Hill_DM --bake-lightmap 1.0      # re-bake after a geometry change; the line survives re-runs

Load it with `Angels95 --world Moonlit_Hill_DM`.

## Rules
`levelinfo`: deathmatch, 12 players, 3 s respawn, 10-minute limit, 30 frags. The world has no NPCs, because the RPG hub
defs are bound to `Moonlit_Hill`. It also has no portals and no quest anchors.

## Arena
- **Size:** 186 x 192 units (x -84..102, y -80..112). The showcase map was 400 x 400 with the temples.
- **Boundary:** a dry-stone field wall (200 pieces) that follows the ground, with an invisible collision fence over it
  (`flags=16`, ground +7). Trees, rocks and grass are cleared off the wall line. The forest beyond is backdrop.
- **Southern forest:** thinned (the grove ring and the path avenues stay). Every fir inside the arena has a collision trunk,
  so trees give real cover.
- **Cover:** five L-shaped ruined walls with collision in the open meadows, off the paths and away from the pads.

## Spawns and pickups
- **Spawns:** 16 pads, at least 16 units apart, each facing open ground: spawn meadow, hill, stone circle, grove,
  windmill, manor (four), maze, graveyard, and the copses east (88, 6), south-east (60, -60), south-west (-70, -36),
  west (-50, 40) and north (8, 100).

| Pickup | Where | Why |
|---|---|---|
| `rifle_01` | hill plateau (50, -21) | long sightlines, but you stand on the skyline |
| `shotgun_01` | graveyard (40, 94.5) | gravestones and crypt: close range |
| `smg_01` | grove clearing (-29.5, -48) | ring of firs |
| `automag` | manor interior | rooms and doors |
| `flux_carbine` | windmill, Hill C (76, 52) | |
| `etheral_waver` | stone circle, Hill B (-59, -11) | |
| `selenite_blade` | spawn-meadow junction (-24, 4) | |
| `Powerup` (60 s) | labyrinth centre | one way in and out |

Health, mana and ammo: the original 13, plus 8 at the copses.

## Look
- **Textures and models:** the same textures and models as Moonlit_Hill, written into this folder (`Models/`, `oztex/`),
  so the world packs on its own. Unused models are pruned after batching.
- **Sky:** sky zone `moonlit_hill_dm_sky`, mirrored in `skyzone_moonlit_hill_dm.ozls` (same moon, fog and ambient as
  Moonlit_Hill).
- **Lightmap:** baked ground lightmap `oztex/lightmap.png` (1.0 u/texel, 400 x 400).
- **Ambience** (zone sound, under `Music/Main.mp3`, copied from Moonlit_Hill): outdoor bed (Atmo 1, 1.6), graveyard (Atmo 2,
  1.8), labyrinth (Atmo 3, 1.4), manor (Atmo 3, 1.0), stone circle (Atmo 2, 1.5).

## Checks
- **worldcheck:** 0 errors, 0 warnings, all asset references resolve, about 86 brush draw calls and 70 mesh batches,
  17 of 24 lights. Its reachability flood fill does not see the heightmap, so its "unreachable" lines do not apply here
  (the same as on Moonlit_Hill).
- **Rendered:** in-engine `--shot` renders on Linux.
- **Not done:** played by hand, built on Windows, packed.
