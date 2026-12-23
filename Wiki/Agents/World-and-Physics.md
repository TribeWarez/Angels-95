# AGENTS - OZONE worlds, zones, collision and world entities

Part of the agent rule set; the index is the repo-root `AGENTS.md`. These sections were moved here VERBATIM from AGENTS.md when it outgrew a single read (268 KB). They are rules, not background: read this file before changing anything it covers.

## World format (OZONE) - sole source of truth

- Convention: **one world = one arena cluster** (compact authored arena ~150-300 units). Larger explorative levels are built as portal-connected clusters, not a single giant world.
- The legacy WDL format and its fallback loader have been **removed**. OZONE + the LightningScript/Pawn entity system are the only world source of truth. A missing `GameData/Worlds/<Name>/World.ozone` is a hard error.
- **A release install has no `GameData/` tree, and the client resolves BOTH the world and its tileset from `System/Data`.** `build-data.ps1` packs each world directory into `System/Data/Zones/world_<name>.ozone` (the whole dir: `World.ozone`, `oztex/tileset/*.png`, `Models/`, world `.ozls`). `LoadWorld()` resolves a NAME to `GameData/Worlds/<name>/World.ozone` and, only when that does not exist, to `System/Data/Zones/world_<name>.ozone` - the authored tree always wins, or a dev checkout would play a stale package. The TILESET is a separate resolver because `texSlot` is a positional index into a SORTED list: `LoadWorldTextures` scans `<world>/oztex/tileset/` and, with no directory, enumerates the world package **sorted by basename**, or every brush in an installed build gets the wrong texture (or `LIGHTGREY`). Both halves shipped broken in the installer: worlds failed with "missing world 'GameData/Worlds/.../World.ozone'" (empty scene, 0 brushes/lights/entities) and a world that did load had no textures. Pinned client-side by the packaged-install harness (screenshots) and `tests/GameState.test.cpp` on the server resolver.
- Primitive ops: `add`/`sub`/`intersect` + primitives `box cyl sph pyr pln`. Per-brush kwargs: `flags=N`, `texScaleU/V`, `texOffsetU/V`, `texPath=`.
- **Authoring traps** (each of these silently does nothing, or silently does the wrong thing):
  - `texSlot` is BOTH a positional float (arg 8 for `box`, arg 9 for `cyl`, 7 for `pyr`) and a `key=value` kwarg, and both work. The kwarg reaches the brush's surface block, so it is editable per face and round-trips as `surfTexSlot=`; it used to be *parsed into `surface.def` and then ignored by both load paths*, which also silently forced the brush onto the per-face draw path with the auto-selected texture. Positional `texSlot` still sets the mesh material directly (the fast path). Auto-selection when neither is given: `h<1` -> tileset slot 1, else slot 2.
  - `scale=` (Mesh) and `radius=` (PathNode) are appended to the **positional** args vector, so they must come *after* all positional floats. `name=`, `tex=`, `anim=`, `speed=`, `next=`, `loop`, `gravity=`..`fly_mult=` are order-independent named kwargs.
  - `cyl` spans **z = [cz-h, cz]** — the authored `cz` is the *top*, not the centre; `pyr` follows the same rule. `box` is centre-based. `cyl` also honours a real taper (`rTop` != `rBot`, with slope-correct side normals) instead of collapsing to `max(rTop, rBot)`.
  - Unknown tokens on a brush line are ignored, but any **bare number** inside a trailing `#` comment is swallowed as an argument (and arg 8/9 is the texSlot).
  - There is **no quote parsing** in the parser. `texPath="my tex.png"` splits at the space. Only whole-token fields (`Mesh.*` path, `tex=`, `next=`, heightmap paths) tolerate quotes.
  - **The only comment is `#` in column 0** (`OzoneParser::parse_string` skips a line whose first char is `#`). `//` is NOT a comment token: a `//` line is parsed as an unknown first token, so it warns, does nothing, and is deleted by the next editor save. Author world comments with `#` even though the C++/`.ozls` around them uses `//`. Blank lines are skipped, including the `"\r"` a CRLF file leaves behind (that case used to warn `unknown primitive ''` twice per world per load - every shipped `World.ozone` is CRLF on a Windows checkout).
  - Every zone needs an explicit `name=`. Auto-generated names (`zone_sky_0`) are per-load counters and **collide across worlds**; `.ozls` defs live in one global last-writer-wins map. `LightningEntityRegistry::LoadWorldOverrides()` is called on every `LoadWorld()` to re-point that map at the world being played. `GAME`/`CAMPAIGN`/`SECTOR`/`MISSION`/`OBJECTIVE`/`TRIGGER`/`EVENT` defs are **global regardless of `sourcePath`** (`IsGlobalDefType` in `LightningEntityRegistry.cpp` — type-driven, not file-location-driven), so a mission def referenced from any world survives the re-point; do not re-derive globality from where a def file lives.
  - `playerstart` is a spawn **list**, and one is chosen per player by `oz::spawn::Choose` (`Source/Pawn/SpawnSelect.hpp`, header-only and raylib-free so both sides and the tests share it): a pad is claimed while a living player stands within `kOccupiedRadius` (2 units), a free pad is picked at random, and when every pad is claimed the one farthest from its nearest player wins. The server (`GameState::choose_spawn`) uses it for join, world change and respawn; the client uses it for its local death respawn. It used to be `PawnSystem::GetFirstPlayerStart()` everywhere - pad #1 for everybody - so an eight-pad deathmatch map spawned the whole session on one tile facing one way. `PawnSystem::GetFirstPlayerStart` still exists as a read accessor (and still decides a **single-player** level's first frame), but it is no longer the placement rule. Pinned by `tests/SpawnSelect.test.cpp` (8 pads, 8 joins, all distinct) and `tests/GameState.test.cpp`.
  - `light directional <x> <y> <z>`: the authored point is the light **SOURCE**, aimed at the world origin (see `OzOzoneLoader`). A large positive z = overhead sun.
  - `sub` carves **collision only**, never the render mesh. Build openings from separate pier/lintel boxes, never by subtracting from a solid.
  - **`sub`/`intersect` are modifiers, not shapes.** `CsgProcessor` (`Source/Physics/OzBsp.hpp`) subtracts from / intersects with solids that **already exist**. A world whose only brush is `sub box ...` has **zero** collision volumes while its render mesh still draws - it looks like a floor and the player falls straight through it. `GameData/Worlds/TestMap/World.ozone` shipped exactly this bug. Author floors as `add`.
  - **`portal` and `trigger` are BOXES, and a short line used to die silently.** Formats: `portal <targetWorld> minX minY minZ maxX maxY maxZ [spawnX spawnY spawnZ] [bidir]` and `trigger <def> minX minY minZ maxX maxY maxZ [once] [team=N]` (OZONE Z-up). Both consumers (`OzOzoneLoader::ParseOzoneEntity` and the server's HTTP serialiser in `ServerHttp.cpp`) gate on a full **6-number** tuple and drop anything shorter **with no log** — the line parses happily, never reaches `ZoneManager`/`TriggerSystem`, worldcheck stays silent, and the next editor save deletes it (a line that never reached a runtime container has nothing to export). 13 mission worlds shipped `portal <target> 0 0 0` exactly this way. `OzoneParser` now `OZ_WARN`s on <6 box numbers naming the line and the target; **the `trigger` warning counts bounds BEFORE appending `once`/`team`**, because those flags are pushed after the bounds, so 4 bounds + 2 flags = 6 numbers would sail through the gate as a "valid" box built from garbage. Pinned by `test_portal_short_box_is_not_padded` / `test_trigger_arity`. Two related rules: a trigger box that CONTAINS `playerstart` #1 fires its `on_enter` on the first sim step (`TriggerSystem::UpdateForPoint` treats "inside on the first sample" as an enter because `m_inside` starts empty), so a `once` volume placed on the spawn spends its single fire at load — author volumes off the spawn; and AngelEd re-emits `trigger` lines from the parsed entity set on save/History export (it has no trigger-placement UI — the lines are authored as text and must survive round-trips), while `portal` lines come from `ZoneManager`.
- Surface flags: `SURF_FAKEBACKDROP` (`1<<3`, zone backdrop) and `SURF_COLLISION_PROXY` (`1<<4`, generated AutoConvex box - collision only, **never drawn by `DrawWorldGeometry`**). Both round-trip through the ordinary `flags=` kwarg.
- Entities: `playerstart`, `pickup`, `zone` (zones are scripted by sibling `<name>.ozls` skyzone files; support per-zone physics kwargs `gravity=`, `jump=`, `terminal=`, `water_gravity=`, `water_drag=`, `swim_up=`, `ladder_speed=`, `fly_mult=` overriding `oz::physics::PhysicsInfo`), `npc`, `light` (point/spot/directional). Z-up axis.
- Export from AngelEd: `ExportToOzone()` in `AngelEd/Source/Main.cpp`. Reference: `GameData/Worlds/*/World.ozone`.
- Shared I/O helpers: `Source/PPGIO.hpp` (`LoadFile`, `WSplitValue`, `WReadValue`, `ToFloat`; save/config parsing only).
- World subdirs: `Models/`, `Music/`.

## World module layout (`Source/World/`)
```
World/
├── LevelSettings.hpp          // Extracted level metadata, game rules, and skybox paths
├── ZoneTypes.hpp              // Extracted ZoneType enum and ZoneEnvOverrides runtime structs
├── ZoneManager.hpp/.cpp       // Zone volume + portal storage, runtime queries, PointRegion
├── OzoneParser.hpp/.cpp       // Pure text-to-primitive parser (no raylib/gameplay dependencies)
├── OzOzoneLoader.hpp/.cpp     // Geometry, heightmap, and spatial chunk provider
├── OzoneFrustum.hpp/.cpp      // Frustum culling utility math
└── OzoneHeightmap.cpp         // Terrain mesh generation and height sampling logic
```
- **`ZoneTypes.hpp`** — `ZoneType`, `ZoneEnvOverrides` (with `Merge()`), `GameplaySoundProfile`, plus `ZoneTypeFromString()` / `ZoneTypeName()`. No raylib; include it from tools/tests.
- **`LevelSettings.hpp`** — `LevelSettings` (game rules, skybox paths, weather particles) plus `ParseLevelInfo()` / `ParseLevelParticles()` so the OZONE primitive layout lives next to the struct.
- **`ZoneManager.hpp/.cpp`** — owns `ZoneVolumeNode`, `ZonePortal`, `PointRegion` and every zone query (`GetActiveZones`, `CheckZoneCollision`, `CheckPortalCollision`, `UpdatePlayerRegion`). These used to live in `PawnSystem`; **runtime zone entry checks, volume detection and env-override merging now go through `ZoneManager::Instance()`**, not `PawnSystem::Instance()`. Env overrides layer lowest-priority-first so the highest-priority zone wins. `PawnSystem::AssignLightZones()` binds lights to their containing zone.
- **`PointRegion::primaryZoneId` and `primaryZoneType` must come from the SAME zone.** They were two different lookups of one concept: the type read `activeZones[0]` (priority-sorted by `GetActiveZones`) while the id read `*activeZoneIds.begin()` — the first bucket of an `unordered_set`, i.e. whichever one the integer hash landed in. With overlapping zones the two fields named **different** zones, so the player got one volume's physics while the code reasoned about another's type.
- **That bug is unreproducible by inspection, and a two-zone test CANNOT catch it.** libstdc++'s `_Hashtable` keeps ONE global forward list and prepends into it, and `Rebuild` fills the set in *reverse* priority order — so the priority winner is inserted **last**, and while every id lands in a **distinct bucket**, iteration is reverse-insertion order and `begin()` returns the winner *by construction*. The disagreement needs a **bucket collision**, i.e. two ids differing by a multiple of the 13-bucket count. That is reachable: `ClearZones()` does not reset `m_nextZoneId`, and `RemoveZone` exists for the editor's delete flow, so session ids are neither dense nor bounded. `tests/OzPawnSystem.test.cpp` pins the invariant with four overlapping zones whose ids collide mod 13 — and `test_point_region_primary_matches_type` fails on the old code. **Do not "simplify" that test back to two zones**; it would go green against the bug it was written for.
- **`OzOzoneLoader`** is a **pure data provider**: `LoadFile`/`LoadString` fill an `OzoneEntitySet` (`GetEntities()` / `GetLevelSettings()` / `GetWorldDir()`) and never mutate `PawnSystem`/`ZoneManager`. The orchestrator applies it explicitly — `Core.hpp LoadWorld()` and AngelEd's open/undo-restore paths both call
  `InjectOzoneEntities(OzoneLoader::Instance().GetEntities(), PawnSystem::Instance());`

## Path nodes (GameEngine.PathNode)
- OZONE line: `PathNode <name> x y z [radius=R] [next=a,b,c] [loop]`. Links are **by node name** (not index), so the graph survives editor reordering.
- Client: nodes boxed in `PawnSystem` (`m_pathNodes`, `AddPathNode`/`GetPathNodes`/`FindPathNodeByName`/`ClearPathNodes`), loaded by `InjectOzoneEntities`. Client-side nodes are for editor placement/visualization + round-trip only (the client never runs path AI).
- Server: `ServerPathNode` + `WorldState::path_nodes`, seeded in `seed_world_entities`; `GameState::tick_npcs` PATROL follows the graph (server-authoritative — NPC positions are already networked, so no protocol change). `ServerNPC::path_target` holds the current waypoint index; when a world has no path nodes it falls back to the legacy circular patrol. `RemovePathNode` also strips links referencing the removed name.
- AngelEd: `GameEngine.PathNode` tree leaf places one at the camera; `SelType::PATHNODE` select/delete/duplicate + properties (name/radius/next-list/loop); links and selected-node radius drawn as 3D overlays; `ExportToOzone`.

## Foliage props (the RetroWeaponsPack "All bushes" hedge kit)

- Shared home: **`GameData/Environment/Plant/Bushes/`** (the `Environment/Plant` folder the asset-layout note already reserves). `Environment/**` packs into `environment.ozpak`, so a new file needs no build-script entry. Each GLB embeds its texture (no `tex=` needed) and is Y-up with its base at y=0, so `Mesh.Static <path> x y z yaw scale=` with `z` = ground height.
- **These are hedge KIT pieces, not free-standing bushes.** The texture is `hedge_open_bottom*` — bare stems under the leaves — and each card is authored end-to-end (origin at one END, +X along the run, ~2.0 long, 0.72 deep, 1.88 tall). Placed alone, a piece reads as a floating leaf blade; placed as a RUN (`bush_tall` every 2.0 along its length, same yaw) the cards overlap into a continuous hedge. `bush_full_overgrown*` is the one VOLUMETRIC piece (3 crossed cards, 12 tris) and is the correct choice for a lone shrub.
- **One season per run.** Alternating `_summer` and `_autumn` cards inside one run renders as a green/orange patchwork; give each run a single season and use the other for a different place (Sektor_01: green along the hut, autumn up the shrine's east side).
- `roots.glb` is a 0.6-unit root flare for a tree base — scale ~2 and sink it ~0.3 so it sits IN the ground.
- The kit's own `_end`/`_connector`/`_corner` pieces exist for enclosing a hedge; a short `bush_end` (1.10 tall) between `bush_tall` (1.88) pieces reads as a step, so a run against a wall uses `bush_tall` throughout.
- **Anything with `wind=1` needs a WindZone over it AND a sane strength** — see the WindZone section: the authored strength is a displacement in units, so `7` lays foliage flat and looks like a broken asset. `wind=1` with no enclosing zone silently does nothing.

## Wind zones (WindZone)

- OZONE line: `WindZone minX minY minZ maxX maxY maxZ dirX dirY dirZ strength [freq]`. Client-only/cosmetic; not networked.
- `WindZoneNode` boxed in `PawnSystem` (`m_windZones`); loaded by `InjectOzoneEntities`; `PawnSystem::SampleWind(worldPos)` returns the combined wind at a point as `(dirX, dirZ, strength, frequency)`.
- Foliage opt-in: `wind=1` on a `Mesh.Static`/`Mesh.Skeletal` OZONE line sets `MeshObjectNode::windAffected`; the editor MESH properties panel exposes a `Wind Affected` checkbox.
- **`strength` is a WORLD-SPACE DISPLACEMENT IN UNITS, not a breeze rating — and it used to break every foliage map.** `Wind.vs` does `pos.xz += dir * (strength * gust * sway)` with `sway = h^2` up to 1 at the mesh top, so an authored `7` moves the top of a bush **7 units** sideways: a 2-unit hedge shears flat into a diagonal mat lying on the ground, and a 10-unit pine leans ~30 degrees. The shipped `EngineTest`, `Aethelgard_Ruins`, `Sektor_01_SilentPines` all authored `7` and `KryoArchipel_Severny` `5`; only `World_endless_snow`'s `0.3` read as wind. Those four are now `0.3`. **Author 0.2-0.5**; anything near 1 already reads as a gale, and 5-7 is a rig error, not art. The failure is invisible unless you stand next to foliage (it looks like the *asset* is broken - the first read of the Sektor_01 bushes was "these GLBs are Z-up"), and `wind=1` outside every WindZone silently does nothing at all because `SampleWind` returns strength 0.
- Rendering: `GameData/Shaders/Lights/Wind.vs` (a copy of `Lighting.vs` plus height-weighted sine sway, pairs with `LitFog.fs`) loaded into `AngelTechData.WindShader`; `oz::SetWindUniforms` uploads `windParams/windTime/windBaseY/windHeight` per draw. `PawnSystem::DrawEntities(camera, litShader, windShader)` uses the wind shader **only** for wind-affected meshes — everything else keeps `Lighting.vs` untouched. Missing `Wind.vs` falls back to `Lighting.vs` (no sway).
- AngelEd: `WindZone` tree leaf places one at the camera; `SelType::WINDZONE` select/delete/duplicate + properties (size/direction/strength/frequency); boxes + direction arrows drawn as 3D overlays; `ExportToOzone`.

## Vertex-keyframe animation (Mesh.Skeletal `animfile=`)
- Authored **vertex-keyframe/morph** animation (not bone skeletal). Text `.ozanim` format (`Source/Package/Anim/OzAnimFormat.*`, raylib-free): `ozanim 1` / `clip "Name" fps 30 loop 1` / `key <t>` / sparse `v <index> dx dy dz` offsets added to the model's base vertices. Vertex indices are GLOBAL across the model.
- Runtime: `oz::AnimatedMesh` (`Source/Renderer/Mesh/AnimatedMesh.*`) samples the clip and CPU-uploads positions via `UpdateMeshBuffer(mesh, 0, ...)` (apply-pose-then-draw; never `UploadMesh` on a loaded mesh). `oz::MeshCache::GetAnimated(mesh, tex, animFile, ...)` (cache key includes the anim file); falls back to StaticMesh.
- `MeshObjectNode` fields `animFile`, `animSpeed`, `animPaused`, `editPose` (editor-only live pose). OZONE: `Mesh.Skeletal <path> x y z yaw [scale=] [tex=] [animfile=Environment/Anims/x.ozanim] [speed=] [wind=1]`. `speed=` / `animfile=` parsed in `OzoneParser`, applied in `OzOzoneLoader`, exported in `AngelEd` `ExportToOzone`.
- Editor: toolbar **Anim** opens the Animation panel — clip list, New/Delete, FPS/loop, Play/Pause/Stop, timeline scrub; **Convert to Animated** (Mesh properties / Entity Properties) writes a default clip under `GameData/Environment/Anims/`; **Edit Verts** enables vertex picking (click / Shift-add / Sel All), keyboard deform (U/J/H/K/Y/I move, O/L rotate; Ctrl+Z/Y undo/redo, tool-scoped) and **Add Key/Del Key** capture sparse offsets. `SelType::MESH` selection highlight + selection raycast are wired.
- Packaging: `build-data.ps1` packs `GameData/Environment` → `System/Data/environment.ozpak` (`OZPK`). Playback is client-cosmetic (not networked).

## CSG + AutoConvex collision
- **The collision world is AABB-only.** `CsgProcessor` (`Source/Physics/OzBsp.hpp`) consumes nothing else, which is why a placed `Mesh.*` prop has no collision and a concave brush over-blocks. `RebuildCollisionVolumes` turns a renderable's mesh AABB into a `CsgBrush`, rotated Y-aware via `RotatedAabbY` (conservative: contains the rotated shape, never under-covers).
- `Source/Physics/AutoConvex.{hpp,cpp}` is the raylib-free voxeliser: world-space float vertex soup → AABB → grid → keep cells a triangle passes through → `ConvexBox` list. Covered by `tests/AutoConvex.test.cpp` (`make test_autoconvex`).
  - **SAT with all 12 axes** (3 box faces + 9 `cross(triEdge, boxAxis)`). Do *not* "optimise" this to Akenine-Möller's 3+3 form: that variant depends on a vertex reordering into the positive octant and is easy to get subtly wrong in a way that silently rejects *everything*.
  - **`vertFloatCount` counts FLOATS, not vertices.** An earlier `vertexCount` that was really a float count made both the bounds loop and the triangle loop index 3x past the end of the buffer, reading uninitialised memory — it showed up as proxies *inside* solid geometry and as counts that changed between runs. The parameter is named for its unit on purpose.
  - Voxelising a **surface** yields a closed shell, not a filled volume (the 2x2x2 box at 0.5 cells gives 56 cells, not 64). That is correct for collision.
  - A **zero-thickness** axis gets exactly one cell *centred* on the geometry. `floor`/`ceil` of an equal min and max is zero cells, which silently returned nothing and left planes/card meshes/flat brushes with no collision.
  - `maxBoxes` **aborts the whole build** rather than truncating. A partial hull is the exact failure the feature exists to prevent.
- **`MAX_SPLITS` is a per-BRUSH carve budget, not a cap on the world.** It was compared against the TOTAL solid count (`size() + 6 > MAX_SPLITS`, 64), so any world holding ~58 solids silently stopped carving: every later `sub`/`intersect` returned with its solids untouched, and the author saw a doorway that rendered and did not open. It is now measured against the growth caused by the brush being applied (`Apply` tracks `brushStart = Count()`), the default is 4096, and `Push` is deliberately uncapped - an `add` contributes exactly one volume, so capping it would silently drop authored geometry rather than bound pathological growth. Each abandonment logs the brush's bounds and how many overlapping solids were left **uncut**, and `CsgProcessor::overflow_count()` is surfaced as an `OZ_WARN` from `RebuildCollisionVolumes` **and** as `OzoneLoader::LastCsgOverflowCount()`, which the editor checks on world open so a pre-existing broken level is loud immediately rather than only on the next brush commit. `tests/Csg.test.cpp` pins it: 500 `add`s then a `sub` still carves (6 assertions failed on the old code).
- **Brush collision uses a conservative ROTATED AABB.** `RotatedAabbY` (`OzBsp.hpp`, raylib-free, unit-tested) transforms the eight corners of the mesh box and takes min/max, mirroring the composition `RenderableModelMatrix` applies at draw time (`Scale * RotateY * Translate`). It is the tightest axis-aligned box that CONTAINS the rotated shape: it over-covers corners but never under-covers, so a long beam rotated 90 degrees still blocks along its whole length. Before this, collision used the UNROTATED box while the renderer rotated, so a rotated brush's ends stuck out of their own collision. The zero-thickness inflation now applies to **every** axis, not just Y, because an oriented `pln` can be a vertical sheet.
- **Brush rotation was also missing from the fast draw path.** `DrawRenderable` called `DrawModel(model, position, scale, WHITE)`, which has no rotation term, so a rotated brush with no surface decoration rendered axis-aligned while the editor picked and drew its faces rotated. It is now `DrawModelEx` (the same matrix the surface path builds). Latent for shipped content only because every rotated shipped brush carries `texPath=`, which forces the per-face path.
- **`ApplyRenderableTexture` must write `surface.def.texPath` and re-derive.** It set `r->texPath` (a derived MIRROR) and left the owner empty, so the next `DeriveLegacyRenderable` - which runs on any surface edit - overwrote the mirror back to "" and the next export lost `texPath=`. Same rule as every other writer of `surface.def`.
- **`OzoneLoader::AppendAutoConvexCollision` reports the real failure and counts its appends.** `AutoConvex_Build` takes an optional `AutoConvexFail*` (`BAD_INPUT` / `DEGENERATE_GRID` / `GRID_TOO_BIG` / `OVER_BUDGET`), and the editor names the cause instead of blaming the box budget for all four (with an `AutoConvex_CountCells` pre-flight on the budget case so the author knows what it would cost). The per-box `AddBrushRenderable` return was discarded, which contradicted the "never a partial hull" contract; a rejected append now rolls the whole call back (see below), because a partial hull leaves a hole the player falls through.
- **`RebuildCollisionVolumes` Phase 2b copies brush textures by INDEX into `m_collisionVolumes`, and that is only valid when the two lists correspond one-to-one.** CSG does not preserve index order — `Subtract` replaces one solid with up to 6, `Intersect`/`MergePass` `RemoveAt` (swap-with-last) — so output index *k* bears no relation to input index *k*. The code bounded the write with `rCount < size`, which prevents an out-of-bounds write but not a **mis-mapped** one, and the comment claimed a "counts match" check that did not exist. It now checks the count and skips the copy (with a log) when they differ. Count equality is a heuristic, not a proof — CSG can split one solid and drop another and land back on the input count — but it is exact for `add`-only worlds and fails to the safe side.
- `OzoneLoader::AppendAutoConvexCollision(verts, vertFloatCount, cellSize, maxBoxes)` appends each box via `AddBrushRenderable(..., CsgOp::SOLID, SURF_COLLISION_PROXY)` then calls `RebuildCollisionVolumes()`. `AddBrushRenderable` gained an optional trailing `surfaceFlags = 0`, and can return `-1` (unknown primitive type, or a null `mdl.meshes`); **the append is ALL-OR-NOTHING**: if any `AddBrushRenderable` returns `-1`, every proxy appended by that call is removed again (newest first) and the call returns 0 with `AutoConvexFail::APPEND_FAILED`, the same contract `maxBoxes` keeps - a hull with a missing box is a hole the player falls through.
- **Visibility:** `DrawWorldGeometry` skips `SURF_COLLISION_PROXY` unconditionally. `Draw` (the editor's all-renderables path) skips it unless `OzoneLoader::SetDrawCollisionProxies(true)`, which the stats sidebar's **View → Collision** button drives. The dead `CollisionToggle` global in `Editor.hpp` was removed in favour of `EditorPanelState::showCollisionBounds` — two flags for one toggle is how they drift.
- **There is no zone-based PVS, and adding one back is a regression.** An OZONE `zone` is an OPEN gameplay volume (sky, water, reverb, gravity, CRT), not a closed occlusion cell, and volumes routinely overlap. Culling "renderables whose centre is inside an inactive zone" made the shrine and the river disappear from the bridge as soon as the camera left their local volume; the more zones a world had, the more geometry vanished. `DrawWorldGeometry` now culls only with `AabbInFrustum` plus explicit `SURF_OCCLUDER` planes. Real PVS needs portal adjacency, which zones do not carry. `tests/Surface.test.cpp` pins the removal.
- AngelEd entry point: `AppendAutoConvexForSelection()` in `Main.cpp`, from the right-click menu (`IDM_APPEND_AUTOCONVEX`, gated to `SelType::MESH`/`BRUSH`). Cell size is `max(0.25, extent/16)`; budget `kAutoConvexMaxBoxes = 2048`. Skeletal meshes voxelise in their **bind pose** (poses are uploaded per frame at draw time, so no posed geometry exists to sample).
- **Both brush-commit paths go through `CommitBrushRenderable()`** (Enter-key ghost and the sidebar op buttons). It snapshots the collision-volume count, rebuilds, and if a `SUB`/`DE_RESC`/`INTERSECT` op produced no new volume it logs loudly, raises a `MessageBoxA`, and sets `EditorPanelState::collisionOpWarning` (the sidebar counter then reads `Collision: N vols << NO SOLID` and the wireframes turn red). No behaviour change — a lone `sub` is *not* auto-promoted to `SOLID`.

## Light `.ozls` defs
- `EntityType::LIGHT` (`: light`) is a **defaults layer**, resolved by the light's existing `name=` kwarg — the same lookup a zone's `name=` uses for its skyzone def, so no new OZONE kwarg and no format change. Reference def: `GameData/Pawn/Lights/Light.ozls`.
- `ApplyLightDefDefaults(node, prim)` in `OzOzoneLoader.cpp` runs in the `ENTITY_LIGHT` branch of `ParseOzoneEntity` after the positional/kwarg decode.
- **A value the light line authored always wins.** Only `effect`/`flare`/`corona` (and only when `prim.light* < 0`, i.e. the line omitted the kwarg) plus `period`, `cast_shadow`, `is_static`, `inner_cone`, `outer_cone` take effect.
- **`intensity` / `radius` / `color` / `position` / `target` are deliberately line-owned** and are not in `kLightStats`. They are positional on every light line, so a def able to override them would silently retune every already-saved level the next time the def was touched — the exact hazard the light positional/kwarg split was added to avoid.
- `inner_cone`/`outer_cone` are **cosines**, matching `LightNode` (not degrees).
- **A dotted light name falls back to its base def** (`FindLightDef`: `Light.Point` -> `Light`). The editor's GameEngine.Light leaves name lights `Light.Point`/`Light.Spot`/`Light.Directional` and saved worlds carry those names, but only `Light.ozls` ships, so those lights silently skipped the defaults layer. A specific `Light.Spot.ozls` still wins when it exists.
- Clamp `effect` into `[NONE, LAMP]` rather than casting the float straight to the enum — a def is data, and a bad value in it must not reach memory as bits.
- `ApplyLightDefDefaultsToNode(node)` is the **code-built** entry point (the editor's `GameEngine.Light` placement). The OZONE path uses the file-static version, which needs the primitive to know which optional fields the line authored; a node built in code authored none, so every def-owned field applies. Editing `Light.Spot.ozls` must change both newly placed and loaded lights.

## Phase 7 zone mechanics (gravity orientation, quantum obstacles, CRT warp)

### Zone taxonomy
- **`ZONE_CRT = 7`** exists alongside `ZONE_GRAVITY = 6`; both have `ZoneTypeFromString`/`ZoneTypeName` entries ("gravity", "crt"). Ancient trap: `AngelEd`'s zone-type combo used to be a hardcoded 5-item list whose index was cast straight to `ZoneType` with a `> 4` clamp in three places, so a gravity zone could not be shown, selected, or saved - and `WDLZoneTypeName` had no case for it, so `ExportToOzone` rewrote it as `water`. The combo is now table-driven (`kZoneTypeChoices` in `UI/Panels/PropsPanel.cpp`) and the name switch is exhaustive with `ZONE_WATER` as the fall-through; **a new `ZoneType` needs an entry in both or saves silently change the type.**
- **`PointRegion::HasZoneType()` is PRIMARY-ONLY; `HasZoneTypeIn()` reads the any-active bitmask.** A CRT or gravity pocket authored inside a water/sky volume is usually not the priority winner (`GetActiveZones` sorts priority, then smaller volume), so the primary-only question would answer "not here" and the effect would never fire. Per-effect systems use `HasZoneTypeIn`; physics/env use `primaryZoneId`. `activeTypeMask` is written in `PointRegion::Rebuild` and must be assigned unconditionally (a latched bit means the warp never turns off).
- **Nested sky zones resolve by SMALLEST containing volume.** `UpdateSkyZone` used to take the first match in file order, so an interior sky pocket lost to the outer world sky whenever the editor reordered the zones. It now picks the smallest containing volume (the same specificity rule `GetActiveZones` uses), so `Sektor_01`'s `silentpines_scar` pocket wins indoors and the outer `silentpines_sky` resumes at the tunnel mouth regardless of authoring order.
- **`gravity_vector=` round-trips with NO SPACES and swapped axes.** The parser maps ozone(x,y,z) -> engine(x,z,y), so the exporter writes `(engineX, engineZ, engineY)`. One space truncates the value to `(1,` because the OZONE tokenizer has no quote handling. `gravity=` always reconstructs a straight-down vector, so the exporter emits it first and `gravity_vector=` last so the tilt wins. `PropsApply` rewrites the vector from the panel's scalar Gravity row **only when that row changed**, or Apply would flatten a hand-authored tilt.

- **Gameplay-sound zones (`zone sound ... ambience= music= sfx= volume=`) never take the primary slot, and the SMALLEST active one drives audio.** `GameplaySoundProfile` used to be declared and consumed but never filled from data, and `SoundManager::UpdateSoundZones` only looked at the primary zone, which the world sky zone (or a reverb room) always won - so no map could have zone ambience, and leaving a sound zone for the surrounding sky zone never stopped it. Now the parser reads the four kwargs (paths without spaces; `volume` clamps to 0..4), the loader copies them into the profile, the exporter writes them back only when set, `GetActiveZones` sorts sound zones last (a small ambience box inside a pool must not switch swimming off), and `ZoneManager::FindActiveSoundZone` picks the smallest active sound zone so an interior bed nested in a map-wide outdoor one takes over. Neighbouring zones that share one loop keep it playing across the border. Tests: `test_world_roundtrip` (kwargs), `test_pawn_system` (selection). Shipped users: Moonlit_Hill, Northwind_Refinery, Sektor_01_SilentPines.

### Gravity orientation (7.1b)
- **`PlayerMovement::up` is the gravity axis, and `up == {0,1,0}` reproduces the old Y-up code exactly.** It is eased toward `-normalize(EffectiveGravity())` by `AdvanceUp` on the same 0.3 s budget as `AdvanceGravity`, so the camera roll and the fall direction cannot drift. Normalize-lerp, not slerp: nlerp cannot produce a NaN when the vectors are antiparallel (slerp's `sin(theta)` can).
- **The movement basis is yaw projected onto the plane perpendicular to `up`** (`ForwardOnPlane`/`RightOnPlane`/`LookDir`). Input axes are NOT remapped - yaw means the same thing to the player, the plane tilts under them. `ForwardOnPlane` falls back to `AnyPerpendicular(up)` when yaw is aimed along up; a zero basis makes `BuildFrustum`'s `right = cross(forward, up)` zero, which renders the viewport BLACK (the `ResetCamera` degeneracy).
- **`UpdateLookAndMove`'s external re-sync must compare against `LookDir()`, not a world-Y direction.** It decides whether to re-init yaw from the camera; the old world-Y compare never matched in a rolled zone, so it re-initialised yaw from the camera EVERY frame and the view fought the mouse.
- **The body stays a world-AABB and `velocityUp` stays a scalar.** Gravity has no component perpendicular to `up` by construction, so a scalar along-up velocity is still the whole story. `UpdateBounds` builds the tightest AABB containing the body oriented along `up` (per axis `w*sqrt(1 - up_i^2)`), which collapses to the old box at +Y.
- **All four integrators take `(savedCamPos, up)` and restore the ALONG-UP coordinate, not world Y.** `RestoreAlongUp` replaces `cam.position.y = savedCamY`; at +Y it is identical, and in a tilted zone restoring world Y would teleport the body sideways.
- **`ClampToGround` keeps the old column query when `up.y > 0.999` and only then falls back to `SampleGroundAlong`**, an unaccelerated ray against the volume list + dynamic side-list (the XZ chunk grid cannot index a tilted query). Heightmap terrain has no per-cell AABB, so the along-up path falls back to the column sampler and is only meaningful while `up` is mostly vertical - a fully rolled camera over a heightmap has no ground.
- **The step-up rule is measured along `up`** (`DynamicCollision::TopAlongUp`, the max corner projection), not as `aabb.max.y`. A world-Y comparison makes every surface above a tilted body a wall. The same helper is used by the static volume loop and `OverlapsEnabledAbove`, so the quantum path cannot drift from it.
- Remaining gap: `SoundManager` has no music/stream pitch API, so the "pitch-shift world music in a gravity zone" idea from the plan is not implemented. `StartLoopSound`/`PlayStatSound` do take pitch.

### Quantum obstacles (7.2)
- **`SURF_QUANTUM` (bit 1) is the dynamic side-list's FIRST consumer.** A quantum brush is registered in `oz::physics::DynamicCollision` by `RebuildCollisionVolumes` and **excluded from CSG regardless of `SURF_NO_BSP_CUTS`** - a toggled brush cannot live in a CSG output (it carries no brush identity: `Subtract` replaces one solid with up to six, `MergePass` swap-removes). Requiring both flags would be a trap whose failure is a permanently solid wall.
- **One decision per frame, shared by render and collision.** `Core.hpp`'s `UpdateQuantumObstacles` runs at the top of `DrawWorld`, builds the frustum ONCE with `AabbInFrustum` (the same call the draw cull uses), and writes `quantumHidden` (what `DrawWorldGeometry` skips on), `quantumSolid` and the blocker's `enabled`. A per-frame call (not per sim step) is deliberate: the 60 Hz sub-steps all see one state, so collision cannot flip mid-frame. The query side reads the side-list in `SampleGround` and `OverlapsObstacle`, so a quantum brush can be a floor or a wall.
- **A quantum brush never becomes solid while the player's body is inside it.** Otherwise walking into a hidden brush and looking away solidifies it around the player, and a blocked move rolls the whole step back (`RestorePosition`) - which reads as being stuck in a wall. "Inside" excludes resting on top (top within `kStepHeight`), or every quantum floor would switch off the moment it was stood on.
- **Player collision is collide-and-slide, not a rollback** (`PlayerPhysics::ResolveSlide`, called from `DrawWorld` BEFORE `ClampToGround`). It sweeps the hull from the frame-start position (`OldX/Y/Z`) to where walk + vertical integration put it, per world axis, in `kSlideStep` (0.25) sub-steps, stopping a blocked axis flush (bisection) while the others continue; a cut-short rise zeroes `velocityUp`. **The old path tested `PlayerBounds` - last frame's box, written at the end of `UpdatePlayer` - and restored all of X/Y/Z on overlap: the frame that entered a wall went unseen, so every later rollback restored the player INTO the brush and jumping/running into a wall locked them in place.** Invariant: the resolved position never overlaps an obstacle; a start that already does is pushed to the nearest free spot (`FindFreeSpot`), and if none is within 1.5 the move is let through rather than frozen. Displacements over `kTeleportDistance` (25) are teleports and are only checked at the destination. The hull box comes from `oz::physics::BodyBoundsAt`, which `PlayerMovement::UpdateBounds` also uses. Pinned by the four `ResolveSlide:` tests in `tests/OzPawnSystem.test.cpp`.
- **The mechanic is vanish-when-seen, not a ghost overlay.** The world pass normally skips brushes OUTSIDE the frustum; a quantum brush is skipped when it is INSIDE it. The editor keeps drawing them (its pass has no `quantumHidden` filter), so they stay authorable.
- **`tests/Surface.test.cpp` holds the flag register**: `SURF_QUANTUM` moved from the 13-entry `dead[]` to the 17-entry `live[]` when it gained a consumer, and the dialog row is `implemented = true`. Add the same pair of assertions for any future consumer.
- Audio: `StartLoopSound("quantum_static", ...)` while any quantum brush is in view, stopped otherwise, path `GameData/Audio/Sounds/Entities/quantum_static.wav` (a synthesised placeholder). Keyed loops are released by `ResetWorldAudio`.

## Multi-route DM layout (the Northwind_Refinery rules)

A deathmatch world is not "four yards and a corridor": if each space has one entrance, the map
has one fight and three spawn-camping spots. `GameData/Worlds/Northwind_Refinery/World.ozone`
is the reference, and these are the constraints it is built to.

- **Every space gets two ways out.** The hall has a corridor and a boiler room on its west side;
  the north and east yards are joined by a pipe trench behind the walls; every yard keeps its
  corridor mouth plus one of those. A route that only exists as a dead end is wasted geometry.
- **A flank route is a ROOM, not a hole in a wall.** The boiler room is 20 x 24 with a 6-high door
  on each side; the trench is a walled, roofed L (8 wide, 8 high, floored) with the same opening
  height on both ends. Roof openings are 8 on purpose - 5.5 is the jump minimum but a lintel at 6
  over an 8-high corridor reads as a mistake.
- **At an L junction BOTH walls of the arm must stop short, not just the one you notice.** The
  trench shipped with its east-west leg's south wall stopping at x 66 (correct) while the
  north-south leg's WEST wall ran the full `y 44..105` - straight across the other leg at x 66. The
  junction was sealed, so each half of the trench was a dead end you had to walk back out of, and
  the only way between the north and east yards was the long way round through the hall. Only the
  OUTER (east) wall may run the whole length. The map stayed "connected" throughout - every pad and
  pickup was reachable through the hall - which is why nothing flagged it.
- **"Every space has two ways out" has to be checked per space, not believed from the header.**
  The file's header claimed it for years while the SOUTH yard had one door (the corridor) and two
  spawn pads - a spawn-camp pocket. `worldcheck` cannot see it: a single-door room is still
  "reachable", and its blind-corridor test does not flag a room with one exit. The fix is the slag
  trench (south yard <-> west yard), an exact `(x, y) -> (-x, -y)` mirror of the pipe trench so it
  inherits proven dimensions. To verify a flank, seal the space's MAIN door in a scratch copy and
  re-run `worldcheck`: its pads must stay reachable (they do via the trench), and must go
  unreachable when the flank door is sealed too.
- **Online spawns: many pads in many rooms, because the picker has no line-of-sight test.**
  `oz::spawn::Choose` only skips a pad a living player stands within 2u of, so with 8 pads for 8
  players a respawn routinely lands next to a fight. Northwind ships 17 (three per yard plus the
  boiler room, both trenches and two hall corners) for `maxPlayers` 12. Playerstart yaw: 0 faces
  -y, 90 +x, 180 +y, 270 -x (`PawnSystem` builds the look as `(sin yaw, -cos yaw)`); `worldcheck`
  does NOT check facing, despite its header comment.
- **Append new `pickup` lines, never insert them**: a pickup's network id is its file-order index,
  so an insert renumbers every later pickup.
- **A 1-wide stair tread cannot be climbed by a 1.5-wide body** (`PlayerMovement::Width`). Standing
  on tread N, the riser of N+1 is already inside your footprint. The machine block's new stair
  treads are therefore 2 deep. The engine's step-up resolution does lift the player onto a 1.0 riser
  (the hall catwalk stairs are 1 deep and work), but `worldcheck`'s walk does not model that, so
  author treads the walk can actually climb.
- **A pickup on top of a prop needs a way up.** `rifle_01` sat at z 3.2 on the 3-high centre machine
  since the world was authored: the walk-up limit is 1.0 and a jump only rises 2.25, so no approach
  from the floor reached it. Either give the prop a stair or put the pickup where it can be taken.
- **Northwind_Refinery is a NIGHT level, and four things have to agree.** `levelinfo`'s first
  sky path is the **cap** and the second is the **sides** (`Skybox::Draw(capTex, sideTex)`).
  This world uses the SAME texture - `sky_grad_night.png`, a starfield on near-black - for both,
  plus **`skycap=planar`**, which samples the CAP as a FLAT image instead of by the view ray.
  That flag exists for exactly this image: equirect data has a singular pole (every column of the
  top rows converges on the zenith), so stars sampled the default way were drawn as radial streaks
  converging overhead - the "hyperspace jump" a night build shipped. The walls keep the ray mapping,
  which is what makes the four of them one panorama. Do **not** add the flag to a gradient sky
  (`sky_grad_day`/`sky_grad_dusk`): their top rows ARE the zenith colour and a flat cap would paint
  their bright horizon band overhead - the b141 regression in the opposite direction. The
  `sky_cap_*` textures are **not** generic zeniths - `sky_cap_dusk.png` is the zenith colour of
  `sky_grad_dusk.png` and is authored against IT - so pairing it with a panorama paints a
  hard-edged purple diamond overhead. b143 shipped exactly that pairing; do not reintroduce it.
  The sky zone's `skyzone_northwind_sky.ozls` carries the same fog colour / density / ambient /
  skybox and its `on_enter` actions re-apply them, so the two MUST be kept in step - the def is
  what wins a frame later. Night values: fog (0.08,0.10,0.15) at 0.006, ambient (0.10,0.12,0.20)
  instead of daylight's (0.42,0.46,0.55), the moon directional dimmed 0.9 -> 0.20 and cooled, the
  fill 0.35 -> 0.05. The warm point lights (yard lamps, hall lamps, the furnace) are the light source
  now, which is what makes it read as a plant at night rather than a dark day.
  **The moon value is the one that decides whether the map reads as night, because snow is
  near-white**: at 0.45 the yard is an overcast day no matter how dim the ambient is - verified by
  zeroing both directionals (the scene drops to a blue-grey dusk) and then by re-running at 0.20.
  LitFog's ambient term is only `ambient * 0.33 * albedo`, so ambient alone cannot brighten a dark
  level and cannot darken a lit one; the directional and point lights are the whole story.
- **The snowfall is `particles 1 220 2 240 244 255 0.6 0.2`** and it was invisible until the
  `FRandRange` truncation above was fixed - at density 110 the flakes also had to compete with a
  white-on-white noon palette. Density is SPAWNS PER SECOND; the steady-state field is
  density x LIFETIME, so 220 x ~12.3 s is ~2700, just under the particle manager's weather share
  (`MAX_WEATHER_PARTICLES`, 3000). **That margin is load-bearing**: a density whose product
  exceeds the cap fills the field, stops spawning until flakes die, then refills - reported as
  "snow falls for 5 s and then stops for 5 s". The lifetime (11.5-13 s) is the time to fall from
  `kWeatherSpawnUp` (36 above the eye) to the retire line 14 below at ~4.4 u/s, plus jitter - it is
  NOT "longer is better", because a flake that lives past the bottom holds a pool slot while
  invisible. `ConfigureWeather` PREWARMS the column: the first `UpdateWeather` spawns the whole
  steady-state population with random heights and ages, because ramping in at `density` per
  second both looks empty for the first seconds and builds ONE synchronized cohort that falls out
  of view together (the same 5/5 pulse). The field is WORLD-relative: a flake is rejected at ITS
  OWN column when a ceiling is over it (the client installs `SkyBlockedAbove` as the manager's
  `RoofTest`), so a corridor stays dry even when seen from outside - and emission does not stop
  while the camera is indoors, so stepping outside does not "start" the snow. Crossing that
  boundary re-prewarms the column. `test_weather_field_does_not_pulse` pins the prewarm (full
  within 2 s) and 60 s of steadiness; `test_weather_roof_test_is_per_flake` pins the per-flake
  rejection.
- **Modelled props are `Mesh.Static <path> x y z yaw [scale=N]`, and they have NO collision.** The
  Christmas pack lives with the world that dresses itself,
  `GameData/Worlds/Northwind_Refinery/Models/xmas/` - FBX plus its PNGs in ONE folder, because
  `FbxLoader` resolves textures by FILENAME beside the mesh (the files store absolute `.fbm` paths
  from the authoring machine). `Mesh.Static .../xmastree.fbx 0 15 0 0 scale=4.0` replaced the CSG tree
  (the FBX is 2.03 m tall at scale 1, so 4.0 is ~8.1); eight more stand in the four snow-floored
  yards at scales 3.4-5.8, deliberately different so no two yards read the same. **`scale=` is parsed
  into its own field (`OzonePrimitive::meshScale`) and is NEVER appended to the positional `args`** -
  it used to be, so the yaw-less line this world originally shipped (`0 15 0 scale=4.0`) parsed as
  yaw=4/scale=1 and the hall tree stood quarter-sized and rotated. The editor then saved that misread
  back out as `0 15 0 4`, making it permanent. Write the yaw explicitly (`0 15 0 0 scale=4.0`); the
  loader defaults a missing yaw to 0, but `worldcheck` still requires the 4th arg. Because a `Mesh.*`
  prop is not collision, anything the player must not walk through needs its own invisible brush
  (`flags=32` = SURF_INVISIBLE) - each tree gets a 1.5-high trunk cylinder. **Cap a collider like that
  at 1.55 where anything is overhead**: its top is a standable floor, and the hall tree's star top at
  8.6 leaves 5.4 under the roof at 14, which is the margin `worldcheck` needs. Moving that star to
  8.65 made the gap exactly 5.00 and was reported as a headroom trap.
- **Verticality must not create headroom traps.** The hall is a ring at 7: two catwalks plus two
  bridges, reached by two stair runs. Its underside is 6.5, which is the same clearance the
  catwalks already had, so the floor below stays walkable *and* jumpable. Anything hanging over a
  walkable surface - the girder crane, the ceiling pipe runs - sits at >= 12.1 above the floor and
  >= 5.05 above the CATWALK, because `worldcheck` samples every solid's own top as a floor. That is
  why the crane is a 1.9-deep plate girder at 12.1..14 and the wall pipes hug the roof at 13.2..14:
  at 11.5 and 10 they were 4.5 and 3.6 of clearance over a 7-high catwalk.
- **Props under a covered space are capped by `ceiling - 5.05`.** In the trench (roof at 8) nothing
  standable may exceed 2.95, so the only floor props there are 2.6-high valve bodies; the wall pipe
  runs sit at 6.1 for the same reason. In the boiler room the roof is at **10**, not 8, because the
  boiler is 4 tall. The east control hut is exactly 6 high and deliberately empty.
- **A bridge is placed against the geometry, not by eye.** The north hall bridge is at `y 20..24`
  because the tree's bottom tier is a 2.4-radius cone centred on `y 15` - a bridge over it turned
  the tier into a 3-high platform with 3.5 of headroom. The south bridge is at `y -21..-17` and the
  one prop that used to sit under it was moved rather than the bridge.
- **Cover is authored in layers, not scattered.** Yards get a landmark each (a 5-tank farm with a
  containment bund and a manifold header, a cooling tower with a quench pit, a dock with a truck
  canopy and stacked containers, a distillation column with two ring platforms), plus a gantry
  across each yard so the sightlines are broken at head height and again at 8.
- The four dead corners OUTSIDE the yards are filled with 12-34-high plant - chain-link silhouette,
  unreachable - so the 10-high perimeter walls have something to stand against. Keep them inside the
  `zone sky` box: `worldcheck --perf` warns if a `Mesh.` lands outside it, and brushes sticking out
  would move the sky volume.
- Budget check: `worldcheck <world> --perf`. This map is 318 primitives / 258 brushes / ~323
  estimated draw calls with 20 declared lights (peak 5 in range), against a 500 draw-call and
  24-light budget, and `worldcheck` reports 0 errors / 0 warnings / **0 headroom traps** - keep it
  that way.
- **`worldcheck` has a REACHABILITY pass: a blind corridor is a warning.** It flood-fills the
  player's BOX (1.5 wide, 2.8 tall) on a 1-unit grid from `playerstart` #1, allowing a step up of
  2.0 (walk-up 1.0, or a hop onto a low ledge; a drop is always allowed, which is what keeps the
  test symmetric). Then it traces from every dead-end cell back to the first junction: a
  one-cell-wide passage of **12+ cells that ends nowhere** is reported with both endpoints. That is
  the check that would have caught the sealed trench corner, and it is the only part of the pass
  that WARNS. Unreachable pads/pickups are reported as INFO, because the fill does not model the
  engine's step-up resolution and thirteen of the shipped worlds have pickups on ledges it cannot
  walk to. All 22 worlds are 0 errors / 0 warnings with the pass on.

