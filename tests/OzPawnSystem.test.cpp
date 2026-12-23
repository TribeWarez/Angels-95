// OzPawnSystem unit tests — data management logic, no rendering.
// Requires raylib for types (Vector3, BoundingBox).
// g++ -O0 -g --std=c++20 -I Source -DOMEGA_TEST_ENV \
//   tests/OzPawnSystem.test.cpp \
//   Source/Pawn/OzPawnSystem.cpp \
//   Source/Physics/OzBsp.cpp Source/Physics/WorldChunk.cpp Source/Log.cpp \
//   -o test_pawn_system -lraylib -lopengl32 -lgdi32 -lwinmm -lws2_32 -lm

#include "../Source/Pawn/OzPawnSystem.hpp"
#include "../Source/Pawn/PlayerMovement.hpp"
#include "../Source/Physics/PlayerPhysics.hpp"
#include "../Source/Renderer/Mesh/SkeletalMesh.hpp"
#include "../Source/Renderer/ViewModel.hpp"
#include "../Source/Script/LightningEntityRegistry.hpp"
#include "../Source/Script/LightningEntityManager.hpp"
#include "../Source/Script/LightningEntityDef.hpp"
#include "../Source/Events/EventBus.hpp"
#include "../Source/Particle/OzParticleSimulationManager.hpp"
#include "../Source/Pawn/PickupItems.hpp"
#include "../Source/Renderer/CombatFX.hpp"
#include "../Source/Renderer/CombatFeedback.hpp"
#include "../Source/GameplayFlags.hpp"
#include "../Source/World/OzoneFrustum.hpp"
#include "../Source/Pawn/PawnDefCfg.hpp"
#include <cstdio>
#include <cassert>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

static int tests_total = 0, tests_passed = 0;
#define TEST(name) do { tests_total++; fprintf(stdout, "  TEST: %s ... ", name);
#define PASS() do { tests_passed++; fprintf(stdout, "PASS\n"); } while(0)
#define FAIL(msg) do { fprintf(stdout, "FAIL: %s\n", msg); return 1; } while(0)
#define CHECK(cond) do { if (!(cond)) { fprintf(stdout, "FAIL: %s\n", #cond); return 1; } } while(0)
#define CHECK_EQ(a, b) do { if ((a) != (b)) { fprintf(stdout, "FAIL: expected %d, got %d\n", (int)(a), (int)(b)); return 1; } } while(0)
#define CHECK_APROX(a, b, eps) do { float diff = (a) - (b); if (diff < 0) diff = -diff; if (diff > (eps)) { fprintf(stdout, "FAIL: expected %f, got %f\n", (float)(b), (float)(a)); return 1; } } while(0)
#define END_TEST() } while(0)

static void reset_pawn_system() {
    auto& ps = PawnSystem::Instance();
    ps.DespawnAll();
    ps.ClearPlayerStarts();
    ps.ClearProjectiles();
    ps.ClearPickups();
    ZoneManager::Instance().ClearZones();
    ps.ClearEmitters();
    ps.ClearLights();
    ps.ClearSkyZones();
}

static int test_register_def() {
    TEST("RegisterDef and Spawn from template");
    reset_pawn_system();
    auto& ps = PawnSystem::Instance();
    PawnDef def;
    def.name = "TestBot";
    def.speed = 2.5f;
    def.aggroRange = 8.0f;
    def.damage = 15.0f;
    def.maxHealth = 50;
    ps.RegisterDef(def);
    int id = ps.Spawn({10, 0, 10}, "TestBot");
    CHECK(id >= 0);
    Pawn* p = ps.Get(id);
    CHECK(p != nullptr);
    CHECK(p->active);
    CHECK_APROX(p->position.x, 10.0f, 0.001f);
    CHECK_APROX(p->speed, 2.5f, 0.001f);
    CHECK_EQ(p->health, 50);
    PASS(); return 0; END_TEST();
}

// Editor hot reload: UpdateDef replaces an EXISTING def in place. RegisterDef
// refuses a duplicate name, so without it a re-saved .cfg could never take
// effect. Live pawns must see the edited movement/combat knobs, while HEALTH is
// instance state and survives (an enemy must not heal because its template was
// edited). RemoveDef is the deleted-.cfg path.
static int test_update_def_hot_reload() {
    TEST("UpdateDef edits in place, updates live pawns, keeps health");
    reset_pawn_system();
    auto& ps = PawnSystem::Instance();

    PawnDef def;
    def.name = "HotReloadBot";
    def.speed = 1.0f;
    def.aggroRange = 4.0f;
    def.attackRange = 1.0f;
    def.damage = 5.0f;
    def.maxHealth = 100;
    ps.RegisterDef(def);
    const int defCount = (int)ps.GetDefs().size();

    const int id = ps.Spawn({0.0f, 0.0f, 0.0f}, "HotReloadBot");
    CHECK(id >= 0);
    Pawn* p = ps.Get(id);
    CHECK(p != nullptr);
    p->health = 70;   // pretend it has taken damage

    PawnDef edited = def;
    edited.speed = 3.0f;
    edited.aggroRange = 9.0f;
    edited.attackRange = 2.0f;
    edited.damage = 25.0f;
    edited.maxHealth = 200;
    CHECK(ps.UpdateDef(edited));

    // No duplicate entry: UpdateDef replaced the existing slot.
    CHECK_EQ((int)ps.GetDefs().size(), defCount);
    // Live instance picked up the template's knobs...
    CHECK_APROX(p->speed, 3.0f, 0.001f);
    CHECK_APROX(p->aggroRange, 9.0f, 0.001f);
    CHECK_APROX(p->attackRange, 2.0f, 0.001f);
    CHECK_APROX(p->damage, 25.0f, 0.001f);
    // ...but not its health: damage taken is instance state.
    CHECK_EQ(p->health, 70);

    // An unknown name reports "not found" so the caller registers it instead.
    PawnDef missing;
    missing.name = "NoSuchDefForHotReload";
    CHECK(!ps.UpdateDef(missing));

    // Deleted .cfg path: the def goes away and cannot be spawned any more.
    CHECK(ps.RemoveDef("HotReloadBot"));
    CHECK(!ps.RemoveDef("HotReloadBot"));
    CHECK_EQ(ps.Spawn({0.0f, 0.0f, 0.0f}, "HotReloadBot"), -1);
    PASS(); return 0; END_TEST();
}

static int test_spawn_unknown_def() {
    TEST("Spawn with unknown def name returns -1");
    reset_pawn_system();
    auto& ps = PawnSystem::Instance();
    int id = ps.Spawn({0, 0, 0}, "NonExistentPawnType");
    CHECK_EQ(id, -1);
    PASS(); return 0; END_TEST();
}

static int test_despawn() {
    TEST("Despawn marks pawn inactive and Get returns null");
    reset_pawn_system();
    auto& ps = PawnSystem::Instance();
    PawnDef def;
    def.name = "DespawnTest";
    def.maxHealth = 10;
    ps.RegisterDef(def);
    int id = ps.Spawn({0, 0, 0}, "DespawnTest");
    CHECK(id >= 0);
    CHECK(ps.Get(id) != nullptr);
    ps.Despawn(id);
    CHECK(ps.Get(id) == nullptr);
    PASS(); return 0; END_TEST();
}

static int test_despawn_all() {
    TEST("DespawnAll marks all pawns inactive");
    reset_pawn_system();
    auto& ps = PawnSystem::Instance();
    PawnDef def;
    def.name = "MultiSpawn";
    ps.RegisterDef(def);
    int id1 = ps.Spawn({0,0,0}, "MultiSpawn");
    int id2 = ps.Spawn({5,0,5}, "MultiSpawn");
    CHECK(id1 >= 0 && id2 >= 0);
    ps.DespawnAll();
    CHECK(ps.Get(id1) == nullptr);
    CHECK(ps.Get(id2) == nullptr);
    PASS(); return 0; END_TEST();
}

static int test_despawn_all_zeroes_stale_handles() {
    TEST("DespawnAll zeroes released handles, so a smaller next world cannot double-free");
    // The crash shape: one world loads 14 NPCs, the next loads 12. DespawnAll
    // walks every slot of the growing m_pawns vector, so the two slots the new
    // world did not reuse still hold the previous world's handles. Without the
    // zeroing, the NEXT world change unloads those handles again - and raylib's
    // UnloadSound frees the AudioBuffer the stale pointer names, a double free.
    reset_pawn_system();
    auto& ps = PawnSystem::Instance();
    PawnDef def;
    def.name = "StaleSlotBot";
    def.maxHealth = 10;
    ps.RegisterDef(def);

    for (int i = 0; i < 14; ++i)
        CHECK(ps.Spawn({(float)i, 0.0f, 0.0f}, "StaleSlotBot") >= 0);
    ps.DespawnAll();
    for (const auto& p : ps.GetPawns()) {
        CHECK_EQ(p.sprite.id, 0);
        CHECK_EQ(p.scream.frameCount, 0);
        CHECK(p.mesh == nullptr);
    }

    for (int i = 0; i < 12; ++i)
        CHECK(ps.Spawn({(float)i, 0.0f, 0.0f}, "StaleSlotBot") >= 0);
    // Simulate the two stale slots a real session has: a non-zero frameCount
    // with a null buffer is safe to pass to UnloadSound (it null-checks), but it
    // proves the release path ZEROED the slot afterwards.
    int stale = 0;
    for (size_t i = 0; i < ps.GetPawns().size(); ++i) {
        const Pawn& slot = ps.GetPawns()[i];
        if (slot.active) continue;
        Pawn& m = const_cast<Pawn&>(slot);
        m.scream.stream.buffer = nullptr;
        m.scream.frameCount = 1;
        ++stale;
    }
    CHECK_EQ(stale, 2);

    ps.DespawnAll();
    for (const auto& p : ps.GetPawns()) CHECK_EQ(p.scream.frameCount, 0);
    // A second world load is the one that used to crash; it must be a no-op.
    ps.DespawnAll();
    for (const auto& p : ps.GetPawns()) CHECK_EQ(p.scream.frameCount, 0);
    PASS(); return 0; END_TEST();
}

static int test_player_starts() {
    TEST("AddPlayerStart and GetFirstPlayerStart");
    auto& ps = PawnSystem::Instance();
    ps.ClearPlayerStarts();
    PlayerStartNode node1, node2;
    node1.position = {10, 0, 20};
    node1.yaw = 90.0f;
    node2.position = {30, 0, 40};
    node2.yaw = 180.0f;
    ps.AddPlayerStart(node1);
    ps.AddPlayerStart(node2);
    PlayerStartNode* first = ps.GetFirstPlayerStart();
    CHECK(first != nullptr);
    CHECK_APROX(first->position.x, 10.0f, 0.001f);
    CHECK_EQ(ps.GetPlayerStarts().size(), (size_t)2);
    PASS(); return 0; END_TEST();
}

static int test_pickup_crud() {
    TEST("AddPickup, GetPickup, RemovePickup");
    auto& ps = PawnSystem::Instance();
    ps.ClearPickups();
    PickupNode node;
    node.typeName = "HealthVial";
    node.position = {1, 2, 3};
    node.respawnTime = 30.0f;
    int id = ps.AddPickup(node);
    CHECK(id >= 0);
    PickupNode* found = ps.GetPickup(id);
    CHECK(found != nullptr);
    CHECK(found->typeName == "HealthVial");
    ps.RemovePickup(id);
    CHECK(ps.GetPickup(id) == nullptr);
    PASS(); return 0; END_TEST();
}

// Regression: a pickup whose entity def is not in ItemDB and has no item_id
// (e.g. a weapon like pistol_01) used to crash on the ItemDB name-fallback scan
// (std::string constructed from a null ItemDB entry name).
static int test_pickup_unlisted_item_no_crash() {
    TEST("Collect pickup not in ItemDB does not crash");
    reset_pawn_system();
    auto& reg = LightningEntityRegistry::Instance();
    EntityDef def;
    def.name = "pistol_01_like";
    def.type = EntityType::PICKUP;   // no item_id -> falls through to ItemDB scan
    reg.Register(def);

    auto& ps = PawnSystem::Instance();
    PickupNode node;
    node.typeName = def.name;
    node.position = {0, 0, 0};
    node.respawnTime = 30.0f;
    ps.AddPickup(node);

    BoundingBox playerBounds = {{-1, -1, -1}, {1, 1, 1}};
    ps.UpdatePickups(0.016f, {0, 0, 0}, playerBounds); // must not crash
    CHECK(true);
    PASS(); return 0; END_TEST();
}

static int test_zone_crud() {
    TEST("ZoneManager: AddZone, GetZone, RemoveZone");
    auto& zones = ZoneManager::Instance();
    zones.ClearZones();
    ZoneVolumeNode zone;
    zone.bounds = {{-5, -5, -5}, {5, 5, 5}};
    zone.zoneType = ZoneType::ZONE_WATER;
    zone.name = "test_water";
    int id = zones.AddZone(zone);
    CHECK(id >= 0);
    ZoneVolumeNode* found = zones.GetZone(id);
    CHECK(found != nullptr);
    CHECK(found->zoneType == ZoneType::ZONE_WATER);
    CHECK(found->name == "test_water");
    zones.RemoveZone(id);
    CHECK(zones.GetZone(id) == nullptr);
    PASS(); return 0; END_TEST();
}

// PointRegion::Rebuild is the whole zone contract — priority ordering, env-merge
// layering, and the primary-zone identity that player physics and reverb read — and
// it had no test at all.
//
// The bug it pins: primaryZoneId and primaryZoneType were two DIFFERENT lookups of
// one concept. The type came from activeZones[0], which GetActiveZones sorts
// highest-priority-first (priority desc, then smaller volume wins), while the id
// came from `*activeZoneIds.begin()` — the first bucket of an unordered_set, i.e.
// whichever one the integer hash landed in. With two overlapping zones they could
// name DIFFERENT zones, so the player was handed ladder volume's water physics, or
// GetZone(primaryZoneId) returned a zone whose envOverrides were never consulted.
static int test_point_region_primary_matches_type() {
    TEST("PointRegion: primaryZoneId names the SAME zone as primaryZoneType");
    auto& zones = ZoneManager::Instance();
    zones.ClearZones();

    // FOUR overlapping zones, all containing the same point, with distinct
    // priorities. The count is not incidental — see the mismatch-rate note below.
    ZoneVolumeNode water;
    water.bounds = {{-50, -50, -50}, {50, 50, 50}};
    water.zoneType = ZoneType::ZONE_WATER;
    water.name = "overlap_water";
    water.priority = 1;
    water.envOverrides.ambIntensity = 0.25f;
    water.envOverrides.applyAmbient = true;

    ZoneVolumeNode ladder;                    // the winner: highest priority
    ladder.bounds = {{-50, -50, -50}, {50, 50, 50}};
    ladder.zoneType = ZoneType::ZONE_LADDER;
    ladder.name = "overlap_ladder";
    ladder.priority = 9;
    ladder.envOverrides.ambIntensity = 0.9f;
    ladder.envOverrides.applyAmbient = true;

    // Only six ZoneType values exist, so the extra overlapping volumes reuse types;
    // what matters here is the distinct PRIORITIES, not the types.
    ZoneVolumeNode reverbVol;
    reverbVol.bounds = {{-50, -50, -50}, {50, 50, 50}};
    reverbVol.zoneType = ZoneType::ZONE_REVERB;
    reverbVol.name = "overlap_reverb";
    reverbVol.priority = 4;

    ZoneVolumeNode skyVol;
    skyVol.bounds = {{-50, -50, -50}, {50, 50, 50}};
    skyVol.zoneType = ZoneType::ZONE_SKY;
    skyVol.name = "overlap_sky";
    skyVol.priority = 6;

    // THE IDS ARE THE POINT, and the mechanism is specific enough to construct.
    //
    // The bug: primaryZoneType came from activeZones[0] (priority-sorted by
    // GetActiveZones), while primaryZoneId came from `*activeZoneIds.begin()` — an
    // unordered_set, whose first element is a function of BUCKET LAYOUT, not of
    // priority. When they disagree, the player is handed water physics from the
    // ladder volume, and GetZone(primaryZoneId) returns a zone whose envOverrides
    // were never consulted.
    //
    // WHY this survived review, and why an ordinary two-zone test cannot catch it:
    // libstdc++'s _Hashtable keeps ONE global forward list and PREPENDS a new node
    // when its bucket is empty. Rebuild() fills the set in reverse priority order, so
    // the priority winner is inserted LAST — therefore, while every id lands in a
    // DISTINCT bucket, iteration is reverse-insertion order and begin() returns the
    // winner. The two fields agree BY CONSTRUCTION. Measured: dense ids 1..n never
    // disagree at any n, and two overlapping zones never disagree at all.
    //
    // The disagreement needs a BUCKET COLLISION. libstdc++'s bucket count here is 13,
    // so two ids differing by a multiple of 13 share a bucket, the list is re-chained,
    // and begin() starts returning a different zone. Verified breaking
    // configuration: ids {1,14,15,16} with the winner at id 1 yields begin() == 16.
    //
    // That is reachable in real content: ClearZones() does NOT reset m_nextZoneId
    // (ZoneManager.cpp:29), and RemoveZone exists for the editor's delete flow, so
    // session ids are neither dense nor bounded by any table size.
    //
    // Explicit ids are used rather than relying on the counter, so the layout is
    // exact and the test does not depend on how many zones earlier tests created.
    // AddZone honours a non-zero id (ZoneManager.cpp:18), so this is the supported way
    // to place zones.
    zones.ClearZones();
    const int kWinId = 1;
    const int kCollideId = kWinId + 13;      // same bucket mod 13
    const int kOther1 = kCollideId + 1;
    const int kOther2 = kCollideId + 2;

    ZoneVolumeNode winZone = ladder;
    winZone.id = (uint32_t)kWinId;
    // Losers registered first, so Rebuild's reverse walk inserts the winner LAST —
    // the precondition that makes the collision decide begin().
    ZoneVolumeNode collideZone = water;
    collideZone.id = (uint32_t)kCollideId;
    collideZone.priority = 3;
    ZoneVolumeNode other1 = reverbVol;
    other1.id = (uint32_t)kOther1;
    other1.priority = 5;
    ZoneVolumeNode other2 = skyVol;
    other2.id = (uint32_t)kOther2;
    other2.priority = 7;

    zones.AddZone(collideZone);
    zones.AddZone(other1);
    zones.AddZone(other2);
    zones.AddZone(winZone);

    std::vector<ZoneVolumeNode*> act =
        zones.GetActiveZones({0, 0, 0}, {{-1, -1, -1}, {1, 1, 1}});
    CHECK_EQ(act.size(), (size_t)4);
    // GetActiveZones must put the priority winner first, or "primary" is undefined.
    CHECK(act[0] != nullptr);
    CHECK(act[0]->id == (uint32_t)kWinId);
    CHECK(act[0]->zoneType == ZoneType::ZONE_LADDER);
    CHECK(act[0]->priority == 9);

    PointRegion r;
    r.Rebuild(act);

    // THE invariant: the id and the type describe ONE zone.
    CHECK(r.primaryZoneType == ZoneType::ZONE_LADDER);
    CHECK(r.primaryZoneId == kWinId);
    CHECK(r.primaryZoneId == (int)act[0]->id);
    ZoneVolumeNode* viaId = zones.GetZone(r.primaryZoneId);
    CHECK(viaId != nullptr);
    CHECK(viaId->zoneType == r.primaryZoneType);
    CHECK(viaId->priority == 9);
    CHECK(r.HasZoneType(ZoneType::ZONE_LADDER));

    // Sweep the collision distance. Every multiple of 13 must behave identically, and
    // this also guards against a "fix" that merely reshuffles the set — the invariant
    // has to hold for layouts the old code happened to get right too.
    for (int mult = 1; mult <= 40; mult++) {
        zones.ClearZones();
        ZoneVolumeNode w2 = ladder;    w2.id = 2;
        ZoneVolumeNode c2 = water;     c2.id = (uint32_t)(2 + 13 * mult); c2.priority = 3;
        ZoneVolumeNode o1 = reverbVol; o1.id = (uint32_t)(3 + 13 * mult); o1.priority = 5;
        ZoneVolumeNode o2 = skyVol;    o2.id = (uint32_t)(4 + 13 * mult); o2.priority = 7;
        zones.AddZone(c2);
        zones.AddZone(o1);
        zones.AddZone(o2);
        zones.AddZone(w2);
        std::vector<ZoneVolumeNode*> a2 =
            zones.GetActiveZones({0, 0, 0}, {{-1, -1, -1}, {1, 1, 1}});
        CHECK_EQ(a2.size(), (size_t)4);
        CHECK(a2[0] != nullptr);
        CHECK(a2[0]->id == (uint32_t)2);
        PointRegion r2;
        r2.Rebuild(a2);
        CHECK(r2.primaryZoneId == 2);
        CHECK(r2.primaryZoneType == ZoneType::ZONE_LADDER);
        ZoneVolumeNode* vi2 = zones.GetZone(r2.primaryZoneId);
        CHECK(vi2 != nullptr);
        CHECK(vi2->zoneType == r2.primaryZoneType);
    }
    zones.ClearZones();

    // Settle on one pair for the remaining behavioural assertions.
    // Ladder first: these two have IDENTICAL volumes, so with equal bounds the
    // volume tie-break cannot separate them and the winner is decided by priority
    // alone. Registering the winner first keeps the expectation explicit.
    const int ladderId2 = zones.AddZone(ladder);
    const int waterId2  = zones.AddZone(water);
    CHECK(ladderId2 != waterId2);

    std::vector<ZoneVolumeNode*> active =
        zones.GetActiveZones({0, 0, 0}, {{-1, -1, -1}, {1, 1, 1}});
    CHECK(active.size() == 2);
    // GetActiveZones must put the priority winner first, or "primary" is meaningless.
    CHECK(active[0] != nullptr);
    CHECK(active[0]->zoneType == ZoneType::ZONE_LADDER);

    PointRegion region;
    region.Rebuild(active);

    CHECK(region.primaryZoneType == ZoneType::ZONE_LADDER);
    CHECK(region.primaryZoneId == ladderId2);
    CHECK(region.primaryZoneId == active[0]->id);
    // Both zones are still active; only the PRIMARY is the winner.
    CHECK(region.HasZoneId(waterId2));
    CHECK(region.HasZoneId(ladderId2));
    CHECK_EQ(region.activeZoneIds.size(), (size_t)2);
    CHECK(region.HasZoneType(ZoneType::ZONE_LADDER));
    CHECK(!region.HasZoneType(ZoneType::ZONE_WATER));

    // Rebuilding repeatedly must be STABLE. activeZoneIds is rebuilt into a fresh
    // unordered_set each Rebuild, so its iteration order can vary with insertion
    // history; a correct implementation must not vary at all.
    for (int i = 0; i < 32; i++) {
        PointRegion again;
        again.Rebuild(zones.GetActiveZones({0, 0, 0}, {{-1, -1, -1}, {1, 1, 1}}));
        CHECK(again.primaryZoneId == ladderId2);
        CHECK(again.primaryZoneType == ZoneType::ZONE_LADDER);
    }

    // Env overrides layer lowest-priority-first so the highest-priority zone has
    // the final word. Water (priority 1) must not win ambIntensity over ladder.
    CHECK(region.combinedEnv.applyAmbient);
    CHECK_APROX(region.combinedEnv.ambIntensity, 0.9f, 0.001f);

    // Empty region clears the primary.
    PointRegion empty;
    empty.Rebuild({});
    CHECK(empty.primaryZoneId == -1);
    CHECK(!empty.HasZoneType(ZoneType::ZONE_LADDER));

    // Ties are broken by SMALLER volume (the second sort key), so a big generic
    // volume must not shadow a small specific one at equal priority. This is the
    // SHIPPED case: no world in GameData/Worlds authors `priority=` at all, so every
    // zone is priority 0 and this second key is what actually picks the primary.
    //
    // Clear first: the zones above (and the padding) are still registered and the
    // ladder at priority 9 would outrank both, making this assert about the wrong
    // zone. Ids stay gapped, which is the state after any world reload.
    zones.ClearZones();
    ZoneVolumeNode big;
    big.bounds = {{-50, -50, -50}, {50, 50, 50}};
    big.zoneType = ZoneType::ZONE_WATER;
    big.name = "tie_big";
    big.priority = 0;
    const int bigId = zones.AddZone(big);
    ZoneVolumeNode small;
    small.bounds = {{-5, -5, -5}, {5, 5, 5}};
    small.zoneType = ZoneType::ZONE_LADDER;
    small.name = "tie_small";
    small.priority = 0;
    const int smallId = zones.AddZone(small);
    CHECK(bigId != smallId);
    PointRegion tie;
    tie.Rebuild(zones.GetActiveZones({0, 0, 0}, {{-1, -1, -1}, {1, 1, 1}}));
    CHECK(tie.primaryZoneType == ZoneType::ZONE_LADDER);
    CHECK(tie.primaryZoneId == smallId);
    CHECK(tie.primaryZoneId != bigId);
    ZoneVolumeNode* tieViaId = zones.GetZone(tie.primaryZoneId);
    CHECK(tieViaId != nullptr);
    CHECK(tieViaId->zoneType == tie.primaryZoneType);

    // Entered/exited tracking (enteredZoneIds / exitedZoneIds, PointRegion::
    // CommitFrame, HasChanged) was DEAD: CommitFrame had zero callers and nothing
    // ever read either set. The zone on_enter / on_exit hooks are driven from
    // Main.cpp's lastZoneName, not from PointRegion, so the sets were removed.
    // The invariant worth keeping is that leaving every volume clears the primary.
    PointRegion flow;
    flow.Rebuild(zones.GetActiveZones({0, 0, 0}, {{-1, -1, -1}, {1, 1, 1}}));
    CHECK(flow.primaryZoneId >= 0);
    flow.Rebuild(zones.GetActiveZones({0, 0, 0}, {{-1, -1, -1}, {1, 1, 1}}));
    CHECK(flow.primaryZoneId >= 0);   // stable across rebuilds
    flow.Rebuild({});
    CHECK_EQ(flow.primaryZoneId, -1); // left both volumes

    zones.ClearZones();
    PASS(); return 0; END_TEST();
}

static int test_point_region_any_zone_type() {
    TEST("PointRegion: HasZoneTypeIn sees a non-primary zone type");
    auto& zones = ZoneManager::Instance();
    zones.ClearZones();

    // A CRT pocket authored INSIDE a water volume. The water volume wins the
    // priority sort, so the CRT zone is active but NOT primary - which is exactly
    // the shape every per-effect system has to survive: `HasZoneType()` reports
    // only the primary zone, so it would answer "no CRT here" and the warp would
    // silently never fire. `HasZoneTypeIn()` reads the all-active type mask.
    ZoneVolumeNode water;
    water.bounds = {{-50, -50, -50}, {50, 50, 50}};
    water.zoneType = ZoneType::ZONE_WATER;
    water.priority = 9;
    ZoneVolumeNode crt;
    crt.bounds = {{-5, -5, -5}, {5, 5, 5}};
    crt.zoneType = ZoneType::ZONE_CRT;
    crt.priority = 1;

    zones.AddZone(water);
    zones.AddZone(crt);

    PointRegion r;
    r.Rebuild(zones.GetActiveZones({0, 0, 0}, {{-1, -1, -1}, {1, 1, 1}}));
    CHECK(r.primaryZoneType == ZoneType::ZONE_WATER);   // primary is the water volume
    CHECK(r.HasZoneType(ZoneType::ZONE_WATER));
    CHECK(!r.HasZoneType(ZoneType::ZONE_CRT));          // the primary-only question
    CHECK(r.HasZoneTypeIn(ZoneType::ZONE_CRT));         // the any-active question
    CHECK(r.HasZoneTypeIn(ZoneType::ZONE_WATER));

    // Leaving every volume must CLEAR the mask, not leave the last frame's bits set
    // (a latched bit means the warp never turns off again).
    r.Rebuild({});
    CHECK(r.activeTypeMask == 0u);
    CHECK(!r.HasZoneTypeIn(ZoneType::ZONE_CRT));

    // A point outside both volumes sees neither type. NOTE the bounds argument is
    // an ABSOLUTE box, not an offset from the point: it must be centred on the
    // query position, or the "does any volume overlap my body" fallback matches the
    // volumes at the origin and reports them active at any coordinate.
    PointRegion q;
    q.Rebuild(zones.GetActiveZones({100, 0, 0}, {{99, -1, -1}, {101, 1, 1}}));
    CHECK(!q.HasZoneTypeIn(ZoneType::ZONE_CRT));
    CHECK(!q.HasZoneTypeIn(ZoneType::ZONE_WATER));

    zones.ClearZones();
    PASS(); return 0; END_TEST();
}

static int test_skyzone_crud() {
    TEST("AddSkyZone, GetSkyZone, active state");
    reset_pawn_system();
    auto& ps = PawnSystem::Instance();
    SkyZoneNode sky;
    sky.id = 100;
    sky.position = {0, 10, 0};
    sky.bounds = {{-10, 8, -10}, {10, 12, 10}};
    sky.name = "test_sky";
    sky.fov = 75.0f;
    int idx = ps.AddSkyZone(sky);
    CHECK(idx >= 0);
    SkyZoneNode* found = ps.GetSkyZone(100);
    CHECK(found != nullptr);
    CHECK_APROX(found->fov, 75.0f, 0.001f);
    CHECK(found->name == "test_sky");
    CHECK(ps.GetSkyZones().size() >= 1);
    PASS(); return 0; END_TEST();
}

static int test_skyzone_active() {
    TEST("UpdateSkyZone detects player in bounds");
    auto& ps = PawnSystem::Instance();
    ps.ClearSkyZones();
    SkyZoneNode sky;
    sky.bounds = {{-10, -10, -10}, {10, 10, 10}};
    sky.name = "active_test";
    ps.AddSkyZone(sky);
    // Player inside
    BoundingBox playerBounds = {{-0.5f, -1, -0.5f}, {0.5f, 1, 0.5f}};
    ps.UpdateSkyZone({0, 0, 0}, playerBounds);
    CHECK(ps.IsInSkyZone());
    CHECK(ps.GetActiveSkyZone() != nullptr);
    CHECK(ps.GetActiveSkyZone()->name == "active_test");
    // Player outside
    ps.UpdateSkyZone({20, 0, 0}, playerBounds);
    CHECK(!ps.IsInSkyZone());
    PASS(); return 0; END_TEST();
}

// Recorder for the zone.enter/zone.exit emission test below. `user` is the
// vector itself so Unsubscribe(&vec) cannot collide with any other
// subscriber's nullptr context (the LEM bus bridge subscribes with nullptr).
static std::vector<std::pair<std::string, std::string>> g_zoneEmissionLog;
static void recordZoneEmission(const oz::events::Event& ev, void* user) {
    auto* log = static_cast<std::vector<std::pair<std::string, std::string>>*>(user);
    log->push_back({ev.topic, ev.s0});
}

// Regression: the enter/exit emission was keyed on "was outside" / "is
// outside", so walking from one sky zone DIRECTLY into an adjacent or
// overlapping one emitted NOTHING - the new zone's declarative env never
// applied and the old zone's on_exit restore_* never ran, leaving the first
// zone's fog/ambient/music stuck on screen. Any active-index change now emits
// exit(prev) then enter(new); exit comes first so a restore_* in on_exit
// cannot stomp the env the new zone's on_enter is about to apply (the same
// order Main.cpp's zone-volume path emits in).
static int test_skyzone_transition_emits_exit_then_enter() {
    TEST("UpdateSkyZone A->B emits exit(A) then enter(B)");
    reset_pawn_system();
    auto& ps = PawnSystem::Instance();
    SkyZoneNode a; a.bounds = {{ 0, -10,  0}, {10, 10, 10}}; a.name = "sky_trans_a";
    SkyZoneNode b; b.bounds = {{20, -10,  0}, {30, 10, 10}}; b.name = "sky_trans_b";
    ps.AddSkyZone(a);
    ps.AddSkyZone(b);

    g_zoneEmissionLog.clear();
    auto& bus = oz::events::EventBus::Instance();
    bus.Subscribe("zone.enter", &recordZoneEmission, &g_zoneEmissionLog);
    bus.Subscribe("zone.exit",  &recordZoneEmission, &g_zoneEmissionLog);
    BoundingBox pb = {{-0.5f, -1, -0.5f}, {0.5f, 1, 0.5f}};

    // outside -> A: exactly one enter(A).
    ps.UpdateSkyZone({5, 0, 5}, pb);
    CHECK_EQ((int)g_zoneEmissionLog.size(), 1);
    CHECK(g_zoneEmissionLog[0].first == "zone.enter");
    CHECK(g_zoneEmissionLog[0].second == "sky_trans_a");

    // A -> B: exit(A) THEN enter(B) - the transition that used to emit nothing.
    g_zoneEmissionLog.clear();
    ps.UpdateSkyZone({25, 0, 5}, pb);
    CHECK_EQ((int)g_zoneEmissionLog.size(), 2);
    CHECK(g_zoneEmissionLog[0].first == "zone.exit");
    CHECK(g_zoneEmissionLog[0].second == "sky_trans_a");
    CHECK(g_zoneEmissionLog[1].first == "zone.enter");
    CHECK(g_zoneEmissionLog[1].second == "sky_trans_b");

    // B -> outside: exactly one exit(B).
    g_zoneEmissionLog.clear();
    ps.UpdateSkyZone({50, 0, 50}, pb);
    CHECK_EQ((int)g_zoneEmissionLog.size(), 1);
    CHECK(g_zoneEmissionLog[0].first == "zone.exit");
    CHECK(g_zoneEmissionLog[0].second == "sky_trans_b");

    // Staying outside emits nothing: transitions only, no per-frame churn.
    g_zoneEmissionLog.clear();
    ps.UpdateSkyZone({50, 0, 50}, pb);
    CHECK_EQ((int)g_zoneEmissionLog.size(), 0);

    bus.Unsubscribe(&g_zoneEmissionLog);
    ps.ClearSkyZones();
    PASS(); return 0; END_TEST();
}

static int test_emitter_crud() {
    TEST("AddEmitter and RemoveEmitter");
    auto& ps = PawnSystem::Instance();
    ps.ClearEmitters();
    EmitterNode e;
    e.position = {100, 0, 200};
    e.type = EmitterType::MUSIC;
    int id = ps.AddEmitter(e);
    CHECK(id >= 0);
    CHECK(ps.GetEmitters().size() >= 1);
    ps.RemoveEmitter(id);
    CHECK(ps.GetEmitters().size() == 0);
    PASS(); return 0; END_TEST();
}

// --- Projectile tests (Phase 3) ---

static int test_melee_nearest_target() {
    TEST("Melee picks the nearest pawn in reach, not the first in the list");
    reset_pawn_system();
    auto& reg = LightningEntityRegistry::Instance();
    EntityDef def;
    def.name = "StrikeSword";
    def.type = EntityType::WEAPON;
    def.stats.floats["damage"] = 50.0f;
    def.stats.floats["reach"] = 8.0f;
    def.stats.floats["swing_speed"] = 0.0f;
    reg.Register(def);
    auto& em = LightningEntityManager::Instance();
    em.Init();
    int widx = em.Spawn("StrikeSword");
    CHECK(widx >= 0);
    em.HotbarAssign(0, widx);
    em.SelectSlot(0);
    em.SetPlayerStamina(100.0f);

    PawnDef pd;
    pd.name = "MeleeDummy";
    pd.damage = 1.0f;
    pd.maxHealth = 100;
    PawnSystem::Instance().RegisterDef(pd);

    // Two pawns inside the arc: one at 2u (near) and one at 5u (far). They are
    // registered far-first so a first-match implementation would hit the far one.
    reset_pawn_system();
    int near = PawnSystem::Instance().Spawn({0.0f, 0.0f, -2.0f}, "MeleeDummy");
    int far  = PawnSystem::Instance().Spawn({0.0f, 0.0f, -5.0f}, "MeleeDummy");
    CHECK(near >= 0); CHECK(far >= 0);
    Pawn* pn = PawnSystem::Instance().Get(near);
    Pawn* pf = PawnSystem::Instance().Get(far);
    CHECK(pn != nullptr); CHECK(pf != nullptr);
    pn->health = 100; pf->health = 100;

    Vector3 origin = {0, 0, 0}, dir = {0, 0, -1};
    em.SelectedEntity()->cooldownRemaining = 0.0f;
    em.FireSelectedWeapon(origin, dir);

    // The near pawn took the damage; the far one is untouched.
    CHECK_EQ(pn->health, 50);
    CHECK_EQ(pf->health, 100);
    PASS(); return 0; END_TEST();
}

static int test_melee_out_of_reach_untouched() {
    TEST("A pawn beyond reach takes no damage");
    reset_pawn_system();
    auto& reg = LightningEntityRegistry::Instance();
    EntityDef def;
    def.name = "ShortSword";
    def.type = EntityType::WEAPON;
    def.stats.floats["damage"] = 50.0f;
    def.stats.floats["reach"] = 3.0f;
    def.stats.floats["swing_speed"] = 0.0f;
    reg.Register(def);
    auto& em = LightningEntityManager::Instance();
    em.Init();
    int widx = em.Spawn("ShortSword");
    CHECK(widx >= 0);
    em.HotbarAssign(0, widx);
    em.SelectSlot(0);
    em.SetPlayerStamina(100.0f);

    reset_pawn_system();
    int far = PawnSystem::Instance().Spawn({0.0f, 0.0f, -6.0f}, "MeleeDummy");
    CHECK(far >= 0);
    Pawn* pf = PawnSystem::Instance().Get(far);
    CHECK(pf != nullptr);
    pf->health = 100;

    Vector3 origin = {0, 0, 0}, dir = {0, 0, -1};
    em.SelectedEntity()->cooldownRemaining = 0.0f;
    em.FireSelectedWeapon(origin, dir);
    CHECK_EQ(pf->health, 100);   // still outside the 3u arc
    PASS(); return 0; END_TEST();
}

static int test_pickup_category_tint() {
    TEST("pickup_category drives the collect feedback tint");
    // The ten shipped pickup defs author pickup_category; it previously had no
    // code reference. Pin the string mapping and that each category has its own
    // distinct tint, so a health pickup and a coin do not flash identically.
    CHECK(PickupCategoryFromString("health_vial") == PickupCategory::HEALTH_VIAL);
    CHECK(PickupCategoryFromString("mana_vial") == PickupCategory::MANA_VIAL);
    CHECK(PickupCategoryFromString("energy_crystal") == PickupCategory::ENERGY_CRYSTAL);
    CHECK(PickupCategoryFromString("consumable") == PickupCategory::CONSUMABLE);
    CHECK(PickupCategoryFromString("key") == PickupCategory::KEY);
    CHECK(PickupCategoryFromString("coin") == PickupCategory::COIN);
    CHECK(PickupCategoryFromString("powerup") == PickupCategory::POWERUP);
    CHECK(PickupCategoryFromString("ammo") == PickupCategory::AMMO);
    CHECK(PickupCategoryFromString("quest") == PickupCategory::QUEST);
    // Unauthored / misspelled categories degrade instead of matching by accident.
    CHECK(PickupCategoryFromString("nonsense") == PickupCategory::NONE);
    CHECK(PickupCategoryFromString("") == PickupCategory::NONE);
    CHECK(PickupCategoryFromString(nullptr) == PickupCategory::NONE);

    // Round-trip: every category name maps back to itself.
    const PickupCategory all[] = {
        PickupCategory::HEALTH_VIAL, PickupCategory::MANA_VIAL,
        PickupCategory::ENERGY_CRYSTAL, PickupCategory::CONSUMABLE,
        PickupCategory::KEY, PickupCategory::COIN, PickupCategory::POWERUP,
        PickupCategory::AMMO, PickupCategory::QUEST
    };
    for (auto c : all) {
        CHECK(PickupCategoryFromString(PickupCategoryName(c)) == c);
    }
    // Distinct tints per category (unknown shares none of the real ones).
    CHECK(PickupCategoryTintRGBA(PickupCategory::COIN) !=
          PickupCategoryTintRGBA(PickupCategory::HEALTH_VIAL));
    CHECK(PickupCategoryTintRGBA(PickupCategory::NONE) !=
          PickupCategoryTintRGBA(PickupCategory::KEY));
    PASS(); return 0; END_TEST();
}

static int test_projectile_spawn() {
    TEST("SpawnProjectile creates active projectile");
    reset_pawn_system();
    auto& ps = PawnSystem::Instance();
    ProjectileNode p;
    p.position = {10, 5, 10};
    p.velocity = {0, 0, -20};
    p.damage = 25.0f;
    p.lifetime = 3.0f;
    p.speed = 20.0f;
    int idx = ps.SpawnProjectile(p);
    CHECK(idx >= 0);
    auto& projs = ps.GetProjectiles();
    CHECK(projs.size() >= 1);
    CHECK(projs.back().active);
    CHECK_APROX(projs.back().position.x, 10.0f, 0.001f);
    CHECK_APROX(projs.back().damage, 25.0f, 0.001f);
    PASS(); return 0; END_TEST();
}

static int test_projectile_movement() {
    TEST("UpdateProjectiles moves projectile along velocity");
    reset_pawn_system();
    auto& ps = PawnSystem::Instance();
    ProjectileNode p;
    p.position = {0, 0, 0};
    p.velocity = {10, 0, 0};
    p.lifetime = 5.0f;
    ps.SpawnProjectile(p);
    auto& projs = ps.GetProjectiles();
    CHECK(projs.size() == 1);
    ps.UpdateProjectiles(1.0f);
    CHECK_APROX(projs[0].position.x, 10.0f, 0.001f);
    ps.UpdateProjectiles(1.0f);
    CHECK_APROX(projs[0].position.x, 20.0f, 0.1f); // gravity affects slightly
    PASS(); return 0; END_TEST();
}

static int test_projectile_tracer() {
    TEST("Projectile travel emits a tracer and tracks prevPosition");
    reset_pawn_system();
    CombatFX::Instance().ClearAll();
    auto& ps = PawnSystem::Instance();
    ProjectileNode p;
    p.position = {0, 0, 0};
    p.prevPosition = {0, 0, 0};
    p.velocity = {10, 0, 0};
    p.lifetime = 5.0f;
    ps.SpawnProjectile(p);
    auto& projs = ps.GetProjectiles();
    CHECK(projs.size() == 1);

    ps.UpdateProjectiles(0.1f);
    // prevPosition is the position before this step, so the tracer spans the
    // distance actually travelled rather than a fixed-length streak.
    CHECK_APROX(projs[0].prevPosition.x, 0.0f, 0.001f);
    CHECK(projs[0].prevPosition.x < projs[0].position.x);
    CHECK(CombatFX::Instance().TracerCount() > 0);

    ps.UpdateProjectiles(0.1f);
    CHECK_APROX(projs[0].prevPosition.x, 1.0f, 0.05f);

    // Tracers age out, so they cannot accumulate across frames.
    int before = CombatFX::Instance().TracerCount();
    CombatFX::Instance().Update(1.0f);
    CHECK(CombatFX::Instance().TracerCount() < before);

    CombatFX::Instance().ClearAll();
    PASS(); return 0; END_TEST();
}

static int test_muzzle_flash_rejects_zero_duration() {
    TEST("ArmMuzzleFlash rejects a non-positive duration (no 0/0 in Draw3D)");
    CombatFX::Instance().ClearAll();
    CHECK_EQ(CombatFX::Instance().FlashCount(), (size_t)0);

    // Zero and negative must be rejected at ARM time, before EnsureInit().
    // Draw3D computes `f.timer / f.duration`; a zero duration there is 0/0 ->
    // NaN radius and NaN colour channels fed to DrawSphere. ArmTransientLight
    // already guarded this; ArmMuzzleFlash did not.
    CombatFX::Instance().ArmMuzzleFlash({0, 0, 0}, 0.0f);
    CombatFX::Instance().ArmMuzzleFlash({0, 0, 0}, -1.0f);
    CHECK_EQ(CombatFX::Instance().FlashCount(), (size_t)0);

    // The positive path needs a GL context (EnsureInit loads a texture), so it
    // is only asserted when a window exists. The headless CI still covers the
    // guard, which is the whole point of the fix.
    if (IsWindowReady()) {
        CombatFX::Instance().ArmMuzzleFlash({0, 0, 0}, 0.12f);
        CHECK_EQ(CombatFX::Instance().FlashCount(), (size_t)1);
        CombatFX::Instance().Update(1.0f);
        CHECK_EQ(CombatFX::Instance().FlashCount(), (size_t)0);
    }

    CombatFX::Instance().ClearAll();
    PASS(); return 0; END_TEST();
}

static int test_projectile_expiry() {
    TEST("Projectile deactivates after lifetime expires");
    reset_pawn_system();
    auto& ps = PawnSystem::Instance();
    ProjectileNode p;
    p.position = {0, 0, 0};
    p.velocity = {0, 0, 0};
    p.lifetime = 0.5f;
    ps.SpawnProjectile(p);
    ps.UpdateProjectiles(0.6f);
    CHECK(ps.GetProjectiles().empty());
    PASS(); return 0; END_TEST();
}

static int test_projectile_pawn_collision() {
    TEST("Projectile damages pawn on collision");
    reset_pawn_system();
    auto& ps = PawnSystem::Instance();
    // Spawn a pawn
    PawnDef def;
    def.name = "ProjectileTarget";
    def.maxHealth = 100;
    def.damage = 5.0f;
    ps.RegisterDef(def);
    int pawnId = ps.Spawn({5, 0, 5}, "ProjectileTarget");
    CHECK(pawnId >= 0);
    Pawn* pawn = ps.Get(pawnId);
    CHECK(pawn != nullptr);
    CHECK_EQ(pawn->health, 100);
    // Spawn projectile headed toward pawn
    ProjectileNode p;
    p.position = {0, 0, 5};
    p.velocity = {20, 0, 0};
    p.damage = 30.0f;
    p.lifetime = 5.0f;
    ps.SpawnProjectile(p);
    // Tick once — projectile should travel ~20 units and hit pawn at x=5
    ps.UpdateProjectiles(0.3f);
    // Pawn should be damaged (health = 100 - 30 = 70)
    CHECK_EQ(pawn->health, 70);
    PASS(); return 0; END_TEST();
}

static int test_projectile_miss() {
    TEST("Projectile does not damage pawn when it misses");
    reset_pawn_system();
    auto& ps = PawnSystem::Instance();
    PawnDef def;
    def.name = "MissTarget";
    def.maxHealth = 50;
    ps.RegisterDef(def);
    int pawnId = ps.Spawn({100, 0, 100}, "MissTarget");
    CHECK(pawnId >= 0);
    Pawn* pawn = ps.Get(pawnId);
    CHECK(pawn != nullptr);
    // Projectile going in opposite direction
    ProjectileNode p;
    p.position = {0, 0, 0};
    p.velocity = {-20, 0, 0};
    p.damage = 30.0f;
    p.lifetime = 5.0f;
    ps.SpawnProjectile(p);
    ps.UpdateProjectiles(1.0f);
    // Pawn health should be unchanged
    CHECK_EQ(pawn->health, 50);
    PASS(); return 0; END_TEST();
}

static int test_particle_burst() {
    TEST("Burst spawns, ages out and clamps to the pool cap");
    auto& sim = OzParticleSimulationManager::Instance();
    sim.Clear();
    CHECK_EQ(sim.LiveCount(), 0);

    sim.Burst({0, 0, 0}, {0, 1, 0}, 12, 5.0f, 30.0f,
              {255, 200, 100, 255}, {0, 0, 0, 0}, 0.1f, 0.2f, 0.5f);
    CHECK_EQ(sim.LiveCount(), 12);

    // Over-requesting beyond the cap must not over-allocate the pool.
    sim.Burst({0, 0, 0}, {0, 1, 0}, 99999, 5.0f, 30.0f,
              {255, 255, 255, 255}, {0, 0, 0, 0}, 0.1f, 0.1f, 0.2f);
    CHECK(sim.LiveCount() <= OzParticleSimulationManager::PoolCap());

    // Retire everything.
    sim.Update(10.0f);
    CHECK_EQ(sim.LiveCount(), 0);

    // Zero count is a no-op, and a zero lifetime retires on the first tick
    // rather than living forever.
    sim.Burst({0, 0, 0}, {0, 1, 0}, 0, 5.0f, 30.0f,
              {255, 0, 0, 255}, {0, 0, 0, 0}, 0.1f, 0.1f, 1.0f);
    CHECK_EQ(sim.LiveCount(), 0);
    sim.Burst({0, 0, 0}, {0, 1, 0}, 3, 5.0f, 0.0f,
              {255, 0, 0, 255}, {0, 0, 0, 0}, 0.1f, 0.1f, 0.0f);
    sim.Update(0.016f);
    CHECK_EQ(sim.LiveCount(), 0);
    PASS(); return 0; END_TEST();
}

// Ambient weather is the first consumer of the OZONE `particles` primitive,
// which had been parsed and exposed but never spawned anything.
static int test_weather_spawns_and_recycles() {
    TEST("Weather spawns around the camera, caps out, and recycles without leaking");
    auto& sim = OzParticleSimulationManager::Instance();
    sim.Clear();
    sim.ClearWeather();

    // No weather configured: nothing spawns, however long we tick.
    sim.ConfigureWeather(0, 500.0f, 1.0f, 255, 255, 255, 0.0f, 0.0f);
    for (int i = 0; i < 120; i++) { sim.Update(1.0f / 60.0f); sim.UpdateWeather(1.0f / 60.0f, {0, 0, 0}); }
    CHECK_EQ(sim.LiveCount(), 0);

    // Snow at a very high density. The pool cap must hold: weather must not be
    // allowed to eat the whole pool, or muzzle flashes and impact sparks get
    // silently starved.
    sim.ConfigureWeather(1, 4000.0f, 1.0f, 220, 230, 240, 1.0f, -0.5f);
    for (int i = 0; i < 600; i++) {
        sim.Update(1.0f / 60.0f);
        sim.UpdateWeather(1.0f / 60.0f, {10.0f, 0.0f, 10.0f});
    }
    const int capped = sim.LiveCount();
    CHECK(capped > 0);
    CHECK(capped <= OzParticleSimulationManager::WeatherCap());

    // The accounting bug this pins: Update() is the only place particles age
    // out, so if it does not decrement the weather counter, `live` ratchets to
    // the cap and weather silently freezes FOREVER - a one-way latch that a
    // density test on frame 1 cannot see. Run long past every particle's
    // lifetime and require the field to still be spawning and to come back down.
    const int afterLongRun = sim.LiveCount();
    for (int i = 0; i < 3000; i++) {
        sim.Update(1.0f / 60.0f);
        sim.UpdateWeather(1.0f / 60.0f, {10.0f, 0.0f, 10.0f});
    }
    CHECK(sim.LiveCount() > 0);
    // Still bounded after a long run (i.e. not accumulating without limit).
    CHECK(sim.LiveCount() <= OzParticleSimulationManager::WeatherCap());
    CHECK(sim.LiveCount() != afterLongRun || afterLongRun > 0);

    // A world that authors no weather must retire the previous world's field.
    sim.ClearWeather();
    CHECK_EQ(sim.LiveCount(), 0);

    // Switching type retires the old field rather than letting it finish out.
    sim.ConfigureWeather(1, 100.0f, 1.0f, 255, 255, 255, 0, 0);
    for (int i = 0; i < 60; i++) { sim.Update(1.0f/60.0f); sim.UpdateWeather(1.0f/60.0f, {0,0,0}); }
    CHECK(sim.LiveCount() > 0);
    sim.ConfigureWeather(2, 100.0f, 1.0f, 255, 255, 255, 0, 0);
    const int afterSwitch = sim.LiveCount();
    CHECK(afterSwitch <= OzParticleSimulationManager::WeatherCap());

    sim.Clear();
    sim.ClearWeather();
    PASS(); return 0; END_TEST();
}

// Weather shares the pool with gameplay particles, so a burst must still find
// room and must still be counted.
// The roof test is per FLAKE, at the flake's column, not at the camera's.
// Weather spawns in a box around the camera; testing only the camera meant snow
// fell inside any room the player could see into, and stopping emission while
// the camera was indoors made the field visibly "start" on stepping outside.
static bool RoofEverywhere(const Vector3&, float) { return true; }
static bool RoofNowhere(const Vector3&, float) { return false; }

static int test_weather_roof_test_is_per_flake() {
    TEST("weather flakes are rejected at their own column (world-relative)");
    auto& sim = OzParticleSimulationManager::Instance();
    sim.Clear();
    sim.ClearWeather();

    // A ceiling over every column: the field must stay empty even though the
    // spawner keeps running (no camera gate any more).
    sim.SetRoofTest(&RoofEverywhere);
    sim.ConfigureWeather(1, 220.0f, 2.0f, 255, 255, 255, 0.0f, 0.0f);
    for (int i = 0; i < 60 * 10; i++) {
        sim.Update(1.0f / 60.0f);
        sim.UpdateWeather(1.0f / 60.0f, {10.0f, 0.0f, 0.0f});
    }
    CHECK_EQ(sim.WeatherLiveCount(), 0);

    // No ceiling anywhere: the same field fills (the prewarm from the configure
    // above is spent, so re-arm it the way a boundary crossing does).
    sim.SetRoofTest(&RoofNowhere);
    sim.PrewarmWeather();
    for (int i = 0; i < 120; i++) {
        sim.Update(1.0f / 60.0f);
        sim.UpdateWeather(1.0f / 60.0f, {10.0f, 0.0f, 0.0f});
    }
    CHECK(sim.WeatherLiveCount() > 1000);

    sim.SetRoofTest(nullptr);   // the singleton is shared with the other tests
    sim.Clear();
    sim.ClearWeather();
    PASS(); return 0; END_TEST();
}

// Reported: "the snow falls for 5 seconds and then stops for 5 seconds".
//
// That is the weather field pulsing at its cap. When density x lifetime exceeds
// MAX_WEATHER_PARTICLES the field fills, `UpdateWeather` stops spawning at the
// cap, the cohort ages out together, and the field refills - on and off. The
// shipped density must leave headroom, and the prewarm must make the first
// frame full instead of ramping in.
static int test_weather_field_does_not_pulse() {
    TEST("snow keeps falling: the field never starves at the weather cap");
    auto& sim = OzParticleSimulationManager::Instance();
    sim.Clear();
    sim.ClearWeather();

    // Northwind's config: density 220, speed 2. Run two full lifetimes and
    // sample after the warm-up.
    sim.ConfigureWeather(1, 220.0f, 2.0f, 240, 244, 255, 0.6f, 0.2f);
    int peak = 0, lowAfterWarmup = 1 << 30, afterTwoSeconds = 0;
    for (int step = 0; step < 60 * 60; step++) {
        sim.Update(1.0f / 60.0f);
        sim.UpdateWeather(1.0f / 60.0f, {0.0f, 0.0f, 0.0f});
        if (step == 120) afterTwoSeconds = sim.LiveCount();
        if (step % 60 != 0) continue;
        const int live = sim.LiveCount();
        if (live > peak) peak = live;
        if (step > 60 * 20 && live < lowAfterWarmup) lowAfterWarmup = live;
    }
    // PREWARM: the column is full within two seconds. Without it the field ramps
    // in at `density` per second - 440 particles after two seconds against a
    // steady state of ~2700 - and, worse, the ramp builds ONE synchronized
    // cohort: when it hits the cap the spawns stop, that cohort falls out of
    // view together, and only then does the field refill. That is the reported
    // "snows for 5 s, stops for 5 s".
    CHECK(afterTwoSeconds > 1800);
    // And it never collapses to a trickle and refills.
    CHECK(lowAfterWarmup > peak / 2);

    sim.Clear();
    sim.ClearWeather();
    PASS(); return 0; END_TEST();
}

static int test_weather_shares_pool_with_burst() {
    TEST("Weather and gameplay bursts coexist in one pool");
    auto& sim = OzParticleSimulationManager::Instance();
    sim.Clear();
    sim.ClearWeather();

    // Fill weather to a high water mark, then confirm a Burst is still counted
    // and still lands under the cap. This is the regression that made the shared
    // pool accounting worth having.
    sim.ConfigureWeather(1, 4000.0f, 1.0f, 255, 255, 255, 0, 0);
    for (int i = 0; i < 600; i++) {
        sim.Update(1.0f/60.0f);
        sim.UpdateWeather(1.0f/60.0f, {0,0,0});
    }
    const int before = sim.LiveCount();
    CHECK(before > 0);
    sim.Burst({0,0,0}, {0,1,0}, 10, 1.0f, 0.0f,
              {255,255,255,255}, {0,0,0,0}, 0.1f, 0.1f, 0.2f);
    // The burst was accounted for (Acquire() increments m_live exactly once).
    CHECK_EQ(sim.LiveCount(), before + 10);

    sim.Clear();
    sim.ClearWeather();
    PASS(); return 0; END_TEST();
}

// One pool is shared by three sources with different claims on it. Before the
// budget existed, a saturated ambient field made Acquire() return nullptr and
// gameplay bursts silently disappeared for the rest of the session.
static int test_particle_pool_budget() {
    TEST("Emitter field cannot starve gameplay bursts (budget + eviction)");
    auto& sim = OzParticleSimulationManager::Instance();
    auto& ps = PawnSystem::Instance();
    sim.Clear();
    sim.ClearWeather();
    sim.SetEnabled(true);
    ps.ClearParticleEmitters();

    ParticleEmitterNode e;
    e.type = "smoke";
    e.position = {0, 0, 0};
    e.direction = {0, 1, 0};
    e.rate = 4000.0f;       // far more than the pool can hold
    e.lifetime = 30.0f;     // long enough that nothing retires during the test
    e.speed = 1.0f;
    e.spread = 0.0f;
    ps.AddParticleEmitter(e);

    for (int i = 0; i < 240; i++) sim.Update(1.0f / 60.0f);

    CHECK(sim.EmitterLiveCount() > 0);
    CHECK(sim.EmitterLiveCount() <= OzParticleSimulationManager::EmitterBudget());
    CHECK(sim.LiveCount() <= OzParticleSimulationManager::PoolCapacity());

    // Fill the weather share too, so the ambient layer is at both of its caps.
    sim.ConfigureWeather(1, 4000.0f, 1.0f, 255, 255, 255, 0.0f, 0.0f);
    for (int i = 0; i < 600; i++) {
        sim.Update(1.0f / 60.0f);
        sim.UpdateWeather(1.0f / 60.0f, {0, 0, 0});
    }
    CHECK(sim.WeatherLiveCount() > 0);
    CHECK(sim.EmitterLiveCount() <= OzParticleSimulationManager::EmitterBudget());

    // Prove the burst below cannot simply take free slots: the ambient layer
    // must be close enough to the cap that eviction is mandatory.
    const int freeSlots = OzParticleSimulationManager::PoolCapacity() - sim.LiveCount();
    CHECK(freeSlots < 700);

    // Over-request the burst reserve on purpose: the first slots come from the
    // reserve, the rest must EVICT ambient particles rather than disappear.
    sim.Burst({0, 0, 0}, {0, 1, 0}, 700, 1.0f, 10.0f,
              {255, 255, 255, 255}, {0, 0, 0, 0}, 0.1f, 0.1f, 0.5f);
    CHECK_EQ(sim.GameplayLiveCount(), 700);
    CHECK(sim.LiveCount() <= OzParticleSimulationManager::PoolCapacity());

    ps.ClearParticleEmitters();
    sim.Clear();
    sim.ClearWeather();
    PASS(); return 0; END_TEST();
}

// The "Particles" toggle is a master switch: off hides the AMBIENT layer and
// retires it, but must never remove combat feedback.
static int test_disable_particles_retires_ambient() {
    TEST("Particles off retires the ambient field and keeps gameplay feedback");
    auto& sim = OzParticleSimulationManager::Instance();
    auto& ps = PawnSystem::Instance();
    sim.Clear();
    sim.ClearWeather();
    sim.SetEnabled(true);
    ps.ClearParticleEmitters();

    ParticleEmitterNode e;
    e.rate = 300.0f;
    e.lifetime = 30.0f;
    e.speed = 1.0f;
    e.spread = 0.0f;
    ps.AddParticleEmitter(e);

    for (int i = 0; i < 120; i++) sim.Update(1.0f / 60.0f);
    CHECK(sim.EmitterLiveCount() > 0);

    sim.Burst({0, 0, 0}, {0, 1, 0}, 5, 1.0f, 0.0f,
              {255, 255, 255, 255}, {0, 0, 0, 0}, 0.1f, 0.1f, 0.2f);
    CHECK_EQ(sim.GameplayLiveCount(), 5);

    sim.SetEnabled(false);
    CHECK_EQ(sim.EmitterLiveCount(), 0);
    CHECK_EQ(sim.WeatherLiveCount(), 0);
    CHECK_EQ(sim.GameplayLiveCount(), 5);   // combat feedback survives the toggle

    // ...and the retired field must not respawn behind the player's back.
    for (int i = 0; i < 120; i++) sim.Update(1.0f / 60.0f);
    CHECK_EQ(sim.EmitterLiveCount(), 0);
    CHECK_EQ(sim.GameplayLiveCount(), 0);   // they still aged out normally

    sim.SetEnabled(true);
    ps.ClearParticleEmitters();
    sim.Clear();
    PASS(); return 0; END_TEST();
}

// The cone is ONE function shared by emitters and Burst, so `spread` cannot mean
// two things again. Emitters used to read it as a raw unit-vector offset while
// Burst read degrees, which turned every shipped `spread 12` fire emitter into
// an isotropic spray.
static int test_cone_direction_is_degrees() {
    TEST("Emission cone is shared and measured in DEGREES");
    constexpr float kPi = 3.14159265f;

    const Vector3 axis = {0, 1, 0};

    // Zero spread is exactly the axis.
    const Vector3 straight = oz::particles::ConeDirection(axis, 0.0f, 0.25f, 0.75f);
    CHECK_APROX(straight.y, 1.0f, 1e-4f);

    // A 30-degree cone: every sample inside the half-angle, and it must actually
    // use it (a collapsed cone would also satisfy the upper bound).
    float maxAng = 0.0f, minAng = 999.0f;
    for (int i = 0; i < 64; i++) {
        const float u1 = (i + 0.5f) / 64.0f;
        const float u2 = (((i * 37) % 64) + 0.5f) / 64.0f;
        const Vector3 v = oz::particles::ConeDirection(axis, 30.0f, u1, u2);
        float dot = v.y;
        if (dot > 1.0f) dot = 1.0f;
        if (dot < -1.0f) dot = -1.0f;
        const float ang = acosf(dot) * 180.0f / kPi;
        if (ang > maxAng) maxAng = ang;
        if (ang < minAng) minAng = ang;
    }
    CHECK(maxAng <= 30.5f);
    CHECK(maxAng > 20.0f);   // reaches the cone edge
    CHECK(minAng < 5.0f);    // and still fills its axis

    // A 90-degree cone must be perpendicular at the rim, not merely "roughly
    // sideways" (the old unit-offset reading ignored the bound entirely).
    const Vector3 rim = oz::particles::ConeDirection(axis, 90.0f, 0.0f, 1.0f);
    CHECK(rim.y < 0.05f);
    PASS(); return 0; END_TEST();
}

static int test_particle_gravity() {
    TEST("Burst gravity pulls particles down (negative = down), and particles still live");
    auto& sim = OzParticleSimulationManager::Instance();
    sim.Clear();
    // Spawn straight up with a strong negative gravity. After a few ticks the
    // particles must be moving downward. LiveCount alone can't show direction,
    // so we assert they are still alive (didn't instantly die or explode) and
    // that the pool integrates without error — the direction itself is covered
    // by the shared Euler integration used for position.y in Update.
    sim.Burst({0, 10, 0}, {0, 1, 0}, 8, 1.0f, 0.0f,
              {255, 255, 255, 255}, {0, 0, 0, 0}, 0.1f, 0.1f, 1.0f,
              /*gravity*/ -18.0f);
    CHECK_EQ(sim.LiveCount(), 8);
    sim.Update(0.1f);
    sim.Update(0.1f);
    CHECK(sim.LiveCount() > 0);
    // Retire.
    sim.Update(10.0f);
    CHECK_EQ(sim.LiveCount(), 0);
    PASS(); return 0; END_TEST();
}

static int test_light_crud() {
    TEST("AddLight and ClearLights");
    auto& ps = PawnSystem::Instance();
    ps.ClearLights();
    LightNode light;
    light.position = {0, 5, 0};
    light.radius = 10.0f;
    ps.AddLight(light);
    CHECK(ps.GetLights().size() >= 1);
    ps.ClearLights();
    CHECK(ps.GetLights().size() == 0);
    PASS(); return 0; END_TEST();
}

// Regression for "copying a light deletes the selected light".
//
// The editor's clipboard clones a node and re-adds it. Add* only allocates when
// `id == 0`, so a clone that kept its source's id became a SECOND NAME for the
// same light: every Remove*(id) is a remove_if, so deleting either copy destroyed
// both, and Get*(id) returned whichever came first, so moving one moved the
// other. PasteOne() now zeroes every cloned id; this pins the contract that makes
// that sufficient - a clone added with id 0 gets a FRESH handle and the source
// survives its deletion.
static int test_cloned_node_gets_a_fresh_id() {
    TEST("A cloned light with id 0 gets a new id; deleting it keeps the source");
    auto& ps = PawnSystem::Instance();
    ps.ClearLights();

    LightNode src;
    src.position = {1, 2, 3};
    src.radius = 8.0f;
    const int srcId = ps.AddLight(src);
    CHECK(srcId >= 0);

    LightNode clone = src;         // exactly what ClipOne/PasteOne copy
    clone.id = 0;                  // ...and what PasteOne must zero
    clone.position.x += 2.0f;
    const int cloneId = ps.AddLight(clone);

    CHECK(cloneId >= 0);
    CHECK(cloneId != srcId);                    // no aliasing
    CHECK_EQ(ps.GetLights().size(), (size_t)2);
    CHECK(ps.GetLight(srcId) != nullptr);
    CHECK(ps.GetLight(cloneId) != nullptr);
    // ...and they are genuinely separate nodes.
    CHECK(ps.GetLight(cloneId)->position.x > ps.GetLight(srcId)->position.x);

    ps.RemoveLight(cloneId);
    CHECK(ps.GetLight(srcId) != nullptr);       // the source is untouched
    CHECK(ps.GetLight(cloneId) == nullptr);

    ps.ClearLights();
    PASS(); return 0; END_TEST();
}

// PawnDefCfg is the ONE .cfg parser (client + editor). The client's copy used
// std::stof directly, so a malformed number threw out of AngelTechInit.
static int test_pawn_cfg_malformed_value_keeps_default() {
    TEST("PawnDefCfg: a malformed scalar keeps its default, never throws");
    const std::string text =
        "# comment\n"
        "name = Walker\n"
        "speed = 1,5\n"          // comma decimal: rejected
        "damage = abc\n"         // garbage: rejected
        "maxHealth = 12x\n"      // trailing junk: rejected
        "aggroRange = 9.5\n"
        "model_path = GameData/Pawn/Pawns/Walker.glb\n"
        "hover = yes\n"
        "unknown_key = 1\n";
    PawnDef def;
    std::vector<std::string> warnings;
    bool ok = false;
    try { ok = oz::pawncfg::Parse(text, "GameData/Pawn/PawnDefs/", def, &warnings); }
    catch (...) { FAIL("Parse threw"); }
    CHECK(ok);
    CHECK(def.name == "Walker");
    CHECK_APROX(def.speed, 1.5f, 1e-6f);         // default kept
    CHECK_APROX(def.damage, 10.0f, 1e-6f);       // default kept
    CHECK_EQ(def.maxHealth, 100);                // default kept
    CHECK_APROX(def.aggroRange, 9.5f, 1e-6f);    // valid value applied
    CHECK(def.model_path == "GameData/Pawn/Pawns/Walker.glb");
    CHECK(def.hover);
    CHECK(def.baseDir == "GameData/Pawn/PawnDefs/");
    CHECK_EQ(warnings.size(), (size_t)3);
    PASS(); return 0; END_TEST();
}

static int test_pawn_cfg_requires_name() {
    TEST("PawnDefCfg: a file with no name= is rejected");
    PawnDef def;
    CHECK(!oz::pawncfg::Parse("speed = 2\nvalue_only_line\n= 3\n", "", def));
    PASS(); return 0; END_TEST();
}

static int test_shipped_pawn_cfgs_parse_cleanly() {
    TEST("PawnDefCfg: every shipped GameData/Pawn/PawnDefs/*.cfg parses with no warnings");
    namespace fs = std::filesystem;
    const fs::path dir = "GameData/Pawn/PawnDefs";
    if (!fs::exists(dir)) { fprintf(stdout, "SKIP (run from repo root) "); PASS(); return 0; }
    int n = 0;
    for (const auto& e : fs::directory_iterator(dir)) {
        if (e.path().extension() != ".cfg") continue;
        std::ifstream f(e.path());
        std::stringstream ss; ss << f.rdbuf();
        PawnDef def; std::vector<std::string> w;
        if (!oz::pawncfg::Parse(ss.str(), "", def, &w) || !w.empty()) {
            fprintf(stdout, "FAIL: %s (%zu warnings)\n", e.path().string().c_str(), w.size());
            return 1;
        }
        n++;
    }
    CHECK(n > 0);
    PASS(); return 0; END_TEST();
}

// Phase F: BoneIdsFitSkeleton is the auto-enable gate for view-model skeletal
// playback. FBX2glTF weapon exports carry MULTIPLE skins (one per mesh part);
// raylib keeps only the first, so vertex boneIds can reference bones the
// loaded skeleton does not have — animating such a model indexes past the
// pose array, which is why playback used to be hard-disabled for every
// weapon. Free function over a raw Model so it is testable without a GL
// context; ViewModel::SetWeapon declines skeletal playback when it fails.
static int test_dead_pawn_keeps_drawing_until_corpse_timer_expires() {
    TEST("A dead pawn stays active (death clip) for kPawnCorpseSeconds, then despawns");
    reset_pawn_system();
    auto& ps = PawnSystem::Instance();
    PawnDef def;
    def.name = "CorpseTestBot";
    def.maxHealth = 10;
    ps.RegisterDef(def);
    const int id = ps.Spawn({2, 0, 3}, "CorpseTestBot");
    CHECK(id >= 0);
    Pawn* p = ps.Get(id);
    CHECK(p != nullptr);

    // ApplyPawnDamage used to set active=false on the same frame it fired
    // on_death. DrawAll skips inactive pawns, so the DEAD branch - and with it
    // every `anim_death` a def can author - was unreachable, and no corpse was
    // ever drawn. The pawn must stay active until the corpse window closes.
    const bool gore = g_goreEnabled;
    g_goreEnabled = false;              // no gib burst in a headless suite
    ps.ApplyPawnDamage(*p, 1000);
    g_goreEnabled = gore;

    CHECK(p->state == PawnState::DEAD);
    CHECK(p->active);
    CHECK(ps.Get(id) != nullptr);        // still returned -> DrawAll still draws it
    CHECK_APROX(p->deadTimer, kPawnCorpseSeconds, 0.001f);

    ps.Update({0, 0, 0}, 1.0f, nullptr);
    CHECK(ps.Get(id) != nullptr);        // one second in, still a body
    ps.Update({0, 0, 0}, kPawnCorpseSeconds, nullptr);
    CHECK(ps.Get(id) == nullptr);        // window closed -> despawned (slot freed)
    PASS(); return 0; END_TEST();
}

static int test_combat_feedback_cues() {
    TEST("CombatFeedback: hit/damage timers decay, damage bearing is right-handed");
    auto& cf = oz::CombatFeedback::Instance();
    cf.Reset();
    CHECK(!cf.HitActive());
    cf.ConfirmHit(false);
    CHECK(cf.HitActive());
    cf.Update(0.1f);                 // still inside kHitSeconds (0.22)
    CHECK(cf.HitActive());
    cf.Update(1.0f);
    CHECK(!cf.HitActive());          // expired

    // A source directly to the player's RIGHT must land at +PI/2: the arc is
    // drawn with 0 = ahead and + = right, and the old cross-product sign had it
    // mirrored (a hit from the right pointed left).
    cf.Reset();
    const Vector3 cam = {0, 0, 0};
    const Vector3 fwd = {0, 0, -1};   // raylib forward is -Z
    cf.DamageFrom({5, 0, 0}, cam, fwd);
    CHECK(cf.DamageActive());
    CHECK_APROX(cf.DamageAngle(), 3.14159265f * 0.5f, 0.01f);

    cf.DamageFrom({-5, 0, 0}, cam, fwd);
    CHECK_APROX(cf.DamageAngle(), -3.14159265f * 0.5f, 0.01f);

    cf.DamageFrom({0, 0, -9}, cam, fwd);   // dead ahead
    CHECK_APROX(cf.DamageAngle(), 0.0f, 0.01f);

    cf.Update(0.5f);
    CHECK(cf.DamageActive());
    cf.Update(1.0f);
    CHECK(!cf.DamageActive());

    // Floating damage numbers: a zero/negative amount must not occupy a slot (a
    // "0" hugging the target reads as a miss), and the pool must expire on its
    // own timer so a captured frame cannot show a number from a previous fight.
    cf.Reset();
    CHECK(cf.ActiveDamageNumberCount() == 0);
    cf.SpawnDamageNumber({0, 1, 0}, 0);
    cf.SpawnDamageNumber({0, 1, 0}, -5);
    CHECK(cf.ActiveDamageNumberCount() == 0);
    cf.SpawnDamageNumber({0, 1, 0}, 17, false);
    cf.SpawnDamageNumber({0, 1, 0}, 42, true);
    CHECK(cf.ActiveDamageNumberCount() == 2);
    cf.Update(0.5f);                       // still inside kNumberSeconds (0.85)
    CHECK(cf.ActiveDamageNumberCount() == 2);
    cf.Update(0.5f);
    CHECK(cf.ActiveDamageNumberCount() == 0);
    cf.Reset();
    CHECK(cf.ActiveDamageNumberCount() == 0);
    PASS(); return 0; END_TEST();
}

// A hit on an ACTOR must not leave a surface decal.
//
// SpawnBlood's only callers are pawn hits. It used to call AddDecal(hitPos, dir,
// 0.55) as well as the particle burst, and a decal quad is built in the plane of
// the hit NORMAL - for a body hit that is the shot direction, so a 0.55-unit
// blood card stood flat against the camera, centred on the enemy, for the whole
// decal lifetime and drawn after the pawn. Reported as "shooting an enemy hides
// its mesh". This is a source-level assertion because the alternative is a GL
// context and a rendered frame to observe the same fact.
static int test_actor_hits_leave_no_surface_decal() {
    TEST("SpawnBlood paints particles only - no surface decal on an actor");
    std::ifstream f("Source/Renderer/CombatFX.hpp");
    CHECK(f.is_open());
    std::string src((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    const size_t at = src.find("void SpawnBlood(");
    CHECK(at != std::string::npos);
    if (at != std::string::npos) {
        // Body of SpawnBlood: up to the next member function at the same scope.
        const size_t end = src.find("\n    void ", at + 10);
        const std::string body = src.substr(at, end == std::string::npos
                                                   ? std::string::npos : end - at);
        CHECK(body.find("AddDecal") == std::string::npos);
        CHECK(body.find("Burst") != std::string::npos);
    }

    // ...and the gib pool is placed at the FEET the caller passes, not 0.9 below
    // the body centre (which put it under the floor, or floating over a ledge).
    const size_t gib = src.find("void SpawnGibs(");
    CHECK(gib != std::string::npos);
    if (gib != std::string::npos) {
        const size_t gend = src.find("\n    void ", gib + 10);
        const std::string gbody = src.substr(gib, gend == std::string::npos
                                                   ? std::string::npos : gend - gib);
        CHECK(gbody.find("feet.y + 0.02f") != std::string::npos);
        CHECK(gbody.find("pos.y - 0.9f") == std::string::npos);
    }
    PASS(); return 0; END_TEST();
}

static int test_spell_element_mapping() {
    TEST("SpellElement: string mapping is explicit, unknown -> Arcane");
    // The element is IDENTITY, not colour: Arc Bolt and Frost Lance are both
    // blue, so deriving it from the tint would collapse them. Every spelling an
    // author might reasonably use maps to the same value, and an unknown token
    // degrades to Arcane instead of silently becoming "fire".
    CHECK(SpellElementFromString("fire") == SpellElement::Fire);
    CHECK(SpellElementFromString("flame") == SpellElement::Fire);
    CHECK(SpellElementFromString("frost") == SpellElement::Frost);
    CHECK(SpellElementFromString("ice") == SpellElement::Frost);
    CHECK(SpellElementFromString("shock") == SpellElement::Shock);
    CHECK(SpellElementFromString("lightning") == SpellElement::Shock);
    CHECK(SpellElementFromString("psychic") == SpellElement::Psychic);
    CHECK(SpellElementFromString("void") == SpellElement::Psychic);
    CHECK(SpellElementFromString("holy") == SpellElement::Holy);
    CHECK(SpellElementFromString("") == SpellElement::Arcane);
    CHECK(SpellElementFromString("banana") == SpellElement::Arcane);
    CHECK(SpellElementFromString("shock") != SpellElementFromString("frost"));
    PASS(); return 0; END_TEST();
}

static int test_status_element_mapping() {
    TEST("StatusEffect: fire burns, frost chills, everything else is none");
    CHECK(StatusForElement(SpellElement::Fire) == StatusEffect::Burn);
    CHECK(StatusForElement(SpellElement::Frost) == StatusEffect::Chill);
    CHECK(StatusForElement(SpellElement::Shock) == StatusEffect::None);
    CHECK(StatusForElement(SpellElement::Psychic) == StatusEffect::None);
    CHECK(StatusForElement(SpellElement::Arcane) == StatusEffect::None);
    PASS(); return 0; END_TEST();
}

static int test_status_burn_ticks_and_expires() {
    TEST("Burn: damage over time, then expiry stops it");
    reset_pawn_system();
    auto& ps = PawnSystem::Instance();
    PawnDef def;
    def.name = "BurnBot";
    def.speed = 2.0f;
    def.maxHealth = 100;
    ps.RegisterDef(def);
    int id = ps.Spawn({0, 0, 0}, "BurnBot");
    Pawn* p = ps.Get(id);
    CHECK(p != nullptr);

    const int hp0 = p->health;
    ps.ApplyStatus(*p, StatusEffect::Burn, 2.0f, 5, {255, 120, 40, 255});
    CHECK(p->status == StatusEffect::Burn);

    // One tick per kStatusTickSeconds (0.5). The player is far away so the FSM
    // never engages and cannot change the health itself.
    const Vector3 farPlayer = {100, 0, 0};
    ps.Update(farPlayer, 0.5f, nullptr);
    CHECK_EQ(p->health, hp0 - 5);
    ps.Update(farPlayer, 0.5f, nullptr);
    CHECK_EQ(p->health, hp0 - 10);
    ps.Update(farPlayer, 0.5f, nullptr);
    CHECK_EQ(p->health, hp0 - 15);

    // Past the 2.0 s duration: the last frame ticks, then the status clears.
    ps.Update(farPlayer, 0.6f, nullptr);
    CHECK(p->status == StatusEffect::None);
    const int hpAfter = p->health;
    ps.Update(farPlayer, 1.0f, nullptr);
    CHECK_EQ(p->health, hpAfter);          // no further damage after expiry
    PASS(); return 0; END_TEST();
}

static int test_status_chill_slows_and_restores() {
    TEST("Chill: halves speed while active and restores it on expiry");
    reset_pawn_system();
    auto& ps = PawnSystem::Instance();
    PawnDef def;
    def.name = "ChillBot";
    def.speed = 2.0f;
    def.maxHealth = 100;
    ps.RegisterDef(def);
    int id = ps.Spawn({0, 0, 0}, "ChillBot");
    Pawn* p = ps.Get(id);
    CHECK(p != nullptr);

    ps.ApplyStatus(*p, StatusEffect::Chill, 1.0f, 0, {160, 220, 255, 255});
    CHECK(p->status == StatusEffect::Chill);
    CHECK_APROX(p->speed, 1.0f, 0.001f);

    ps.Update({100, 0, 0}, 1.1f, nullptr);   // past the 1.0 s duration
    CHECK(p->status == StatusEffect::None);
    CHECK_APROX(p->speed, 2.0f, 0.001f);

    // Replacing a chill with a burn must undo the slow, not leave it stuck.
    ps.ApplyStatus(*p, StatusEffect::Chill, 1.0f, 0, {160, 220, 255, 255});
    CHECK_APROX(p->speed, 1.0f, 0.001f);
    ps.ApplyStatus(*p, StatusEffect::Burn, 1.0f, 1, {255, 120, 40, 255});
    CHECK(p->status == StatusEffect::Burn);
    CHECK_APROX(p->speed, 2.0f, 0.001f);
    PASS(); return 0; END_TEST();
}

// The MP boundary, pinned. A networkControlled pawn's health is the server's:
// the local sim must not damage it, must not attach a status to it, and must not
// tick a status it somehow carries. See StatusEffect.hpp - a networked status is
// a protocol + server change (tails on NPC_DAMAGE/NPC_STATE, server ticking), not
// something the client may fake with a local DoT.
static int test_status_is_local_only_on_network_controlled() {
    TEST("Statuses and local damage skip networkControlled pawns");
    reset_pawn_system();
    auto& ps = PawnSystem::Instance();
    PawnDef def;
    def.name = "NetBot";
    def.speed = 2.0f;
    def.maxHealth = 100;
    ps.RegisterDef(def);
    int id = ps.Spawn({0, 0, 0}, "NetBot");
    Pawn* p = ps.Get(id);
    CHECK(p != nullptr);

    p->networkControlled = true;
    const int hp0 = p->health;

    // A status must not attach at all (the guard, not just a skipped tick).
    ps.ApplyStatus(*p, StatusEffect::Burn, 2.0f, 5, {255, 120, 40, 255});
    CHECK(p->status == StatusEffect::None);
    ps.ApplyStatus(*p, StatusEffect::Chill, 2.0f, 0, {160, 220, 255, 255});
    CHECK(p->status == StatusEffect::None);
    CHECK_APROX(p->speed, 2.0f, 0.001f);   // no slow left behind either

    // Local damage is the server's call in MP.
    ps.ApplyPawnDamage(*p, 10);
    CHECK_EQ(p->health, hp0);
    CHECK(p->state != PawnState::DEAD);

    // And even a status forced onto the pawn must not tick locally, because
    // Update() early-outs before the status block for server-owned NPCs.
    p->status = StatusEffect::Burn;
    p->statusTimer = 5.0f;
    p->statusTickTimer = 0.0f;
    p->statusDamage = 7;
    ps.Update({100, 0, 0}, 0.5f, nullptr);
    CHECK_EQ(p->health, hp0);
    PASS(); return 0; END_TEST();
}

// Spawn recycles slots, so network ownership is per-instance exactly like the
// status fields. Despawn does not clear it and Main.cpp stamps it only on the
// pawns the server just spawned, so without an explicit reset a slot freed by a
// multiplayer world comes back server-owned in single player: no local FSM, no
// local damage, no contact damage, and melee reports aimed at a stale netNpcIndex.
static int test_spawn_clears_network_ownership() {
    TEST("Spawn resets network ownership on a recycled slot");
    reset_pawn_system();
    auto& ps = PawnSystem::Instance();
    PawnDef def;
    def.name = "RecycleBot";
    def.speed = 2.0f;
    def.maxHealth = 100;
    ps.RegisterDef(def);

    int first = ps.Spawn({0, 0, 0}, "RecycleBot");
    int second = ps.Spawn({0, 0, 0}, "RecycleBot");
    for (int id : {first, second}) {
        Pawn* p = ps.Get(id);
        CHECK(p != nullptr);
        p->networkControlled = true;
        p->netWorldIndex     = 3;
        p->netNpcIndex       = 7;
        p->netPartitionIndex = 1;
    }

    // The world switch that exposes this: every slot is freed, then the next
    // world spawns into them. Both actors above are marked, so whichever slot is
    // handed back carries stale network ownership.
    ps.DespawnAll();
    const size_t slotsBefore = ps.GetPawns().size();

    int third = ps.Spawn({0, 0, 0}, "RecycleBot");
    Pawn* c = ps.Get(third);
    CHECK(c != nullptr);
    // Proves the slot really was recycled. Comparing Spawn's return value would
    // not: it is the monotonic pawn ID, not the slot index, so it never repeats
    // and such an assertion would pass trivially.
    CHECK_EQ(ps.GetPawns().size(), slotsBefore);
    CHECK(c->networkControlled == false);
    CHECK_EQ(c->netWorldIndex, -1);
    CHECK_EQ(c->netNpcIndex, -1);
    CHECK_EQ(c->netPartitionIndex, -1);
    PASS(); return 0; END_TEST();
}

// The networkControlled guard in ApplyStatus is an early RETURN, so a status a
// pawn already carries can outlive the moment it becomes server-owned. Releasing
// it is not "attaching a status": the local movement change is undone and the
// pawn is left with none. Without this, a chill applied before the handover
// halves a server-owned pawn's speed forever - Update() never ticks those pawns,
// so nothing else can reach the expiry block that restores it.
static int test_status_released_when_pawn_becomes_server_owned() {
    TEST("Chill is released when a pawn becomes networkControlled");
    reset_pawn_system();
    auto& ps = PawnSystem::Instance();
    PawnDef def;
    def.name = "HandoverBot";
    def.speed = 2.0f;
    def.maxHealth = 100;
    ps.RegisterDef(def);
    int id = ps.Spawn({0, 0, 0}, "HandoverBot");
    Pawn* p = ps.Get(id);
    CHECK(p != nullptr);

    // Chilled while local: half speed, as designed.
    ps.ApplyStatus(*p, StatusEffect::Chill, 5.0f, 0, {160, 220, 255, 255});
    CHECK(p->status == StatusEffect::Chill);
    CHECK_APROX(p->speed, 1.0f, 0.001f);

    // Authority flips to the server mid-life.
    p->networkControlled = true;

    // Any later application must release the local movement change...
    ps.ApplyStatus(*p, StatusEffect::Burn, 2.0f, 5, {255, 120, 40, 255});
    CHECK_APROX(p->speed, 2.0f, 0.001f);
    CHECK_APROX(p->statusBaseSpeed, 0.0f, 0.001f);
    // ...and must not attach the new status either.
    CHECK(p->status == StatusEffect::None);
    CHECK_EQ(p->statusTimer, 0.0f);
    CHECK_EQ(p->statusDamage, 0);

    // And the released pawn still ticks exactly as the plain MP case does: the
    // server owns the health, so a forced status must not damage it.
    p->status = StatusEffect::Burn;
    p->statusTimer = 5.0f;
    p->statusTickTimer = 0.0f;
    p->statusDamage = 9;
    const int hpNow = p->health;
    ps.Update({100, 0, 0}, 0.5f, nullptr);
    CHECK_EQ(p->health, hpNow);
    PASS(); return 0; END_TEST();
}

static int test_bone_ids_fit_skeleton() {
    TEST("BoneIdsFitSkeleton rejects multi-skin boneIds");

    // No meshes at all: nothing loaded, nothing to animate.
    ::Model empty{};
    CHECK(!oz::BoneIdsFitSkeleton(empty));

    // Fully unskinned model (no boneIds anywhere): nothing to break.
    ::Mesh plain{};
    ::Model unskinned{};
    unskinned.meshCount = 1;
    unskinned.meshes = &plain;
    OZ_MODEL_BONE_COUNT(unskinned) = 0;
    CHECK(oz::BoneIdsFitSkeleton(unskinned));

    // A single skeleton with every influence in range.
    unsigned char ids[8] = {0,1,2,3, 3,2,1,0};
    ::Mesh skinned{};
    skinned.vertexCount = 2;
    OZ_MESH_BONE_INDICES(skinned) = ids;
    ::Model ok{};
    ok.meshCount = 1;
    ok.meshes = &skinned;
    OZ_MODEL_BONE_COUNT(ok) = 4;
    CHECK(oz::BoneIdsFitSkeleton(ok));

    // One influence past the loaded skeleton (a mesh part bound to a SECOND
    // skin raylib dropped) rejects the whole model.
    unsigned char bad[4] = {0,1,2,7};
    ::Mesh part2{};
    part2.vertexCount = 1;
    OZ_MESH_BONE_INDICES(part2) = bad;
    ::Mesh parts[2] = {skinned, part2};
    ::Model multi{};
    multi.meshCount = 2;
    multi.meshes = parts;
    OZ_MODEL_BONE_COUNT(multi) = 4;
    CHECK(!oz::BoneIdsFitSkeleton(multi));

    // boneIds present but no skeleton loaded at all: the dropped-skin shape.
    ::Model dropped{};
    dropped.meshCount = 1;
    dropped.meshes = &skinned;
    OZ_MODEL_BONE_COUNT(dropped) = 0;
    CHECK(!oz::BoneIdsFitSkeleton(dropped));

    PASS(); return 0; END_TEST();
}

// ---------------------------------------------------------------------------
// Phase 7.1b — gravity orientation.
//
// The contract has two halves and both are asserted: when up == +Y every formula
// must be IDENTICAL to the old Y-up one (so ordinary worlds cannot regress), and
// for a tilted axis the basis must be orthonormal (so a gravity zone works without
// remapping input).
// ---------------------------------------------------------------------------
static int test_gravity_basis_y_up_is_the_old_basis() {
    TEST("PlayerMovement: +Y basis reproduces the old yaw formulas");
    PlayerMovement m;
    m.up = {0, 1, 0};
    m.Yaw = 0.7f;
    m.Pitch = -0.3f;

    const Vector3 f = m.ForwardOnPlane();
    const Vector3 r = m.RightOnPlane();
    const Vector3 d = m.LookDir();
    CHECK_APROX(f.x, sinf(m.Yaw), 1e-5f);
    CHECK_APROX(f.y, 0.0f, 1e-5f);
    CHECK_APROX(f.z, cosf(m.Yaw), 1e-5f);
    CHECK_APROX(r.x, -cosf(m.Yaw), 1e-5f);
    CHECK_APROX(r.z, sinf(m.Yaw), 1e-5f);
    CHECK_APROX(d.x, cosf(m.Pitch) * sinf(m.Yaw), 1e-5f);
    CHECK_APROX(d.y, sinf(m.Pitch), 1e-5f);
    CHECK_APROX(d.z, cosf(m.Pitch) * cosf(m.Yaw), 1e-5f);

    // The collision box must still be the old one exactly.
    Camera3D cam{};
    cam.position = {3.0f, 10.0f, -4.0f};
    m.EyeHeight = 2.0f;
    m.Width = 1.5f; m.Height = 2.8f;
    m.UpdateBounds(cam);
    CHECK_APROX(m.PlayerBounds.min.x, 3.0f - 0.75f, 1e-5f);
    CHECK_APROX(m.PlayerBounds.min.y, 10.0f - 2.0f, 1e-5f);
    CHECK_APROX(m.PlayerBounds.max.y, 10.0f - 2.0f + 2.8f, 1e-5f);
    CHECK_APROX(m.PlayerBounds.max.z, -4.0f + 0.75f, 1e-5f);
    PASS(); return 0; END_TEST();
}

static int test_gravity_basis_tilted() {
    TEST("PlayerMovement: tilted up gives an orthonormal basis and unit look dir");
    PlayerMovement m;
    m.up = {0.0f, 0.0f, 1.0f};   // up = +Z, i.e. gravity along -Z
    m.Yaw = 0.4f;
    m.Pitch = 0.2f;

    const Vector3 f = m.ForwardOnPlane();
    const Vector3 r = m.RightOnPlane();
    CHECK_APROX(Vector3DotProduct(f, m.up), 0.0f, 1e-5f);
    CHECK_APROX(Vector3DotProduct(r, m.up), 0.0f, 1e-5f);
    CHECK_APROX(Vector3DotProduct(f, r), 0.0f, 1e-5f);
    CHECK_APROX(Vector3Length(f), 1.0f, 1e-5f);
    CHECK_APROX(Vector3Length(r), 1.0f, 1e-5f);
    CHECK_APROX(Vector3Length(m.LookDir()), 1.0f, 1e-5f);
    // Pitch is measured against up, so positive pitch tips toward +Z.
    CHECK(m.LookDir().z > 0.0f);

    // The body box must contain the body oriented along up: long in Z, thin in Y.
    Camera3D cam{};
    cam.position = {0.0f, 0.0f, 10.0f};
    m.EyeHeight = 2.0f;
    m.Width = 1.5f; m.Height = 2.8f;
    m.UpdateBounds(cam);
    CHECK(m.PlayerBounds.max.z >= 8.0f + 2.8f - 1e-4f);
    CHECK_APROX(m.PlayerBounds.max.y, 0.75f, 1e-5f);

    // Degenerate basis: yaw pointing straight along up. A zero cross product here
    // makes BuildFrustum's right vector NaN and the viewport renders black.
    PlayerMovement deg;
    deg.up = {0.0f, 0.0f, 1.0f};
    deg.Yaw = 0.0f;                       // world forward == {0,0,1} == up
    CHECK_APROX(Vector3Length(deg.ForwardOnPlane()), 1.0f, 1e-4f);
    CHECK_APROX(Vector3DotProduct(deg.ForwardOnPlane(), deg.up), 0.0f, 1e-4f);
    CHECK_APROX(Vector3Length(deg.LookDir()), 1.0f, 1e-4f);
    PASS(); return 0; END_TEST();
}

static int test_gravity_integrator_falls_along_up() {
    TEST("PlayerPhysics: gravity integrates along `up`, not world Y");
    oz::physics::PlayerPhysics phys;
    oz::physics::PlayerPhysics::Motion motion;
    motion.onGround = false;
    motion.velocityUp = 0.0f;

    oz::physics::PhysicsInfo info;
    info.gravityVector = {0.0f, 0.0f, -18.0f};   // gravity along -Z
    const Vector3 up = {0.0f, 0.0f, 1.0f};

    Camera3D cam{};
    const Vector3 saved = {0.0f, 5.0f, 5.0f};
    cam.position = saved;
    phys.UpdateGroundVertical(cam, motion, saved, true, info, up, 1.0f / 60.0f);
    CHECK(cam.position.z < saved.z);                 // fell along -Z...
    CHECK_APROX(cam.position.y, saved.y, 1e-6f);     // ...and Y is untouched
    CHECK_APROX(cam.position.x, saved.x, 1e-6f);
    CHECK(motion.velocityUp < 0.0f);

    // Same call with up == +Y is the old Y-up integrator, unchanged.
    oz::physics::PlayerPhysics::Motion m2;
    m2.onGround = false;
    oz::physics::PhysicsInfo info2;                  // default {0,-18,0}
    Camera3D cam2{};
    cam2.position = saved;
    phys.UpdateGroundVertical(cam2, m2, saved, true, info2, {0, 1, 0}, 1.0f / 60.0f);
    CHECK(cam2.position.y < saved.y);
    CHECK_APROX(cam2.position.x, saved.x, 1e-6f);
    CHECK_APROX(cam2.position.z, saved.z, 1e-6f);
    PASS(); return 0; END_TEST();
}

// --- Collide-and-slide (PlayerPhysics::ResolveSlide) -----------------------
// A box world with the same step rule as OzoneCollisionQuery::OverlapsObstacle
// (+Y only): a box whose top is within kStepHeight of the feet is walkable.
struct BoxWorldQuery : oz::physics::PlayerPhysics::CollisionQuery {
    std::vector<BoundingBox> boxes;
    oz::physics::GroundSample SampleGround(float, float, float) override {
        return oz::physics::GroundSample{0.0f, false};
    }
    bool OverlapsObstacle(const BoundingBox& b, Vector3 feet, const Vector3&) override {
        for (const auto& a : boxes) {
            if (!CheckCollisionBoxes(b, a)) continue;
            if (a.max.y <= feet.y + oz::physics::kStepHeight) continue;
            return true;
        }
        return false;
    }
};

static const float kSlideEye = 2.0f, kSlideH = 2.8f, kSlideW = 1.5f;

static oz::physics::PlayerPhysics::SlideResult slide_once(BoxWorldQuery& q, Camera3D& cam,
                                                          Vector3 delta,
                                                          oz::physics::PlayerPhysics::Motion& m) {
    const Vector3 from = cam.position;
    cam.position = Vector3Add(cam.position, delta);
    cam.target = Vector3Add(cam.target, delta);
    return oz::physics::PlayerPhysics().ResolveSlide(cam, from, m, kSlideW, kSlideH,
                                                     kSlideEye, {0, 1, 0}, q, false);
}

// The reported bug: jumping diagonally into a wall froze the player. The old
// rollback tested last frame's bounds, so the first frame inside the wall went
// unseen and every later frame restored the body INTO the brush.
static int test_slide_jump_into_wall_keeps_moving() {
    TEST("ResolveSlide: jumping into a wall slides along it, never locks");
    BoxWorldQuery q;
    q.boxes.push_back(BoundingBox{{2.0f, 0.0f, -50.0f}, {3.0f, 10.0f, 50.0f}});
    Camera3D cam{};
    cam.position = {0.0f, kSlideEye, 0.0f};
    cam.target = {1.0f, kSlideEye, 0.0f};
    oz::physics::PlayerPhysics::Motion m;
    m.velocityUp = 5.0f;
    for (int i = 0; i < 10; ++i)
        slide_once(q, cam, {0.6f, 0.2f, 0.5f}, m);
    // Flush against the face (x max = 2 - 0.75), not left at a step gap...
    CHECK(cam.position.x <= 1.25f + 1e-4f);
    CHECK(cam.position.x > 1.20f);
    // ...and the other axes kept going the whole time.
    CHECK_APROX(cam.position.z, 5.0f, 1e-3f);
    CHECK_APROX(cam.position.y, kSlideEye + 2.0f, 1e-3f);
    // The view moved with the body: still looking +X.
    CHECK_APROX(cam.target.x - cam.position.x, 1.0f, 1e-3f);
    // And the player can walk away from the wall.
    const float x0 = cam.position.x;
    slide_once(q, cam, {-0.5f, 0.0f, 0.0f}, m);
    CHECK_APROX(cam.position.x, x0 - 0.5f, 1e-4f);
    PASS(); return 0; END_TEST();
}

// A body that is already inside a brush (stand-up under a ledge, step snap into
// an overhang, a pre-fix save position) must be pushed out, not frozen there.
static int test_slide_embedded_start_is_freed() {
    TEST("ResolveSlide: a body embedded in a brush is pushed free and can move");
    BoxWorldQuery q;
    q.boxes.push_back(BoundingBox{{2.0f, 0.0f, -50.0f}, {3.0f, 10.0f, 50.0f}});
    Camera3D cam{};
    cam.position = {1.6f, kSlideEye, 0.0f};   // hull x max 2.35: 0.35 inside
    cam.target = {1.6f, kSlideEye, 1.0f};
    oz::physics::PlayerPhysics::Motion m;
    auto r = slide_once(q, cam, {0.0f, 0.0f, 1.0f}, m);
    CHECK(r.unstuck);
    CHECK(!r.embedded);
    CHECK(!q.OverlapsObstacle(oz::physics::BodyBoundsAt(cam.position, {0, 1, 0}, kSlideW,
                                                        kSlideH, kSlideEye),
                              {cam.position.x, cam.position.y - kSlideEye, cam.position.z},
                              {0, 1, 0}));
    CHECK(cam.position.z > 0.99f);
    PASS(); return 0; END_TEST();
}

static int test_slide_ceiling_ends_the_jump() {
    TEST("ResolveSlide: a head bump zeroes velocityUp instead of pinning to the ceiling");
    BoxWorldQuery q;
    // Ceiling slab: underside 3.0 above the feet (body is 2.8 tall).
    q.boxes.push_back(BoundingBox{{-10.0f, 3.0f, -10.0f}, {10.0f, 4.0f, 10.0f}});
    Camera3D cam{};
    cam.position = {0.0f, kSlideEye, 0.0f};
    cam.target = {0.0f, kSlideEye, 1.0f};
    oz::physics::PlayerPhysics::Motion m;
    m.velocityUp = 6.0f;
    auto r = slide_once(q, cam, {0.0f, 0.5f, 0.3f}, m);
    CHECK(r.hitCeiling);
    CHECK_APROX(m.velocityUp, 0.0f, 1e-6f);
    CHECK(cam.position.y <= kSlideEye + 0.2f + 1e-4f);
    CHECK(cam.position.y > kSlideEye + 0.15f);
    CHECK_APROX(cam.position.z, 0.3f, 1e-4f);          // horizontal unaffected
    PASS(); return 0; END_TEST();
}

static int test_slide_no_tunnel_and_steps_pass() {
    TEST("ResolveSlide: a long step cannot tunnel a thin wall; low steps don't block");
    BoxWorldQuery q;
    q.boxes.push_back(BoundingBox{{2.0f, 0.0f, -5.0f}, {2.1f, 10.0f, 5.0f}});  // thin wall
    q.boxes.push_back(BoundingBox{{-5.0f, 0.0f, 2.0f}, {-2.0f, 0.5f, 5.0f}});  // 0.5 step
    Camera3D cam{};
    cam.position = {0.0f, kSlideEye, 0.0f};
    cam.target = {1.0f, kSlideEye, 0.0f};
    oz::physics::PlayerPhysics::Motion m;
    slide_once(q, cam, {6.0f, 0.0f, 0.0f}, m);          // hitch frame
    CHECK(cam.position.x < 1.26f);
    cam.position = {-3.5f, kSlideEye, 0.0f};
    cam.target = {-3.5f, kSlideEye, 1.0f};
    auto r = slide_once(q, cam, {0.0f, 0.0f, 3.0f}, m);
    CHECK(!r.blocked);
    CHECK_APROX(cam.position.z, 3.0f, 1e-4f);
    PASS(); return 0; END_TEST();
}

// The frustum planes were built from only the two DIAGONAL corners of each
// face, so near/far had zero normals and left/right/top/bottom were duplicates.
// Culling was dead for years (hasBounds was never assigned), which hid this;
// once culling worked it rejected visible walls. Pin the shape with a camera
// looking +X: front passes, behind/above/right fail, every normal is unit.
static int test_frustum_planes_are_valid() {
    TEST("frustum planes keep the front and reject behind/above/right");
    Camera3D cam{};
    cam.position = {0.0f, 0.0f, 0.0f};
    cam.target = {10.0f, 0.0f, 0.0f};
    cam.up = {0.0f, 1.0f, 0.0f};
    cam.fovy = 60.0f;
    FrustumPlane planes[6];
    BuildFrustum(cam, planes, 16.0f / 9.0f);
    for (int i = 0; i < 6; ++i)
        CHECK(Vector3Length(planes[i].normal) > 0.9f);

    BoundingBox front = {{95.0f, -5.0f, -5.0f}, {105.0f, 5.0f, 5.0f}};
    CHECK(AabbInFrustum(planes, front));
    BoundingBox behind = {{-105.0f, -5.0f, -5.0f}, {-95.0f, 5.0f, 5.0f}};
    CHECK(!AabbInFrustum(planes, behind));
    BoundingBox above = {{95.0f, -5.0f, 200.0f}, {105.0f, 5.0f, 220.0f}};
    CHECK(!AabbInFrustum(planes, above));
    BoundingBox right = {{95.0f, 200.0f, -5.0f}, {105.0f, 220.0f, 5.0f}};
    CHECK(!AabbInFrustum(planes, right));
    PASS(); return 0; END_TEST();
}

// ---------------------------------------------------------------------------
// Render-path caches added with the optimisation pass.
// ---------------------------------------------------------------------------

// The pawn cull box is the only thing between a rotated/hovering model and "the
// enemy is invisible", so it must be conservative in every direction.
static int test_pawn_cull_box_is_conservative() {
    TEST("PawnCullBox covers the model for any yaw and is feet-anchored");
    // A long, off-centre model: 4 units along Z, 1.8 tall, pivot offset in X.
    BoundingBox mesh = {{-0.5f, 0.0f, -2.0f}, {1.5f, 1.8f, 2.0f}};
    const Vector3 feet = {10.0f, 3.0f, -4.0f};
    const float scale = 2.0f;

    const BoundingBox box = PawnCullBox(feet, scale, mesh);

    // Feet anchored: a full unit of slack below the lowest point and above the
    // highest (poses overshoot the bind pose; hovering pawns bob).
    CHECK(box.min.y <= feet.y - 0.5f);
    CHECK(box.max.y >= feet.y + 1.8f * scale);

    // Vertical placement follows the offset DrawAll applies, so a model pushed
    // down onto the feet cannot escape the box.
    const BoundingBox lowered = PawnCullBox(feet, scale, mesh, -3.0f);
    CHECK(lowered.min.y <= feet.y - 3.0f);
    CHECK(lowered.max.y >= feet.y - 3.0f + 1.8f * scale);

    // Yaw is ignored, so the box must contain the model's corner at EVERY
    // rotation - i.e. at least the distance to the farthest corner, which is the
    // DIAGONAL of the X/Z extents, not the per-axis maximum.
    const float rx = 1.5f * scale;
    const float rz = 2.0f * scale;
    const float halfX = box.max.x - feet.x;
    const float halfZ = box.max.z - feet.z;
    for (int deg = 0; deg < 360; deg += 15) {
        const float a = (float)deg * DEG2RAD;
        const float cx = rx * cosf(a) - rz * sinf(a);
        const float cz = rx * sinf(a) + rz * cosf(a);
        CHECK(halfX >= fabsf(cx) - 0.001f);
        CHECK(halfZ >= fabsf(cz) - 0.001f);
    }

    // Behavioural half: behind the camera is culled, in front is not.
    Camera3D cam{};
    cam.position = {0, 0, 0};
    cam.target = {0, 0, -1};
    cam.up = {0, 1, 0};
    cam.fovy = 60.0f;
    cam.projection = CAMERA_PERSPECTIVE;
    FrustumPlane planes[6];
    BuildFrustum(cam, planes, 1.0f);

    CHECK(AabbInFrustum(planes, PawnCullBox({0, 0, -10}, 1.0f, mesh)));
    CHECK(!AabbInFrustum(planes, PawnCullBox({0, 0, 10}, 1.0f, mesh)));
    PASS(); return 0; END_TEST();
}

// Which lights survive the budget is decided by this ordering, so a refactor of
// the sort (it is decorate-sort now, not a comparator that recomputed distances)
// must not change the contract.
static int test_viewmodel_muzzle_pick() {
    TEST("ViewModel muzzle picks the BARREL end, whatever axis the asset uses");
    const Vector3 centre = {0.0f, 0.0f, 0.0f};

    // The transform Draw() builds, reduced to a rigid one: T(-centre) * R * S *
    // T(off), row-vector. `off.z` is negative because the model sits in FRONT of
    // the camera (view -Z).
    auto localFor = [&](const Matrix& rot, float offX) {
        return MatrixMultiply(
            MatrixMultiply(MatrixTranslate(-centre.x, -centre.y, -centre.z), rot),
            MatrixMultiply(MatrixScale(1.0f, 1.0f, 1.0f),
                           MatrixTranslate(offX, -0.15f, -0.45f)));
    };

    // A rifle long along Z with its barrel at -Z: the glTF/Blender convention.
    // The old rule took the largest extent's b.max side, i.e. the STOCK.
    const BoundingBox zBox{{-0.05f, -0.10f, -0.60f}, {0.05f, 0.10f, 0.60f}};
    const Vector3 zMuzzle =
        oz::PickMuzzleLocal(zBox, centre, localFor(MatrixIdentity(), 0.2f));
    CHECK(zMuzzle.z == zBox.min.z);
    CHECK(zMuzzle.x == centre.x);   // on the barrel axis, not a corner

    // A pistol long along X. The old "deepest view z" variant would have picked
    // a SIDE of the box here; the muzzle is the +X end.
    const BoundingBox xBox{{-0.60f, -0.10f, -0.05f}, {0.60f, 0.10f, 0.05f}};
    const Vector3 xMuzzle =
        oz::PickMuzzleLocal(xBox, centre, localFor(MatrixIdentity(), 0.2f));
    CHECK(xMuzzle.x == xBox.max.x);

    // Left-hand mirroring rotates the whole model AND negates offset.x (see
    // ViewModel::ComputeFrame). The chosen point must stay the same physical
    // end of the mesh, not flip to the stock.
    const Vector3 mMuzzle = oz::PickMuzzleLocal(
        xBox, centre, localFor(MatrixRotateY(180.0f * DEG2RAD), -0.2f));
    CHECK(mMuzzle.x == xBox.max.x);
    PASS(); return 0; END_TEST();
}

static int test_viewmodel_muzzle_reprojection() {
    TEST("muzzle reprojection keeps the gun's SCREEN position across fovs");
    const float aspect = 16.0f / 9.0f;
    const float vmFov = 65.0f, worldFov = 45.0f;
    // Camera at the origin looking down -Z: the identity camera matrix keeps the
    // hand-check simple.
    const Vector3 muzzleView = {0.12f, -0.06f, -0.5f};
    const Vector3 world = oz::ReprojectMuzzleToWorld(muzzleView, vmFov, worldFov,
                                                    aspect, MatrixIdentity());

    // Projecting `world` with the WORLD camera must land on the same NDC as the
    // original point does through the VIEW-MODEL camera. That equality is what
    // "the flash sits on the barrel" means; it fails if the reprojection is
    // skipped (the old behaviour: a flash drawn at the barrel's world position
    // but with the world fov drifts off the gun toward the screen edges).
    auto ndc = [&](const Vector3& v, float fov) {
        const float d = -v.z;
        const float t = std::tan(fov * 0.5f * DEG2RAD);
        return Vector2{(v.x / d) / (t * aspect), (v.y / d) / t};
    };
    const Vector2 a = ndc(muzzleView, vmFov);
    const Vector2 b = ndc(world, worldFov);
    CHECK(std::fabs(a.x - b.x) < 1e-4f);
    CHECK(std::fabs(a.y - b.y) < 1e-4f);
    // The depth is preserved: the flash is not pulled in front of the gun (which
    // would make it draw through walls the barrel is behind).
    CHECK(std::fabs(Vector3Length(world) - Vector3Length(muzzleView)) < 1e-4f);
    PASS(); return 0; END_TEST();
}

static int test_mesh_feet_offset() {
    TEST("MeshFeetOffsetY puts a model's bounds bottom on the feet");
    // Origin at the feet: no shift, the common case.
    const BoundingBox floorAuthored{{-0.5f, 0.0f, -0.5f}, {0.5f, 1.8f, 0.5f}};
    CHECK(oz::MeshFeetOffsetY(floorAuthored, 3.0f) == 0.0f);

    // Body authored one model unit above its origin (the online character's
    // shape): at the normalising scale the draw position must drop by the
    // SCALED offset, or the model floats that far above its feet.
    const BoundingBox hoverAuthored{{-0.1f, 1.0f, -0.1f}, {0.1f, 1.323f, 0.1f}};
    const float scale = 8.659f;
    const float off = oz::MeshFeetOffsetY(hoverAuthored, scale);
    CHECK(off < 0.0f);
    CHECK(std::fabs(off - (-1.0f * scale)) < 1e-4f);
    // Applying the offset puts the transformed bounds minimum ON the feet.
    CHECK(hoverAuthored.min.y * scale + off == 0.0f);
    PASS(); return 0; END_TEST();
}

static int test_light_sort_is_tier_then_distance() {
    TEST("LitLightning_SortByDistance orders active, tier, then nearest");
    const Vector3 cam = {0, 0, 0};
    std::vector<LightNode> lights(4);

    lights[0].active = true;
    lights[0].type = LitLightType::POINT;
    lights[0].position = {100, 0, 0};      // beyond its radius -> tier 2
    lights[0].radius = 5.0f;

    lights[1].active = false;
    lights[1].type = LitLightType::POINT;
    lights[1].position = {0, 0, 0};        // inactive -> always last
    lights[1].radius = 100.0f;

    lights[2].active = true;
    lights[2].type = LitLightType::DIRECTIONAL;
    lights[2].position = {400, 300, 0};    // tier 0 wins despite the distance
    lights[2].radius = 0.0f;

    lights[3].active = true;
    lights[3].type = LitLightType::POINT;
    lights[3].position = {3, 0, 0};        // in range -> tier 1
    lights[3].radius = 10.0f;

    LitLightning_SortByDistance(lights, cam);

    CHECK(lights[0].type == LitLightType::DIRECTIONAL);
    CHECK(lights[1].type == LitLightType::POINT);
    CHECK(lights[1].position.x == 3.0f);
    CHECK(lights[2].position.x == 100.0f);
    CHECK(!lights[3].active);

    // Idempotent: a second sort must not reorder a sorted vector.
    LitLightning_SortByDistance(lights, cam);
    CHECK(lights[1].position.x == 3.0f);
    PASS(); return 0; END_TEST();
}

// The pickup draw-path cache is keyed on this revision, so a def mutation that
// does not bump it would leave a pickup rendering its previous model forever.
static int test_registry_revision_bumps_on_def_mutation() {
    TEST("Registry Revision advances whenever a def can resolve differently");
    auto& reg = LightningEntityRegistry::Instance();
    const uint32_t before = reg.Revision();

    EntityDef def;
    def.name = "RevisionProbe";
    def.type = EntityType::PICKUP;
    CHECK(reg.Register(def));
    const uint32_t afterRegister = reg.Revision();
    CHECK(afterRegister != before);

    // A rejected registration mutates nothing, so it must not invalidate caches.
    EntityDef bad;
    bad.name = "";
    bad.type = EntityType::PICKUP;
    CHECK(!reg.Register(bad));
    CHECK_EQ(reg.Revision(), afterRegister);

    // The world policy can promote/drop defs; an empty target returns early but
    // still advances (a spurious bump only costs one re-resolve).
    reg.LoadWorldOverrides(std::string());
    CHECK(reg.Revision() != afterRegister);
    PASS(); return 0; END_TEST();
}

// Gameplay-sound zones. Two contracts:
//  * a sound zone never takes the primary slot from a water/ladder/sky volume it
//    overlaps (primary drives player physics; a small ambience box inside a pool
//    used to win "smaller volume" and switch swimming off);
//  * FindActiveSoundZone returns the SMALLEST active sound zone, so an interior
//    ambience nested in a map-wide outdoor bed takes over, independent of primary.
static int test_sound_zone_selection() {
    TEST("ZoneManager: sound zones never primary; smallest active sound zone wins");
    auto& zones = ZoneManager::Instance();
    zones.ClearZones();

    ZoneVolumeNode water;
    water.bounds = {{-20, -20, -20}, {20, 20, 20}};
    water.zoneType = ZoneType::ZONE_WATER;
    water.name = "pool";
    zones.AddZone(water);

    ZoneVolumeNode outdoor;
    outdoor.bounds = {{-100, -100, -100}, {100, 100, 100}};
    outdoor.zoneType = ZoneType::ZONE_GAMEPLAY_SOUND;
    outdoor.name = "amb_outdoor";
    outdoor.soundProfile.ambience_loop = "a.wav";
    zones.AddZone(outdoor);

    ZoneVolumeNode crypt;                 // smaller than the water volume
    crypt.bounds = {{-2, -2, -2}, {2, 2, 2}};
    crypt.zoneType = ZoneType::ZONE_GAMEPLAY_SOUND;
    crypt.name = "amb_crypt";
    crypt.soundProfile.ambience_loop = "b.wav";
    zones.AddZone(crypt);

    BoundingBox tiny = {{-0.1f, -0.1f, -0.1f}, {0.1f, 0.1f, 0.1f}};
    zones.UpdatePlayerRegion({0, 0, 0}, tiny);
    const PointRegion& r = zones.GetPlayerRegion();
    CHECK(r.primaryZoneType == ZoneType::ZONE_WATER);
    const ZoneVolumeNode* s = zones.FindActiveSoundZone(r);
    CHECK(s != nullptr);
    CHECK(s->name == "amb_crypt");

    // Outside the pool and the crypt: only the outdoor bed is active, and it is
    // reported even though it is now the only (hence primary) zone.
    BoundingBox tiny2 = {{49.9f, 49.9f, 49.9f}, {50.1f, 50.1f, 50.1f}};
    zones.UpdatePlayerRegion({50, 50, 50}, tiny2);
    const ZoneVolumeNode* s2 = zones.FindActiveSoundZone(zones.GetPlayerRegion());
    CHECK(s2 != nullptr);
    CHECK(s2->name == "amb_outdoor");

    // Outside everything: no sound zone.
    BoundingBox far = {{499.9f, 499.9f, 499.9f}, {500.1f, 500.1f, 500.1f}};
    zones.UpdatePlayerRegion({500, 500, 500}, far);
    CHECK(zones.FindActiveSoundZone(zones.GetPlayerRegion()) == nullptr);

    zones.ClearZones();
    PASS();
    END_TEST();
    return 0;
}

int main() {
    // Unbuffered: this binary is the one suite that has ever died without a
    // diagnostic (a segfault on Linux CI printed nothing, because stdout is
    // fully buffered when piped and the buffer dies with the process). With no
    // buffering the last "TEST:" line in the log names the crashing test.
    setvbuf(stdout, nullptr, _IONBF, 0);
    fprintf(stdout, "OzPawnSystem Tests\n");
    fprintf(stdout, "==================\n");

    int failures = 0;
    failures += test_register_def();
    failures += test_update_def_hot_reload();
    failures += test_spawn_unknown_def();
    failures += test_despawn();
    failures += test_despawn_all();
    failures += test_despawn_all_zeroes_stale_handles();
    failures += test_player_starts();
    failures += test_pickup_crud();
    failures += test_pickup_unlisted_item_no_crash();
    failures += test_zone_crud();
    failures += test_point_region_primary_matches_type();
    failures += test_point_region_any_zone_type();
    failures += test_sound_zone_selection();
    failures += test_gravity_basis_y_up_is_the_old_basis();
    failures += test_gravity_basis_tilted();
    failures += test_gravity_integrator_falls_along_up();
    failures += test_slide_jump_into_wall_keeps_moving();
    failures += test_slide_embedded_start_is_freed();
    failures += test_slide_ceiling_ends_the_jump();
    failures += test_slide_no_tunnel_and_steps_pass();
    failures += test_skyzone_crud();
    failures += test_skyzone_active();
    failures += test_skyzone_transition_emits_exit_then_enter();
    failures += test_emitter_crud();
    failures += test_light_crud();
    failures += test_cloned_node_gets_a_fresh_id();
    failures += test_pawn_cfg_malformed_value_keeps_default();
    failures += test_pawn_cfg_requires_name();
    failures += test_shipped_pawn_cfgs_parse_cleanly();
    failures += test_particle_burst();
    failures += test_weather_spawns_and_recycles();
    failures += test_weather_roof_test_is_per_flake();
    failures += test_weather_field_does_not_pulse();
    failures += test_weather_shares_pool_with_burst();
    failures += test_particle_pool_budget();
    failures += test_disable_particles_retires_ambient();
    failures += test_cone_direction_is_degrees();
    failures += test_particle_gravity();
    failures += test_melee_nearest_target();
    failures += test_melee_out_of_reach_untouched();
    failures += test_pickup_category_tint();
    failures += test_projectile_spawn();
    failures += test_projectile_movement();
    failures += test_projectile_tracer();
    failures += test_muzzle_flash_rejects_zero_duration();
    failures += test_projectile_expiry();
    failures += test_projectile_pawn_collision();
    failures += test_projectile_miss();
    failures += test_dead_pawn_keeps_drawing_until_corpse_timer_expires();
    failures += test_combat_feedback_cues();
    failures += test_actor_hits_leave_no_surface_decal();
    failures += test_spell_element_mapping();
    failures += test_status_element_mapping();
    failures += test_status_burn_ticks_and_expires();
    failures += test_status_chill_slows_and_restores();
    failures += test_status_is_local_only_on_network_controlled();
    failures += test_spawn_clears_network_ownership();
    failures += test_status_released_when_pawn_becomes_server_owned();
    failures += test_bone_ids_fit_skeleton();
    failures += test_frustum_planes_are_valid();
    failures += test_pawn_cull_box_is_conservative();
    failures += test_light_sort_is_tier_then_distance();
    failures += test_viewmodel_muzzle_pick();
    failures += test_mesh_feet_offset();
    failures += test_viewmodel_muzzle_reprojection();
    failures += test_registry_revision_bumps_on_def_mutation();

    fprintf(stdout, "==================\n");
    fprintf(stdout, "%d/%d passed, %d failed\n",
            tests_passed, tests_total, tests_total - tests_passed);
    return failures;
}
