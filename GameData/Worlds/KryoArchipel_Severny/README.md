# KryoArchipel_Severny (Hydrosis Prime / Sefirah 2 - Dusk Falls)

Dusk-lit snow highland around the hand-authored **Dusk Falls** cascade terraces. The original map is kept
coordinate-for-coordinate: three snow terraces stepping **16 -> 8 -> 0**, two cascades, the ruined aqueduct
over the upper fall, the three pools (upper / middle / lower basin), stepping stones, the lookout platform and
the campaign portal to `Refinery_Complex_02B` (the `Objective_CollectRelics` mission contract is unchanged).

A regional snow/ice zone **1600 x 1000 units** (x -1000..600, y -500..500) is generated around it by
`tools/gen_kryoarchipel_zone.py` and lives between the `# >>> GENERATED zone blockout` /
`# <<< GENERATED zone blockout` markers at the end of `World.ozone`.

    python3 tools/gen_kryoarchipel_zone.py             # rewrites the generated block, oztex/, Models/ and worldmap
    python3 tools/gen_kryoarchipel_zone.py --remove    # strips the block and restores the closed Dusk Falls map
    worldcheck GameData/Worlds/KryoArchipel_Severny/World.ozone --perf --asset-refs
    Angels95 --world KryoArchipel_Severny --bake-lightmap 2.0     # re-bake oztex/lightmap.png + the `lightmap` line

The generator loads `tools/gen_silentpines.py` (which loads `tools/gen_moonlit_hill.py`) plus the shared
Silent Pines `'98` kits (`spz_models.py`, `spz_art98.py`, `spz_sites98.py`) as libraries, so both snow zones
share one asset pipeline. Needs Python 3 with `numpy` and `Pillow`. Re-running is safe: it strips only its own
block, keeps the `lightmap` line outside the block, and the two hand-line edits below are idempotent.

**AngelEd re-export drops the `#` markers.** After a re-export, delete the generated lines by hand (everything
referencing `Models/krz_`, `oztex/krz_`, `oztex/heightmaps/krz_zone_hm.png`, the `krz_amb_*` sound zones and the
generated `heightmap`/`particles` lines) before re-running. `--remove` restores the hand map only while the
markers are still present.

## Hand-authored edits the generator makes (idempotent, undone by `--remove`)
- **East end ridge** (`add box 91 0 5 2 12 118 0`) is split at y 20..36 into two segments so the lower-terrace
  east gate opens through it (`add box 91 -19.5 5 2 12 79 0` + `add box 91 47.5 5 2 12 23 0`).
- **`duskfalls_sky`** is grown from the 190 x 120 Dusk Falls box to the whole zone:
  `zone sky -1000 -500 -40 600 500 200 1 name=duskfalls_sky ...` (still uses `skyzone_duskfalls.ozls` and the
  dusk fog/ambient/skybox). The old box `zone sky -93 -59 -6 93 59 50` is restored by `--remove`.
- Inside the Dusk Falls footprint the heightmap is sunk to **z -3** so terrain never rises through the brush
  terraces; the hand terraces, walls, pools, cascades, portal, pickups, NPCs, lights and path nodes are untouched.
- **Dusk Falls water FX** (`edit_hand_lines()` keeps these rewrites across generator runs): the shared
  `Global/EFX/water_pool.png`, `foam.png` and `waterfall_streaks.png` textures are replaced by the world's own
  seamless `oztex/krz_water_256.png`, `krz_foam_256.png` and `krz_waterfall_256.png` (`tex_water()`,
  `tex_foam()`, `tex_waterfall()` in `tools/gen_kryoarchipel_zone.py`; all periodic, so they tile and pan with
  no visible seam). Pools + spillway use `krz_water_256.png` at `texScale 0.5` (4x4 tiles per face, scrolling
  via `panU/panV`), cascade sheets use `krz_waterfall_256.png` (`0.5 x 0.25`), and the cascade-foot impact foam
  uses `krz_foam_256.png` (`0.4 x 0.2`, `surfAlpha=0.7`). The two churn-wall `waterfall_streaks` boxes, the two
  wall-hugging pool-edge foam strips and the four cascade `ParticleEmitter mist` emitters were **removed** --
  their white speckles / 1.8-unit puffs read as floating dust. Foam boxes keep `SURF_TRANSLUCENT`
  (`flags=788608`).
- The **9 hand-authored brick pool rim boxes** (the `eg_mainstone_02` boxes around the upper/middle/lower pools)
  get `flags=16` appended so they stay as the pools' collision edges but are no longer drawn; the generated
  `krz_pool_*` models below replace their visuals. `--remove` strips the flag again.
- Four invisible collision proxies (`flags=16`) fence the open edges of the upper terrace (z 16) except the west
  gate: the terrace stands above the hand-authored 11-high end ridges, and without the fence a player stepping off
  would drop into the trough between ridge and rim terrain.

## Regional layout
| Area | Centre (x, y, z) | What is there | Enemies | Pickups |
|---|---|---|---|---|
| Dusk Falls (hand-authored) | 0, 0, 0..16 | terraces 16/8/0, 2 cascades, pools, aqueduct, portal | 9 | 5 |
| West Gate | -132..-90, y -8..8, z 16 | stone slab through the west ridge at upper-terrace level | - | - |
| East Gate | 90..132, y 20..36, z 0 | stone slab through the split east ridge at lower-terrace level | - | - |
| Frostveil Approach | -270, 0, 24.4 | open snowfield / first fights west of the gate | 3 Walker, 2 Skaarj | HealthVial, Ammo, Coin |
| Rimefield | -120, 260, 26.1 | rimed field north of Dusk Falls under the northern ridge | 3 Walker, 2 Skaarj, Floater | ManaVial, Ammo, Coin |
| White Pass | -150, -300, 26.8 | south pass between Pine Hollow and the Frozen Mere | 3 Walker, 2 Skaarj, Brute | Medkit, Ammo |
| Glacier Steps | 220, 75, 27.9 | terraced snow slopes east of the lower gate | 3 Walker, Floater | HealthVial, Coin, ManaVial |
| Mere Shore | 395, -240, 34.5 | east bank of the Frozen Mere | 3 Skaarj, 2 Walker | ManaVial, Ammo, HealthVial |
| **Frozen Mere** | 240, -250, lake z 25.0 | painted ice sheet (~80 u radius), rock islet with glowing ice-crystal beacon, ice motes + mist | Floater x3, Skaarj x2 (on the ice) | Powerup, EnergyCrystal, ManaVial, HealthVial |
| **Frostspire Ruins** | -650, 270, 42.2 | broken `'98` stone arch, ring of 8 snow-dusted columns, 4 rune monoliths, ice crystals, two cyan lights | 3 Skaarj, 2 Walker, Brute | Powerup, EnergyCrystal, ManaVial, Coin |
| **Pine Hollow** | -560, -260, 30.9 | snowbound hunter camp: reused Silent Pines tent / campfire / logpile / crates / table / lantern / signpost / hollow log, framed by snow pines | 4 Walker, 2 Skaarj | rifle_01, Ammo, HealthVial, Medkit, Ammo, Coin |
| **Westfold Watch** | -840, 120, 28.5 | timber watchtower (reused model kit) with ladder zone `krz_watch_ladder`, warm lamp, deck rewards | 2 Walker, 2 Skaarj | rifle_01, Ammo (deck), Coin, HealthVial |
| **Frost Relay** | 360, 250, 50.0 | abandoned hydrosis relay: 2 concrete bunkers, checkpoint gateway, 3 pylons, cyan tech lights + sparks | 3 Skaarj, 2 Walker, Brute | Medkit, Ammo, rifle_01, ManaVial, Coin |

- **Trails** (`krz_trails.glb`, painted packed-snow track): west gate -> Frostveil -> Frostspire / Pine Hollow /
  Westfold Watch; east gate -> Glacier Steps -> Frost Relay -> Mere Shore; a southern road connects Pine Hollow,
  White Pass, the Frozen Mere loop and Mere Shore. 10 trails; 53 generated enemies (plus the 9 hand-authored
  Dusk Falls NPCs), all on flattened ground so co-op keeps spawn heights; 37 generated pickups.
- **Frozen creek** (`krz_icestream.glb`): a narrow wobbly ice ribbon from just outside the east gate down to the
  Frozen Mere's north-west shore.
- **Scatter / dressing** (one `batch_plants()` pass, per-cell merged GLBs `Models/krz_b_*.glb`):
  - 2,084 snow pines (`krz_pine_s/m/t/g`, frosted needle + bark textures), in 200 u cells, `loddist=90` crossed-card
    impostors.
  - 260 snow-capped rock outcrops/boulders (snow-top rock formations `krz_rockf_a/b/c` + `krz_rock_a/b` + rock
    clusters), 260 u cells, `loddist=110`.
  - 130 glowing ice-crystal clusters (`krz_crys_a/b`, soft blue glow), 220 u cells, `maxdist=150`.
  - 750 frosted grass/fern cards (`krz_frost_a/b`), 140 u cells, `maxdist=85`.
  - 67 snowcaps on the three massifs / border peaks and 301 snow cliff faces (full `krz_cliffw_*` with light
    `krz_cliffl_*` and ultra `krz_cliffu_*` LOD tiers), 260 u cells, `loddist=140`: ridge flanks and steep
    slopes (>= ~38 degrees). No cliffs are placed around the Dusk Falls basin: the hand masonry end ridges meet
    the heightmap there.
  - 12 rune monoliths with glow inlays beside the trails; 8 reused `World_endless_snow` rock GLBs near the gates.
  - Dusk Falls hand dressing used to mix flat `World_endless_snow` `forest_pine`/`bush_*` cards with green
    overrides; those were removed and replaced with the generated frosted `krz_pine_*` trees and `krz_frost_*`
    plant clusters (`duskfalls_tree_replacements()` in `tools/gen_kryoarchipel_zone.py`) so the terrace matches
    the rest of the zone's style.
- **Terrain**: heightmap `oztex/heightmaps/krz_zone_hm.png` (321 x 201 samples, 5 u cells, z -12..140) on the
  snow texture `spz98_snow_256.png`. Base highland ~28-45, rim **11** around Dusk Falls (the top of the hand end
  ridges: the heightmap drops to the sunk -3 interior *under* the masonry walls, so it never pokes through the
  terraces; snow terrain and pines rise behind the walls), border mountains, three massifs (NW/NE/SW) and four
  walkable ridges. Flattened discs
  (radius 30-36, fall 22) under every enemy area/site; Frozen Mere basin flattened at z 25 (radius 92, fall 28).
- **Border**: collision proxies 58 u inside each edge (`flags=16`), all four sides; the outer mountains carry
  snowcaps and pines.
- **Ambience**: whole-zone `krz_amb_highland` (`Music_Atmo_1`, 1.35) plus per-area zones `krz_amb_mere` (1.55),
  `krz_amb_spire` (1.55), `krz_amb_hollow` (1.5), `krz_amb_watch` (1.3), `krz_amb_relay` (1.6); campfire
  fire/smoke/sparks; relay sparks; crystal mist and ice motes; a global dusk snowfall
  `particles 1 160 2 240 246 255 0.6 0.2` (steady field ~1950 under the 3000 weather cap).
- **Lights**: 8 generated point lights (lake beacon, 2 ruin crystals, watchtower lamp, campfire, 3 relay tech
  lights) + the 6 hand-authored Dusk Falls lights = 14 declared (budget 24; peak 4 in range).

## Dusk Falls pool rims & spillway (`pool_rims()`)
All three hand-authored water volumes (upper pool x -54..-34, y -9..9, z 16.35; middle pool x -29..-3, y -9..9,
z 8.35; lower basin x 31..57, y -11..11, z 0.35) are wrapped by generated `GLB` models that blend each water box
into the surrounding snow terrace:

| Model | Built by | What it is |
|---|---|---|
| `Models/krz_pool_upper.glb` | `pool_rims()` + `_rr_samples()` + `_ribbon()` | rounded stone coping + snow bank around the upper pool (east gap for the cascade) **plus** spillway wing banks and a water channel from x -34 to the cascade lip at x -29.9 |
| `Models/krz_pool_mid.glb` | same | rounded stone coping + snow bank around the middle pool, west gap open to cascade 1 |
| `Models/krz_pool_basin.glb` | same | rounded stone coping + snow bank around the lower basin, west gap open to cascade 2 (stepping stones stay untouched) |

- Cross-section swept along a rounded-rectangle loop 1 u outside the water edge: submerged stone inner toe
  (hides the water box side), stone lip 0.17 u above the water surface, irregular stone coping with ±noise,
  snow lip lapping over the stone edge, then a snow bank sloping down and **buried 0.25 u below the snow floor**
  (no seam against the terrace). Coping outlines and snow-bank widths are jittered per vertex, so no straight
  brick walls or square corners remain; corners are rounded and cover the water box corners.
- The cascade mouths (y ±8) are cut out of the loop and closed with end caps; the upper pool additionally has a
  generated spillway water strip (`krz_water_256.png`, `texScale 0.15 x 0.5`, top z 16.35 flush with the pool)
  framed by two wing banks.
- New painted texture `oztex/krz_poolstone_256.png` (material `krzpoolstone`, warm sandstone palette from
  `A98.tex_rock98`) + existing `krzsnow`; 19 snow-capped accent boulders (`krz_rockc_c`) sit on the outer banks
  and are batched with the rock scatter.
- The old brick rim boxes become invisible collision proxies (`flags=16`) so the generated stone/snow rim is the
  visible edge; `--remove` restores them.

## Dusk Falls stairs & outer walls (`duskfalls_architecture()`)
The hand-authored stair flights (north strip, y 46..58) and the outer perimeter walls used to be plain boxes
textured with `eg_mainstone_02/04` (gold emblem tiles stretched per box height - misaligned glyph rows). They are
now generated GLB meshes sharing one world-aligned masonry texture:

- **`oztex/krz_masonry_256.png`** (material `krzmasonry`, `masonry_tex()`): seamless 8-course running-bond ashlar
  with recessed mortar and frost in the joints. `ARCH_UV = 4.0` world units per repeat -> each course is 0.5 u
  high. Every wall/stair/pilaster face projects UVs straight from world coordinates (`aligned_box`,
  `_sloped_wall`, `_stair_riser`), so courses stay horizontal, the same size everywhere and line up across
  adjacent pieces and riser steps.
- **Stairs**: `krz_stairs_a` (T1->T2, x -30..-6, 16->8, 8 treads), `krz_stairs_b` (T2->T3, x 30..54, 8->0),
  `krz_stairs_lookout` (lookout, x 78..80, 0->2). Sandstone tread slabs (`krzpoolstone`, world x/y UVs),
  masonry risers including the floor-to-first-tread and last-tread-to-floor risers, and sloped masonry cheek
  walls on both sides topped with a sandstone coping (`_slope_cap`, 0.22 u thick, 0.55 u above the treads).
- **Outer walls**: `krz_wall_n` (x -95..95, y 58..60), `krz_wall_s` (y -58..-56), `krz_wall_w` (x -92..-90,
  y -59..59), `krz_wall_e1/e2` (x 90..92, y -59..20 and 36..59). Masonry body, protruding sandstone coping slab
  (0.5 u, 0.16 u overhang), and pilasters every ~9 u (0.65 half-width, 0.30 u proud of both faces) with their
  own sandstone caps. All walls top out at z 11 as before.
- **Collision unchanged**: the 18 stair boxes and 5 end-ridge boxes stay in `World.ozone` as `flags=16`
  collision proxies (appended by `edit_hand_lines`, stripped by `--remove`); tread top heights match the box
  tops exactly (0.9 risers, last drop 0.8), so walking up/down is identical.

## Reused assets
- **Silent Pines `'98` kits/models** (builders, not copies of world-specific props): `KIT.build_cliff_wall`,
  `build_snowcap`, `build_rock_cluster`, `build_watchtower`, `build_ruin_column`, `build_ruin_block`;
  `S98.build_bunker`, `build_gateway`, `build_pylon`, `build_stone_arch98`; `A98` painted texture generators,
  `build_pine98`, `build_plant98`, smooth normals / box UV projection / impostor builder.
- **Silent Pines textures** copied into `oztex/` once (own `krz_*` textures are generated each run):
  `spz98_snow_256.png`, rock/ruin/site textures (`spz98_concrete/metal/techglow/blastdoor/ashlar/rockmoss/rune`,
  `spz_ruin_64`, `spz_bridgestone_64`, `spz_timber_64`) and the shared `sp_*.png` prop textures.
- **Silent Pines prop GLBs** referenced directly as camp dressing: `sp_tent`, `sp_campfire`, `sp_log`, `sp_logpile`,
  `sp_sawhorse`, `sp_chopblock`, `sp_crate`, `sp_barrel`, `sp_table`, `sp_stool`, `sp_lantern`, `sp_signpost`,
  `sp_hollow`.
- **World_endless_snow GLBs** referenced directly: 8 `rocks/SM_RP_Rock_*` around the gates/basin rim.
- **Hand-authored Dusk Falls brushes/textures**: snow floor tiles, remaining `eg_mainstone_*` boxes (terrace
  floors, aqueduct, stepping stones, lookout platform/parapet, ruin fragments, braziers) and decals stay as
  authored; the stairs/outer walls are replaced by `duskfalls_architecture()` meshes and the water FX use the
  world's seamless `krz_*` textures (see above).

## World map (window key `M`)
`worldmap.txt` + `GameData/Tex/UI/Maps/KryoArchipel_Region.png` (1600 x 1000, 1 px per world unit): a procedural
relief map (quantised heights blurred before hillshade, forest-noise pine patches, Frozen Mere ice, trails, ice
creek, Dusk Falls terrace/pool plan, gate markers and area labels). The 10 control points all lie on the linear
world -> pixel mapping (`u = (x + 1000)`, `v = 500 - y`), so the map window's thin-plate warp is the identity.

## Budgets (worldcheck --perf --asset-refs)
- **0 errors, 1 warning** (`perf: 241 placed mesh props` - the same one-draw-each note Sektor_01_SilentPines gets;
  scatter is merged per cell and LOD'd, landmarks are individual). `--asset-refs` alone reports 0 errors, 0 warnings.
- Brushes: **59** (drawn hand/generated brushes + collision proxies), estimated draw calls ~134 of 500.
- **241 placed mesh props** (batched cells + trails/creek/ice sheet + 3 pool rims + 3 stairs + 5 outer walls +
  landmarks + reused props); model folder ~37 MB / 300 files, textures shared in `oztex/` rather than embedded per GLB.
- Lights 14 declared, peak 4 in range (budget 24).
- Particle demand ~757 steady (budget 20000); 12 zones (0 missing `name=`), 31 emitters, 1 portal, 1 trigger,
  1 wind zone.

### Portal transition / load time
`OzoneLoader` builds a GPU model for **every** brush, including `flags=16` collision proxies, and the client
synchronously unloads every brush model and cached GLB when a portal switches worlds. The first version of this
zone had **2,717 proxies** (a trunk cylinder per scattered pine + rock discs) and 439 tiny plant batch cells; on a
portal enter the client spent 10-25 s in one frame (Windows showed *Keine Rückmeldung* / Not Responding) while the
last frame (the portal rune shimmer) stayed on screen. The zone now ships **60 proxies** (only structural ones:
borders, upper-terrace fence, islet, ruins, monoliths, camp tent/logpile/crates, watchtower, relay) and batches
scatter in 140-260 u cells, so Kryo loads in ~0.1-0.2 s (`OzoneLoader phases: total≈110 ms, 156 brushes`) and the
unload on a portal switch is small. Keep it that way when adding props: a brush proxy costs a GPU cube mesh and
unload time on every world change, not just a collision box. Re-bake the lightmap after any geometry change.

## Rules this layout relies on (same as Sektor_01_SilentPines)
- **Terrain never rises above a playable floor.** The heightmap is sunk to -3 under the Dusk Falls brush
  interior, so no terrain face crosses a terrace; the two gate slabs bridge the heightmap/brush seam. New
  caves/rooms must follow the same rule (and the client kills projectiles below the heightmap surface).
- **Heightmaps have no lateral collision.** Walkable slopes stay under ~50 degrees; the Dusk Falls rim is a
  cliff ring, the border is fenced 58 u inside the edges, and the upper terrace edges are proxied as noted above.
- **Co-op enemy heights.** `AngelServ` keeps NPC spawn heights and only moves in x/y, so every enemy group stands
  on a flattened disc (radius 30-36, fall 22) and on the Frozen Mere's flat ice disc; NPCs on slopes would float
  or sink in co-op.
- **Eyes/lights budget.** Dusk Falls' 4 brazier points + 2 directional lights are kept; generated lights stay at 8.
- **Baked lightmap.** `oztex/lightmap.png` is baked at 2.0 u/texel from the strongest directional light
  (`0.8986 0.3370 0.2808`); re-bake after any geometry or sun change. The `lightmap` line lives outside the
  generated block and survives generator re-runs.

## Known limits
- `worldcheck` reports 37 pickups with no walk route (ledge/stair/heightmap content is under-modelled by its
  AABB flood fill - Sektor_01_SilentPines reports the same for zone pickups). The islet/shrine/column/monolith/
  bunker props are collision-only boxes; decorative crystals, plants and the ice sheet are walk-through.
- The Dusk Falls terraces remain the only hand-authored geometry; AngelEd does not preserve the generated-block
  markers on re-export (see above).
- Scattered snow pines, rock outcrops, crystals, plants and the ice sheet are **walk-through** (no per-tree / rock
  brush colliders): those 2,100+ proxies caused the portal-enter freeze documented above. Structural landmarks
  (ruins, columns, monoliths, camp, watchtower, relay buildings, islet, upper-terrace fence and map borders) keep
  their collision boxes.
- The snow pines and most scatter meshes are merged per cell, so they do not sway in the wind and cannot be
  selected individually in AngelEd (as in Silent Pines / Moonlit Hill).
