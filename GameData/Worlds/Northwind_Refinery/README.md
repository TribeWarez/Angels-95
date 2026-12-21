# Northwind_Refinery

Snowbound refinery deathmatch map (up to 12 players): four open yards, a central hall with a catwalk ring, two covered trenches and corridor flanks.

The hand-authored layout in `World.ozone` is untouched. A detail / atmosphere / playability pass is **generated** by
`tools/gen_northwind_refinery.py` and lives between `# >>> GENERATED` and `# <<< GENERATED` markers (re-run the script instead of editing those blocks).

## What the pass adds
- **Textures** - tileset slots 01-04 and 06-08 rebuilt at 128 px (slot 05 was already 128 px); new `oztex/hazard_stripe.png`.
- **Snow** - a cap on every roof, wall top, tank and tall prop (all above reachable height or on props that were already jump-ups).
- **Orientation** - each yard has an identity colour (north cyan, south orange, west green, east pink): glow plates over its door on both the yard and the hall side, coloured corridor strip lights, one accent light per yard; hazard thresholds at every door.
- **Cover** - jersey barriers, drum stacks, crate stacks, pipe bundles and snow berms placed in the empty middle of every yard (kept clear of spawns, pickups, door lanes and existing props; every gap stays wider than the player), plus wall buttresses every ~14 u.
- **Hall** - roof trusses, wall ribs, hazard frames round the machine block, ceiling lamp housings (bottoms at 13.2 so the 7.0 bridges keep > 5.05 headroom).
- **Atmosphere** - lamp poles under the six yard lamps, stack bands and a red beacon, furnace mouth glow, 18 particle emitters (stack / tower / column steam, pipe leaks, quench-pit embers, furnace sparks, hall haze), string lights along the gantry, dock canopy, hall ring and exchanger header, and `Music/Main.mp3` (furnace roar, wind, mains hum, clanks, steam hisses, a far carol fragment).
- **Pickups** - 11 appended after the originals (ids of the existing pickups are unchanged), each beside a new cover piece so every yard is worth crossing.

`worldcheck`: 0 errors, 0 warnings, 0 unreachable pads / pickups, 0 headroom traps (build: see Moonlit_Hill/README for the manual command).
