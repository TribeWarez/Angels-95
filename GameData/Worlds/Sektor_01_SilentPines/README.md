# Sektor_01_SilentPines (Episode 1 / Sefirah 1 - Terran Prime, mission 1)

Daytime pine gorge: plateau start, stairs down into the gorge, bridge over the river, the shrine with the exit
portal, the pool and waterfall, and the scar behind it. The hand-authored layout is unchanged; a detail,
exploration and safe-area pass is **generated** by `tools/gen_silentpines.py` and lives between the
`# >>> GENERATED detail pass` / `# <<< GENERATED detail pass` markers at the end of `World.ozone`.

    python3 tools/gen_silentpines.py            # rewrites the generated block, oztex/ and Models/sp_*.glb
    worldcheck GameData/Worlds/Sektor_01_SilentPines/World.ozone --perf --asset-refs

The generator loads `tools/gen_moonlit_hill.py` as a library (GLB writer, mesh builders, per-cell batching), so the
two maps share one asset pipeline. Re-running it is safe: it strips its own block first.
**AngelEd re-export drops the markers** (comments are not round-tripped). After a re-export, delete the generated
lines by hand (everything referencing `Models/sp_` or `oztex/sp_`, and the `sp_amb_*` zones) before re-running.

## Hand-authored edits the generator makes (idempotent)
- The two monsters on the plateau moved into the gorge: Walker (-88,-8,18) -> (-36,-30,0), Skaarj (-96,10,18) -> (-44,30,0).
  `Objective_S01_GorgeWatch` still has its 6 Walkers.
- Plateau patrol nodes `ledge_a` / `ledge_b` removed (nothing patrols the outpost).
- `silentpines_sky` grown from x -112..160 / y +-80 to x -122..160 / y +-82 so the new cliffs sit inside it.
- The AngelEd export had written all 46 hand-placed props twice (each drawn twice); duplicates removed.

## Areas
| Area | Centre | What is there | Reward |
|---|---|---|---|
| Ranger Outpost (plateau, MOB-FREE hub) | (-95, 10) | log cabin with interior, campfire circle, quartermaster tent, notice board, lookout deck, palisade, banners | HealthVial, ManaVial, Ammo at the tent |
| Fallen Watchtower (NW) | (-40, 58) | ruined tower, inner stair (0.6 rises) to a 3.0 ledge | ManaVial, 2 Coin on the ledge |
| Hollow Log grove (SW) | (-56, -56) | giant hollow trunk you can walk through, standing-stone ring, glowing caps, fireflies | Powerup inside the log |
| Woodcutters' Clearing (SE) | (58, -58) | log piles, sawhorse, chopping block, stumps, supply stash | Ammo, HealthVial |
| River Dock (N, MOB-FREE rest spot) | (28, 52) | pier, stepping-stone crossing (second way over the river) | Coin |
| Pilgrim's Cairn (E, by the falls) | (79, -54) | prayer cairn, flowers | EnergyCrystal, HealthVial |

Trails connect every area to the main route. The gorge has rock faces in front of the side walls, a cliff band with
pines behind them, and a rim round the plateau (its north/south/west edges used to drop into the void).

## Quest NPC spots (for the planned MMO-style quest system)
No NPC is placed: the runtime has no talkable NPC, dialogue or quest log yet. Each spot has a seat, post or board.
Coordinates are OZONE (Z-up); yaw uses the `Mesh.Static` convention.

| Id | x | y | z | yaw | Role |
|---|---|---|---|---|---|
| ranger_captain | -86.5 | 10.5 | 18.0 | 200 | quest giver at the notice board, first contact after the spawn |
| quartermaster | -96.8 | -24.0 | 18.0 | 90 | vendor / supply quests, in front of the tent |
| herbalist | -100.0 | 32.6 | 18.0 | 180 | cabin porch; gathering quests (flowers, mushrooms in the gorge) |
| scout | -76.5 | 44.0 | 18.5 | 90 | lookout deck; points to the watchtower and the cairn |
| storyteller | -92.0 | 12.4 | 18.0 | 180 | campfire; lore about the shrine and the scar |
| fisherman | 25.0 | 52.6 | 0.35 | 270 | River Dock |

Rule for later content: keep `npc` (monster) lines out of x < -70 (the plateau) and out of the dock (20..34, 46..58).
Monsters can still follow a player up the stairs; there is no leash or safe-zone rule in the AI yet.

## Ambience (zone sound, loops under `Music` / world track)
| Zone | Area | Loop | Volume |
|---|---|---|---|
| `sp_amb_gorge` | whole map | `Audio/Ambience/Music_Atmo_1.wav` | 1.6 |
| `sp_amb_outpost` | plateau | `Music_Atmo_2.wav` | 1.3 |
| `sp_amb_cabin` | cabin interior | `Music_Atmo_3.wav` | 1.0 |
| `sp_amb_hollow` | Hollow Log grove | `Music_Atmo_2.wav` | 1.6 |
| `sp_amb_dock` | River Dock | `Music_Atmo_2.wav` | 1.2 |
| `sp_amb_shrine` | shrine | `Music_Atmo_3.wav` | 1.5 |
| `sp_amb_scar` | scar | `Music_Atmo_3.wav` | 1.8 |

## Budgets (worldcheck --perf)
- Estimated brush draw calls ~496 of 500 (was 431). The cliff band is the main cost; adding more visible brushes
  needs something removed first.
- Lights 23 of 24 (added: campfire, cabin, tent lantern, hollow-log glow).
- 1,632 prop instances merged into 40 batch meshes (plants capped at 75 u draw distance). About 268k triangles in the
  generated props (plants 213k). Models folder about 27 MB (textures are embedded in every GLB, as in Moonlit_Hill).
- Merged props do not sway in the wind and cannot be selected one by one in AngelEd.

## Known limits
- Tree trunks, rocks, logs, crates, the tent, the campfire and the cairn have collision-only proxies (`flags=16`);
  plants, fences, rails and the hollow log are walk-through.
- `worldcheck` lists the three watchtower-ledge pickups as having no walk route; its flood fill does not model stairs.

## Regional zone (blockout, `tools/gen_silentpines_zone.py`)
The gorge is now the centre of a 1600 x 1000 zone (x -1000..600, y -500..500). Layout map: `design/SilentPines_zone_map.png`.

    python3 tools/gen_silentpines.py             # gorge detail pass (its own marked block)
    python3 tools/gen_silentpines_zone.py        # zone block; `--remove` strips it and restores the closed gorge

Run the gorge pass first. Each script rewrites only its own block. The zone script also edits three hand-authored
lines (idempotent, undone by `--remove`): the north/south masonry walls are split at the river (gap x 4..30), and
`silentpines_sky` covers the whole zone. The gorge pass leaves the openings free (`GATE_Y`, `MOUTH_X`): the west
cliffs, plateau rim and palisade are open at y -9..9, the cliff band at x 0..34.

| Part | Where | Notes |
|---|---|---|
| Terrain | heightmap `oztex/heightmaps/spz_zone_hm.png`, 321 x 201, 5 u cells, z -12..140 | sunk to -3 under the gorge floor, rim ~24 around it, border mountains, Greyhorn massif (NE), crag (NW) |
| West Gate | x -125..-111, y -9..9, z 18 | brush floor from the Ranger Outpost onto the highland road |
| River mouths / valleys | through the masonry gap, north and south | bed -1.6, flat banks to 22 u (z 0), then ~36 degree slopes; shallow water sheets, no swim zone |
| The Scar | crater x 90..176, y -46..42, floor -2 (rooms in the west part) | scorched crater (`scar_pass()`): ash skin, glowing violet fissures, a rift (floor -7, 45 degree sides) with panning glow strips, crystal spines and five hanging rocks, a stone bridge where the crater road crosses, upturned rim slabs, dead pines, smoke/embers/haze, 3 violet lights with halos. The rooms keep their hand-built Egypt interiors; `spz_scar_shell` skins only their outward faces ('98 ashlar, mossy feet, moss roofs) and `spz_scar_ruin` adds buttresses (with proxies), broken parapets, rubble, vines, conduits, rift veins and roof crystals |
| Greyhorn Cave | mouth (136, 250), chambers to (255, 329), floor 38 | brush "plug" rooms: 10 u walls, roofs filled to the slope |
| Choir Hall | courtyard (-740, 330), facade y 353..365 | dungeon entrance, sealed gate; portal spot in the World.ozone header |
| Pandora Grove | glade (-790, -320), floor = terrain - 2 | hidden area in a ring of hills (gaps north to the far-west road and east to Stonefall): two great vine trees framing the trail, smaller vine trees round the glade, broadleaf trees on the meadow, 5 floating islands, glowing ferns / spirals / glowcaps / purple flowers, teal mist, fireflies and lights, 3 Floater wisps, Powerup + EnergyCrystal + ManaVial. Props batched as `Models/spz_b_*.glb` |
| Enemy areas | West Meadow, North Ridge, Stonefall, Far West Watch, East Bluffs, South Ford, North Bank, cave, hall | 46 new enemies, all on flat ground |
| Border | collision proxies 58 u inside each edge | `flags=16`, not drawn |

Rules this relies on:
- **Terrain never rises above a playable floor.** A heightmap cannot overhang, and the client kills any projectile
  that is below the heightmap surface. So terrain is sunk under the gorge, the Scar's sunken vault and every cave
  cell, and the cave rooms are solid blocks whose thick walls hide the terrain's climb. New caves must follow this.
- **Heightmaps have no lateral collision.** Walkable slopes stay under ~50 degrees. The crag face, the cave trench
  sides and the border are fenced with collision proxies.
- **Co-op enemy heights.** AngelServ has no ground model: it moves enemies in x/y and keeps their spawn height.
  Every enemy group stands on flattened ground; an enemy that chases a player up a slope floats or sinks in co-op
  (single-player pawns follow the terrain).
- Budgets (worldcheck): ~653 estimated draw calls (warning; the estimate counts every brush, the renderer frustum-culls
  them, and the 12 water sheets count 6 each), peak 7 lights in range.

## Map window and the art pass (from `gfx/World`)
- In game, **M** (rebindable "World Map") opens `GameData/Tex/UI/Maps/SilentPines_Region.png` with a "You" arrow, M again the
  continent map (`Sefirot_Continent.png`, node list `continent.txt`), M again closes. Code: `Source/UI/MapWindow.hpp`.
- `worldmap.txt` (this folder) matches 16 landmarks to their painted pixels; the map is a thin-plate warp through them
  because the painting enlarges the gorge. If the marker is off somewhere, add a `point` line for a landmark there.
- The zone script's art pass reads the same image and points: each 8 u cell is warped onto the painting and its colour picks
  the scatter (dark green = pines, grey = rock outcrops, bright cyan = crystal clusters, light green = sparse flowers).
  About 3,300 pines, 450 rocks, 145 crystal clusters, batched as `Models/spz_b_a*.glb` (pines/rocks drawn to 420 u).
- Painted landmarks placed by hand: stone bridges at North Bank (34, 236) and South Ford (2, -275), the Far West
  watchtower (-862, -44; ladder zone `spz_watch_ladder`, rifle on top), Stonefall's ring of 7 standing stones, 6 rune
  monoliths, 6 great vine trees (3 round the Choir Hall).
- Pines inside the fence get trunk colliders (`flags=16` cylinders), about 3,300 of them.

Not in this pass: meadow grass outside the grove, quest content, the dungeon world, more player starts (only
`playerstart` #1 is used by the client).

### Model kit and dressing pass (`tools/spz_models.py`)
Large shapes are now textured GLB models, each with an invisible collision proxy (flags=16), instead of stacks of brushes:
- **Kit models:** cliff walls (ragged top, cracks, mossy lip), snowcaps, rock clusters, the Far West Watch watchtower (with a ladder zone), stone bridges, the Greyhorn cave arch, and Rim Ruins columns and blocks. Materials: `zcliff`, `zsnow`, `zmoss`, `zbridge`, `zruin`, `ztimber`; textures `spz_*_64/128.png`.
- **`dress_pass()`:** places cliff faces wherever the terrain really drops (ridges and the rims of East Bluffs, North Ridge and Stonefall). It also adds snowcaps on Greyhorn and the border mountains, cliff faces on the exposed sides of the cave plug blocks (the tunnel mouth stays clear), and the Rim Ruins.
- **East Bluffs** is now a raised mesa (+16) with two road ramps.
- Current counts: 104 cliff walls, 38 snowcaps, 98 drawn brushes. worldcheck: 0 errors, 2 warnings (the draw-call estimate, which is only a warning).
- Run order is unchanged: `gen_silentpines.py`, then `gen_silentpines_zone.py`.

### The '98 look (`tools/spz_art98.py`, `tools/spz_sites98.py`)
The zone is aiming for a 1998 PC shooter look (Unreal / Half-Life): painted textures with the lighting baked in, smooth shading, and alpha-card foliage. It keeps the blue sky and the bright plain.
- **Textures:** painted 256 px textures generated in Python: chiselled rock plates, ashlar castle stone, furrowed bark, leaf clusters, pine needle skirts, vines and roots, meadow grass, concrete, tech panels and a blast door.
  - The colours are stored pre-compensated, because `LitFog.fs` applies `pow(1/2.2)` to textures that are already sRGB.
  - Exponents: 1.9 by default; about 1.45 for grass, so the plain stays bright; 1.0 for glowing glass and panels.
- **Engine (`Source/Renderer/Mesh/Mesh.cpp`):** GLBs now honour glTF `alphaMode: MASK` and `doubleSided`, using the same per-slot path as FBX, so leaf cards are cut out and two-sided.
  - A GLB that carries `"oz_filter":"trilinear"` in `asset.extras` opts out of the point filter world props get and is mipmapped instead. `gen_moonlit_hill.write_glb` adds this for names in `SMOOTH_PREFIX` (the zone adds `spz_`).
  - Existing GLBs draw exactly as before.
- **Engine (`Source/Renderer/Skybox.hpp`):** the skybox distance changed from 700 to 560.
  - Cube corners (√3·D) fell past a stock raylib's 1000-unit far plane and showed a black triangle about 35° above the horizon.
  - `tests/Surface.test.cpp` is updated and checks the corner distance. It passes 377/377.
- **Models:**
  - '98 pines, broadleaf trees, the grove's ancient trees (vines, crowns of crossed cards round an opaque core), floating islands with roots, ground plants as cards, glowing toadstools.
  - Cliffs re-skinned with smooth normals and box-projected rock.
  - A light cliff variant (`spz_cliffl_*`) for stacked tiers and far walls.
- **Choir Hall:** now one textured model built from its brushes. `S98.brushes_to_model` turns them into collision-only proxies (`flags=16`).
  - Added: a crenellated keep tower with a slate spire, lancet and rose windows, a pointed door arch, and buttress pinnacles.
  - The crag behind it is a stacked rock wall.
- **Greyhorn outpost:**
  - Two half-buried ruined-tech bunkers face the river either side of the cave trench, with blast doors, light strips, antenna masts and a torn corner.
  - Also: a broken gate over the trench, power pylons, a glowing cave mouth, and two cyan cascades off the massif with pools, spray and lights.
- **Ravines** (`RAVINES`): two cracks east of the Choir Hall.
  - 8 wide, 8-11 deep, walkable ramps at both ends.
  - Rock faces line both banks; crystals sit on the floor.
- **Steep-slope rock pass:** every slope steeper than about 42° gets cliff faces turned downhill, stacked up tall walls. This covers the crag, the mountain walls and the massif.
- **Counts:** 1127 rock faces (272k triangles); about 940k triangles in the zone's batches; 77 drawn brushes; 17 lights.
- **Checks:** worldcheck 0 errors / 2 warnings (draw-call estimate). The output on G: is identical to the test build (World.ozone md5 c1c513c0...).
- **Note:** the gorge generator takes keep-outs from the whole file, so after a zone change run `gen_silentpines.py` and `gen_silentpines_zone.py` twice to reach a stable result.
- **Riverbank models:** `build_riverbanks()` (in `gen_silentpines_zone.py`, called right after `gate_and_mouths()`) writes `spz_riverbanks_n.glb`, `spz_riverbanks_s.glb`, `spz_riverbanks_gorge.glb` and `oztex/spz98_riverbed_256.png`; `river_layers()` no longer writes pebble-bed boxes. Re-bake the lightmap (`--bake-lightmap 1.5`) after terrain/river layout changes.
- **Meadow and river:**
  - **Meadow:** `spz98_grass_256` is repainted as blade clumps in the pines' and oaks' greens (gamma 1.6). The gorge floor's old `05_grass_jungle_256` brushes now use it too.
  - **River / riverbed (`build_riverbanks()`):** `river_layers()` now emits only the translucent cyan surface (scrolling downstream) and the faint counter-scrolling caustic web. The old opaque pebble-bed boxes (dark `spz98_pebbles_256.png`, narrower than the water, leaving the hand `eg_mainstone_03` floor / hard grass edges exposed as a dark strip) are gone. In their place `build_riverbanks()` generates three meshes:
    - `Models/spz_riverbanks_n.glb` and `Models/spz_riverbanks_s.glb` — one straight segment per zone-river water box (same centre/length/rotation, +6 u overlap), each a full-width pebble riverbed plus a 17-column bank cross-section swept both sides: submerged pebble shoal → wet pebble shore just above the waterline → pebble/gravel bank → grass lip (+0.05) → grass toe buried at -0.12 so it merges into the terrain. Widths/heights are jittered per vertex and per segment gets a tiny z lift, hiding box seams at bends.
    - `Models/spz_riverbanks_gorge.glb` — the same riverbed/banks for the hand gorger river (x 17, 140 u) and the shrine pool (x 80, 12 x 24); covers the exposed hand `eg_mainstone_03` floor strip and blends the pool rim into grass.
    - New brighter painted pebble texture `oztex/spz98_riverbed_256.png` (`A98.tex_pebbles98`, pre-compensated at gamma 1.38 instead of 1.9) mapped at 3 u world scale; grass bank uses `g98grass` at the same 8 u world tiling as the terrain.
    - The zone lightmap was re-baked at 1.5 u/texel after the new bank geometry (1067 x 667).
  - **Gorge river and falls:** the hand-written lines in the header get the new textures through `HAND_WATER` in `edit_hand_lines` (`--remove` restores the originals).
  - **Counts:** 109 drawn brushes (the translucent layers are slow-path brushes); worldcheck 0 errors; World.ozone md5 6d9dca77...

### Lighting and the baked lightmap
- **Relight** (the zone generator swaps the two hand-written suns through `HAND_WATER`):
  - Sun: `light directional 30 -62 55`, warm, 1.25. That is about 38° from the SSE, so long shadows fall away from the plains and the Choir Hall façade is lit.
  - Fill: `-30 50 85`, cool, 0.22, from high in the north.
  - The old 0.35 fill lit the back of everything almost as brightly as the front, which made the map look "unlit".
- **Lightmap:** `oztex/lightmap.png`, 1067×667 at 1.5 u per texel over the whole 1600×1000 zone.
  - Channels: R = sun visibility (soft shadows), G = sky visibility (ambient occlusion), A = ground height.
  - It is baked from the terrain, the drawn brushes and every placed mesh. Leaf cards block 70%, so forests give dappled shade.
- **Shaders** (`LitFog.fs`, `Surface.fs`):
  - R gates only the light the bake was made for; G darkens ambient and the fill.
  - Both fade out 2–9 u above the ground, so tree crowns and roofs are not darkened by the shade at their feet.
- **Rebuild it after layout or sun changes**, either way works:
  - **Editor:** *Tools > Build Lightmap*, then *Save*. The editor writes the `lightmap` line; it takes about 30–60 s, with a wait cursor.
  - **Command line:** `Angels95 --world Sektor_01_SilentPines --bake-lightmap 1.5` (the number is units per texel, default 2). It writes the PNG and the line in place, then quits.
  - Both use the same code: `Source/World/LightmapBaker.hpp` (header-only, tested by `test_lightmap`).
- **Line format:** `lightmap <png> x0 y0 sizeX sizeY zMin zRange sunX sunY sunZ` (Z-up). It lives outside the generator blocks, at the end of the file, so the generators keep it.
- **Re-running the generators does not re-bake.** The old lightmap stays valid as long as the layout is unchanged; after layout changes, rebuild it.

### Performance pass, Pandora Grove gateway, portal, gorge
- **Distance LOD (engine):**
  - `Mesh.Static ... lod=<glb> loddist=<u>`: beyond `loddist` (measured from the near edge of the bounds, perspective cameras only) the prop draws the LOD model instead.
  - Code: parser `lod=`/`loddist=`, `MeshObjectNode::lodPath/lodDistance/lodMesh`, the swap in `PawnSystem` mesh draw. AngelEd's `OzoneExport` writes both keys.
  - The batcher (`gen_moonlit_hill.batch_plants`) writes a `_lod` twin per cell from `LOD_MESHES` / `LOD_DROP` / `LOD_DIST`. These are empty by default, so other worlds are unchanged.
  - Silent Pines LODs:
    - Pines and vine trees → painted crossed-card impostors.
    - Cliff walls → the light, then the ultra-light variant.
    - Rock formations → low-poly versions.
    - Crystals, flowers and plants drop out.
  - 172 LOD cells.
- **Light culling (engine, `LitLightning.cpp`):** point and spot lights whose pool ends more than 160 u beyond the camera are not submitted. Every submitted light cost a loop in every lit pixel; there were about 40 per program, about 120 in total.
- **Benchmark:** a wide view in the software benchmark dropped from 615 ms to 304 ms per frame with LOD and light culling.
- **Rock formations:** the painted rock cells are grouped within 22 u into connected outcrops (3 variants, 13–24 u long, half-buried, long axis along the slope contour). Each has collision cylinders, started from the ground under each stone so there are no overhangs. Isolated cells get a boulder.
- **No more dark leaf outlines:** `spz_art98.bleed()` fills the transparent texels of every cut-out texture with the neighbouring leaf colour. Before, filtering and mipmaps blended a dark colour into every edge.
- **Pandora Grove gateway** (`grove_gate()`, `GATE_BOX`):
  - Three pairs of giant trees bow in over the north path; their crowns close into a canopy tunnel with long glowing vines. The bark has cyan veins (`spz98_gbarkglow_256`).
  - A mossy stone arch spans the path; small ruined arches and pillars stand beside it.
  - Glow mushrooms, ferns, fiddleheads and crystals line the path. Mossy forest-floor patches (`f98moss`) cover the ground.
  - Seven god-ray sheets: translucent, unlit, and not solid (`SURF_NO_BSP_CUTS`).
  - Spores, mist and two soft lights.
- **Pandora portal** (`PORTAL`, at the far end of the glade):
  - A mossy trilithon with glowing cut-out runes (`spz98_rune_256`, one glyph per plate) and a flowing, non-solid portal surface.
  - `trigger Trigger_PandoraPortal` marks the spot. Add `portal PandorianForest ...` once that world exists.
- **Gorge:**
  - The outer masonry walls are now ruined-tech models (`gorge_walls()`): concrete panels with broken tops, buttresses with light strips, a rail, cables and rubble. The hand-written wall brushes are flagged collision-only, and `--remove` restores them.
  - `gen_silentpines.py` builds its pines, rocks and cliff faces with the '98 kit when `spz_art98.py` is present.
- **Lightmap:** re-baked (1.5 u/texel).
- **Models folder:** about 160 MB. Each batched GLB still embeds its own copies of the 256 px textures; shared textures would remove most of that.

## Glow pass (2026-12-23)
- Particles: `ParticleEmitter ... glow=1` (OZONE slot 21) draws the emitter additively and unlit, after the alpha
  particles; `fly` and `wisp` default to glow. Fireflies here are 0.2 u motes (they were 0.05 u and could not be seen),
  the campfire's fire and sparks glow, Pandora Grove has a faint additive teal haze next to its mist, the rift emits
  violet embers and haze.
- Lights: the zone generator's `light(..., corona=True)` writes `corona=1`, which the engine draws as an additive halo
  (DrawLightFlares) - cave mouth, grove gateway and glade, waterfall, braziers, outpost lamps, rift.
- Models: `oz_glow` emission on the glowing undergrowth (glow ferns, curls, blooms, glowcaps), vines, bark veins, tech
  runes, meadow crystals and flowers, and the Scar's fissures and crystals. (An engine fix makes model emission bind at
  all: before it, raylib's DrawMesh never received the emission map.)
- Translucent brushes draw before meshes and do not write depth: a mesh behind one paints over it. The rift's glow
  strips therefore sit over bare terrain (the ash skin leaves the rift floor out).
