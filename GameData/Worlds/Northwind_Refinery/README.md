# Northwind_Refinery

Snowbound refinery deathmatch map (up to 12 players, 30 frags / 15 minutes): four open yards, a central hall with a catwalk
ring, two covered trenches and corridor flanks.

The hand-authored layout in `World.ozone` is the map. Two generators dress it, in this order (re-run both after any change):

    python3 tools/gen_northwind_refinery.py [repo_root]        # 1. brush pass: cover, snow caps, lamps, particles, pickups
    python3 tools/gen_northwind98.py [repo_root]               # 2. '98 pass: textured models, glow, signs, detail
    Angels95 --world Northwind_Refinery --bake-lightmap 0.5    # 3. re-bake the ground lightmap after geometry changes

`python3 tools/gen_northwind98.py --remove` puts the brush look back (World.ozone only; the GLBs stay on disk).

## '98 pass (tools/gen_northwind98.py, 2026-12-23)
The same treatment as Silent Pines, with the layout untouched.

- **Collision is unchanged.** Every drawn brush (hand-authored and step 1's) keeps its exact numbers as a collision-only proxy
  (`flags=16`); the look comes from models built on the same boxes and cylinders. worldcheck before and after: reach
  26,580 floor cells, 0 unreachable pads/pickups, 0 headroom traps.
- **Reversible hand edits.** A converted line is kept as `#nw98p <original>` (proxy follows), a decoration-only brush (bulbs,
  floor decals, glow plates) as `#nw98d <original>`, a swapped line as `#nw98r <original>`.
- **Textures:** `oztex/nw98_*.png`, painted 256 px, gamma pre-compensated like the Silent Pines kit, shared by every model:
  corrugated cladding (concrete plinth, rust from the top, grime at the foot), riveted panels, grating, diamond plate,
  insulated pipe, white tank shell, brick, concrete, crate, container, oil drum, machinery paint, hazard, rail yellow, ice,
  steel, slush, a glow atlas and a sign atlas. The floors stay brushes (the lightmap bake needs drawn ground); their
  tileset slots 01, 03, 04 and 08 are repainted in the same style.
- **Shape-aware conversion:** walls become plinth + cladding + coping, thin long boxes become round pipes with flanges,
  the drum stacks become ribbed drums, barriers get the jersey profile, snow caps and drifts get soft tops, rails become
  posts and tubes, tanks get weld rings, a ladder and a roof rail, the stack is brick with a ladder, the furnace house is
  brick, catwalks are grating, stair treads are diamond plate.
- **Glow:** lamp lenses, glow strips, string-light bulbs and signs use the `oz_glow` material extra (Mesh.cpp binds the
  diffuse as the emissive map). Without it they draw as plain bright texture.
- **Detail (no collision):** 871 icicles under the outdoor roof edges (none indoors), conduit runs on the yard walls,
  floodlight heads on the lamp poles, glowing yard boards over both sides of every door (N TANK FARM, S FURNACE,
  W LOADING, E PROCESS), the NORTHWIND title board on the tank farm's back wall, DANGER HOT METAL on the furnace house,
  EXIT boards in the corridors, 76 drifts along the wall bases, slush trails on the walking lines, manhole covers.
- **Batches:** 9 structure GLBs (`Models/nw_s_*`, ~33k tris) and 9 detail GLBs (`Models/nw_d_*`, ~10k tris, maxdist 120)
  on 80 u cells (the hall is one cell).
- **Lighting:** moonlight lower (from the NW at about 28 deg) and 0.27 instead of 0.20, so the baked moon shadows of walls
  and tanks read on the snow. `oztex/lightmap.png` is 0.5 u/texel (483 x 484).
- **Budgets:** about 68 brush draw calls (was about 1,710) plus the 18 batches; 23 of 24 lights. Step 1 no longer
  adds the hall fill, the furnace-yard orange or the stack beacon. The stack beacon is a glowing bulb now. Step 2 takes
  out the tree light, because the tree's FBX bulbs glow on their own.
- **Deathmatch:** the time limit is on (levelinfo `... 1 15 30 ...`). Step 1 adds the three game weapons the plant lacked,
  one on each long route: `flux_carbine` at the pipe trench corner (70, 100), `selenite_blade` at the slag trench corner
  (-70, -100) and `automag` in the west gatehouse (-114, -12). They are appended, so existing pickup ids stay the same.

Not checked: played by hand, built on Windows, packed (`build-data.ps1`).

## Brush pass (tools/gen_northwind_refinery.py)
- **Textures:** tileset slots 01-04 and 06-08 at 128 px. Step 2 repaints the floor slots. Adds `oztex/hazard_stripe.png`.
- **Snow:** a cap on every roof, wall top, tank and tall prop.
- **Orientation:** an identity colour per yard (north cyan, south orange, west green, east pink): glow plates over each
  door (step 2 draws them as the yard boards), coloured corridor strip lights, one accent light each for the north,
  west and east yards.
- **Cover:** jersey barriers, drum stacks, crate stacks, pipe bundles and snow berms in the open middle of every yard,
  plus wall pilasters about every 14 u.
- **Hall:** roof trusses, wall ribs, hazard frames round the machine block, ceiling lamp housings.
- **Atmosphere:** lamp poles, stack bands, furnace mouth glow, 17 particle emitters, string lights, and `Music/Main.mp3`
  (made by the script; `--no-audio` keeps the existing file).
- **Pickups:** 11 beside the new cover, plus the 3 DM weapons above.

## Per-area ambience (zone sound)
Hand-authored in the `# Zones` block of `World.ozone`. The loops play under `Music/Main.mp3`, and the smallest sound zone
wins. The hall and the four corridors share one loop.

| Zone | Area | Loop | Volume |
|---|---|---|---|
| `northwind_amb_outdoor` | whole plant | `Audio/Ambience/Music_Atmo_1.wav` | 1.6 |
| `northwind_amb_hall` | central hall | `Music_Atmo_3.wav` | 1.2 |
| `northwind_amb_corr_n/s/e/w` | the four corridors | `Music_Atmo_3.wav` | 0.9 |
| `northwind_amb_furnace` | south yard / furnace court | `Music_Atmo_2.wav` | 1.5 |
