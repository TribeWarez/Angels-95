// GameState unit tests — projectile simulation and AMMO pickup.
// No raylib dependency. Compile with SERVER_CXX.
//
// g++ -O0 -g --std=c++20 -I Source -DOMEGA_TEST_ENV \
//   Source/Server/GameState.cpp Source/Network/Network.cpp Source/Log.cpp \
//   tests/GameState.test.cpp \
//   -o test_game_state -lws2_32 -lm

#include "../Source/Server/GameState.hpp"
#include "../Source/Client/Client.hpp"
#include "../Source/Pawn/PickupItems.hpp"
#include "../Source/Script/LightningEntityRegistry.hpp"
#include "../Source/Game/GameManager.hpp"
#include "../Source/Server/WeaponMagazines.hpp"
#include "../Source/Script/LightningScriptParser.hpp"
#include <cstdio>
#include <cstring>
#include <cassert>
#include <string>
#include <vector>
#include <unordered_map>
#include <thread>
#include <chrono>
#include <filesystem>
#include <fstream>

static int tests_total = 0, tests_passed = 0;
#define TEST(name) do { tests_total++; fprintf(stdout, "  TEST: %s ... ", name);
#define PASS() do { tests_passed++; fprintf(stdout, "PASS\n"); } while(0)
#define FAIL(msg) do { fprintf(stdout, "FAIL: %s\n", msg); return 1; } while(0)
#define CHECK(cond) do { if (!(cond)) { fprintf(stdout, "FAIL: %s\n", #cond); return 1; } } while(0)
#define CHECK_EQ(a, b) do { if ((a) != (b)) { fprintf(stdout, "FAIL: expected %d, got %d\n", (int)(b), (int)(a)); return 1; } } while(0)
#define CHECK_STR(a, b) do { std::string _a = (a), _b = (b); if (_a != _b) { \
    fprintf(stdout, "FAIL: expected \"%s\", got \"%s\"\n", _b.c_str(), _a.c_str()); return 1; } } while(0)
#define CHECK_APROX(a, b, eps) do { float diff = (a) - (b); if (diff < 0) diff = -diff; if (diff > (eps)) { fprintf(stdout, "FAIL: expected %f, got %f\n", (float)(b), (float)(a)); return 1; } } while(0)
#define END_TEST() } while(0)

// --- Helpers ---
static WorldState make_test_world(int index) {
    WorldState ws;
    ws.world_index = index;
    ws.name = "test";
    ws.partitions.resize(1);
    ws.partitions[0].id = 0;
    ws.partitions[0].min_x = -1000;
    ws.partitions[0].max_x = 1000;
    ws.partitions[0].min_z = -1000;
    ws.partitions[0].max_z = 1000;
    return ws;
}

// --- Projectile tests (Phase 4) ---

static int test_spawn_projectile() {
    TEST("spawn_projectile creates active projectile in world");
    GameState gs;
    WorldState ws = make_test_world(0);
    gs.spawn_projectile(ws, 1, {0,0,0}, {1,0,0}, 20.0f, 15.0f, 3.0f);
    CHECK_EQ(ws.projectiles.size(), (size_t)1);
    CHECK(ws.projectiles[0].active);
    CHECK_APROX(ws.projectiles[0].velocity.x, 20.0f, 0.001f);
    CHECK_APROX(ws.projectiles[0].damage, 15.0f, 0.001f);
    CHECK_EQ(ws.projectiles[0].owner_id, (uint32_t)1);
    PASS(); return 0; END_TEST();
}

static int test_tick_projectile_movement() {
    TEST("tick_projectiles moves projectile along velocity");
    GameState gs;
    WorldState ws = make_test_world(0);
    gs.spawn_projectile(ws, 1, {0,0,0}, {0,0,-1}, 30.0f, 10.0f, 5.0f);
    gs.tick_projectiles(ws, 1.0f);
    CHECK_APROX(ws.projectiles[0].position.z, -30.0f, 0.001f);
    gs.tick_projectiles(ws, 0.5f);
    CHECK_APROX(ws.projectiles[0].position.z, -45.0f, 0.001f);
    PASS(); return 0; END_TEST();
}

static int test_tick_projectile_expiry() {
    TEST("Projectile deactivates after lifetime");
    GameState gs;
    WorldState ws = make_test_world(0);
    gs.spawn_projectile(ws, 1, {0,0,0}, {1,0,0}, 1.0f, 10.0f, 0.5f);
    gs.tick_projectiles(ws, 0.6f);
    CHECK(ws.projectiles.empty());
    PASS(); return 0; END_TEST();
}

static int test_projectile_hits_npc() {
    TEST("Projectile damages NPC on collision");
    GameState gs;
    WorldState ws = make_test_world(0);
    ServerNPC npc;
    npc.active = true;
    npc.health = 100;
    npc.max_health = 100;
    npc.position = {9, 0, 0};
    ws.global_npcs.push_back(npc);
    gs.spawn_projectile(ws, 1, {0,0,0}, {1,0,0}, 20.0f, 25.0f, 5.0f);
    gs.tick_projectiles(ws, 0.5f); // travels 10 units, distance to NPC = 1 < 2
    CHECK(ws.global_npcs[0].health < 100);
    CHECK(ws.projectiles.empty());
    PASS(); return 0; END_TEST();
}

static int test_projectile_misses_npc() {
    TEST("Projectile does not hit NPC when path diverges");
    GameState gs;
    WorldState ws = make_test_world(0);
    ServerNPC npc;
    npc.active = true;
    npc.health = 100;
    npc.position = {10, 0, 0};
    ws.global_npcs.push_back(npc);
    // Projectile going away from NPC
    gs.spawn_projectile(ws, 1, {0,0,0}, {-1,0,0}, 20.0f, 25.0f, 5.0f);
    gs.tick_projectiles(ws, 1.0f);
    CHECK_EQ(ws.global_npcs[0].health, 100); // unharmed
    PASS(); return 0; END_TEST();
}

static int test_projectile_hits_partition_npc() {
    TEST("Projectile damages NPC in partition");
    GameState gs;
    WorldState ws = make_test_world(0);
    ServerNPC npc;
    npc.active = true;
    npc.health = 80;
    npc.position = {5, 0, 5};
    ws.partitions[0].npcs.push_back(npc);
    gs.spawn_projectile(ws, 1, {0,0,5}, {1,0,0}, 20.0f, 40.0f, 5.0f);
    gs.tick_projectiles(ws, 0.3f);
    CHECK(ws.partitions[0].npcs[0].health < 80);
    PASS(); return 0; END_TEST();
}

// The server used to hit-test players with a 2.0 sphere at the EYE (the camera
// position it receives) while the body is drawn from the feet. Shots at the torso
// and legs missed, and a fast round could step over a body between ticks. Both
// cases are pinned here against the body capsule + swept segment.
static int test_projectile_hits_body_volume() {
    TEST("PvP projectile hits the body (legs and swept), not the eye sphere");
    auto setup = [](GameState& gs, float eyeY, WorldState& ws) -> ServerPlayer* {
        ws.friendly_fire = true;
        ws.world_index = 0;
        const uint32_t owner_id = gs.add_player(1, "Shooter");
        const uint32_t target_id = gs.add_player(2, "Target");
        ServerPlayer* owner = gs.get_player(owner_id);
        ServerPlayer* target = gs.get_player(target_id);
        if (owner) {
            owner->connected = true;
            owner->position = {0, eyeY, 0};
            owner->world_index = 0;
        }
        if (target) {
            target->connected = true;
            target->position = {10, eyeY, 0};
            target->world_index = 0;
            target->health = 100;
        }
        return target;
    };

    // Shot at the LEGS: eye 5.0 => feet 3.0, capsule 3.0..5.8. The round travels
    // at y = 3.5, which the old eye sphere (2.0 at y=5) never covered.
    {
        GameState gs;
        WorldState ws = make_test_world(0);
        ServerPlayer* target = setup(gs, 5.0f, ws);
        CHECK(target != nullptr);
        gs.spawn_projectile(ws, 1, {0, 3.5f, 0}, {1, 0, 0}, 20.0f, 30.0f, 5.0f);
        gs.tick_projectiles(ws, 0.6f);   // 12 units: ends 2 units past the body
        CHECK(target->health < 100);
    }
    // Shot well ABOVE the head must miss: capsule top 5.8 + radius 0.75 < 7.5.
    {
        GameState gs;
        WorldState ws = make_test_world(0);
        ServerPlayer* target = setup(gs, 5.0f, ws);
        CHECK(target != nullptr);
        gs.spawn_projectile(ws, 1, {0, 7.5f, 0}, {1, 0, 0}, 20.0f, 30.0f, 5.0f);
        gs.tick_projectiles(ws, 0.6f);
        CHECK_EQ(target->health, 100);
    }
    // TUNNELLING: one tick moves 30 units, from x=0 to x=30, straight through the
    // body at x=10. A point sample at x=30 is 20 units away and misses.
    {
        GameState gs;
        WorldState ws = make_test_world(0);
        ServerPlayer* target = setup(gs, 5.0f, ws);
        CHECK(target != nullptr);
        gs.spawn_projectile(ws, 1, {0, 4.5f, 0}, {1, 0, 0}, 100.0f, 30.0f, 5.0f);
        gs.tick_projectiles(ws, 0.3f);
        CHECK(target->health < 100);
    }
    PASS(); return 0; END_TEST();
}

// Instant spells are resolved by the SERVER now, against its own NPC copies.
// Before this the server had no spell concept at all, so a cast could not damage
// another player and no peer saw it.
// An NPC must not hit a player who is ABOVE it. The attack test is horizontal
// (dx/dz) because the server has no collision mesh, so a flying/noclipping player
// was "in range" of every enemy they hovered over. The vertical gate skips a
// player whose feet are more than 3 units from the NPC's feet.
static int test_npc_cannot_reach_a_hovering_player() {
    TEST("an NPC cannot attack a player hovering above it");
    GameState gs;
    const uint32_t pid = gs.add_player(41, "Hovering");
    ServerPlayer* p = gs.get_player(pid);
    CHECK(p != nullptr);
    p->connected = true;
    p->world_index = 0;
    p->health = 100;

    WorldState ws = make_test_world(0);
    ServerNPC npc;
    npc.active = true;
    npc.state = NpcState::CHASE;
    npc.position = {0, 0, 0};
    npc.spawn_pos = {0, 0, 0};
    npc.attack_range = 2.0f;
    npc.attack_cooldown = 0;
    npc.attack_cooldown_max = 30;
    npc.damage = 25;
    npc.give_up_range = 1000.0f;
    ws.global_npcs.push_back(npc);

    // Eye at 12 => feet at 10, i.e. ten units above the enemy. Horizontal range
    // is 1 unit, so the old test attacked.
    p->position = {1, 12, 0};
    gs.tick_npcs(ws, 0.1f);
    CHECK_EQ(p->health, 100);

    // Standing beside it (eye at 2 => feet 0): reachable. Reset the FSM first -
    // the missed aggro above dropped it to RETURN.
    ws.global_npcs[0].state = NpcState::CHASE;
    ws.global_npcs[0].attack_cooldown = 0;
    p->position = {1, 2, 0};
    gs.tick_npcs(ws, 0.1f);
    CHECK(p->health < 100);
    PASS(); return 0; END_TEST();
}

static int test_spell_area_damage() {
    TEST("spell_area_damage hits NPCs in radius and spares those outside");
    GameState gs;
    WorldState ws = make_test_world(0);
    ServerNPC nearNpc;
    nearNpc.active = true;
    nearNpc.health = 100;
    nearNpc.position = {10, 0, 0};
    ws.partitions[0].npcs.push_back(nearNpc);
    ServerNPC farNpc;
    farNpc.active = true;
    farNpc.health = 100;
    farNpc.position = {30, 0, 0};
    ws.partitions[0].npcs.push_back(farNpc);

    // Cast from the origin along +X, reach 8 => centre (8,0,0), radius 4.
    const net::NetVec3 origin{0, 0, 0};
    const net::NetVec3 dir{1, 0, 0};
    const int hits = gs.spell_area_damage(ws, 1, origin, dir, 8.0f, 4.0f, 25, 0);
    CHECK_EQ(hits, 1);
    CHECK(ws.partitions[0].npcs[0].health < 100);
    CHECK_EQ(ws.partitions[0].npcs[1].health, 100);

    // Players are only damaged in a friendly-fire world.
    const uint32_t caster = gs.add_player(31, "Caster");
    const uint32_t target = gs.add_player(32, "SpellTarget");
    ServerPlayer* tp = gs.get_player(target);
    CHECK(tp != nullptr);
    tp->connected = true;
    tp->world_index = 0;
    tp->position = {8, 2, 0};   // eye at the blast centre height
    tp->health = 100;
    ServerPlayer* cp = gs.get_player(caster);
    CHECK(cp != nullptr);
    cp->world_index = 0;
    ws.friendly_fire = false;
    gs.spell_area_damage(ws, caster, origin, dir, 8.0f, 4.0f, 25, 0);
    CHECK_EQ(tp->health, 100);   // NPC hits still count; the PLAYER must be spared
    ws.friendly_fire = true;
    const int pvp = gs.spell_area_damage(ws, caster, origin, dir, 8.0f, 4.0f, 25, 0);
    CHECK(pvp >= 1);
    CHECK(tp->health < 100);
    PASS(); return 0; END_TEST();
}

static int test_projectile_avoids_owner() {
    TEST("Projectile does not damage its owner");
    GameState gs;
    // Add owner player
    uint32_t owner_id = gs.add_player(42, "Shooter");
    ServerPlayer* owner = gs.get_player(owner_id);
    CHECK(owner != nullptr);
    owner->connected = true;
    owner->position = {0, 0, 0};
    owner->health = 100;

    WorldState ws = make_test_world(0);
    gs.spawn_projectile(ws, owner_id, {0,0,0}, {0,0,-1}, 1.0f, 50.0f, 5.0f);
    // Tick — projectile barely moves, stays near owner
    gs.tick_projectiles(ws, 0.1f);
    CHECK_EQ(owner->health, 100); // owner should not be damaged
    PASS(); return 0; END_TEST();
}

static int test_projectile_hits_other_player() {
    TEST("Projectile damages other player");
    GameState gs;
    uint32_t owner_id = gs.add_player(1, "Shooter");
    uint32_t target_id = gs.add_player(2, "Target");
    ServerPlayer* owner = gs.get_player(owner_id);
    ServerPlayer* target = gs.get_player(target_id);
    CHECK(owner != nullptr && target != nullptr);
    owner->connected = true;
    owner->position = {0, 0, 0};
    owner->health = 100;
    target->connected = true;
    target->position = {10, 0, 0};
    target->health = 100;

    WorldState ws = make_test_world(0);
    // FIXME: test requires world_index tracking on players
    // For now, this validates the tick_projectiles doesn't crash
    gs.spawn_projectile(ws, owner_id, {0,0,0}, {1,0,0}, 20.0f, 30.0f, 5.0f);
    gs.tick_projectiles(ws, 0.6f);
    // Target at x=10 with velocity 20*0.6=12, projectile should hit near target
    PASS(); return 0; END_TEST();
}

// --- Pickup tests (Phase 5) ---

static int test_ammo_pickup_grants_ammo() {
    TEST("AMMO pickup grants ammo instead of XP");
    GameState gs;
    uint32_t pid = gs.add_player(10, "AmmoCollector");
    ServerPlayer* p = gs.get_player(pid);
    CHECK(p != nullptr);
    CHECK_EQ(p->ammo, 0);

    WorldState ws = make_test_world(0);
    ServerPickup pickup;
    pickup.id = 1;
    pickup.type = PickupType::AMMO;
    pickup.value = 30;
    pickup.active = true;
    pickup.respawnable = true;
    ws.global_pickups.push_back(pickup);
    gs.worlds().push_back(ws);

    PickupType out_type;
    int out_value;
    bool collected = gs.collect_pickup(pid, 1, 0, &out_type, &out_value);
    CHECK(collected);
    CHECK_EQ(out_type == PickupType::AMMO, true);
    CHECK_EQ(p->ammo, 30);
    PASS(); return 0; END_TEST();
}

static int test_ammo_pickup_no_xp_granted() {
    TEST("AMMO pickup does not grant XP");
    GameState gs;
    uint32_t pid = gs.add_player(11, "AmmoOnly");
    ServerPlayer* p = gs.get_player(pid);
    CHECK(p != nullptr);
    int xp_before = p->xp;

    WorldState ws = make_test_world(0);
    ServerPickup pickup;
    pickup.id = 2;
    pickup.type = PickupType::AMMO;
    pickup.value = 50;
    pickup.active = true;
    ws.global_pickups.push_back(pickup);
    gs.worlds().push_back(ws);

    gs.collect_pickup(pid, 2, 0);
    CHECK_EQ(p->ammo, 50);
    CHECK_EQ(p->xp, xp_before);
    PASS(); return 0; END_TEST();
}

// Regression: the client-supplied world index used to be trusted verbatim, so a
// player in world 0 could collect pickups belonging to any other loaded world
// (all shipped worlds are authored near the origin, so their pickup clusters sit
// within collect range of each other).
static int test_collect_pickup_rejects_foreign_world() {
    TEST("collect_pickup rejects a world_index the player is not in");
    GameState gs;
    uint32_t pid = gs.add_player(12, "WrongWorld");
    ServerPlayer* p = gs.get_player(pid);
    CHECK(p != nullptr);

    // Player is in world 0.
    WorldState home = make_test_world(0);
    ServerPickup home_pickup;
    home_pickup.id = 1;
    home_pickup.type = PickupType::COIN;
    home_pickup.value = 5;
    home_pickup.active = true;
    home.global_pickups.push_back(home_pickup);
    gs.worlds().push_back(home);

    // A second world also holding a pickup at the same position and the same id.
    WorldState other = make_test_world(1);
    ServerPickup other_pickup;
    other_pickup.id = 1;
    other_pickup.type = PickupType::COIN;
    other_pickup.value = 500;
    other_pickup.active = true;
    other.global_pickups.push_back(other_pickup);
    gs.worlds().push_back(other);

    // Re-read through GameState: worlds() stores copies, so `home`/`other` go
    // stale the moment they are pushed.
    WorldState* home_w = gs.get_world(0);
    WorldState* other_w = gs.get_world(1);
    CHECK(home_w != nullptr && other_w != nullptr);

    int xp_before = p->xp;

    // Pointing the collect at world 1 must be refused outright.
    bool crossed = gs.collect_pickup(pid, 1, 1);
    CHECK_EQ(crossed, false);
    CHECK_EQ(p->xp, xp_before);
    CHECK_EQ(other_w->global_pickups[0].active, true);

    // The player's own world still works.
    bool ok = gs.collect_pickup(pid, 1, 0);
    CHECK_EQ(ok, true);
    CHECK_EQ(p->xp, xp_before + 5);   // only the home pickup's value applied
    CHECK_EQ(home_w->global_pickups[0].active, false);
    CHECK_EQ(other_w->global_pickups[0].active, true);
    PASS(); return 0; END_TEST();
}

// Regression: the client mitigated with 100/(100+defense) while the server used
// a flat 20% cut, so a connected player took different damage on each end. Both
// now call oz::MitigateDamage; assert the server actually honours defense.
static int test_melee_stamina_and_limits() {
    TEST("Server stamina regenerates and melee limits reject spoofed reports");
    GameState gs;
    gs.add_player(7, "Mele");
    ServerPlayer* p = gs.get_player(7);
    CHECK(p != nullptr);
    CHECK(p->stamina == net::SERVER_MAX_STAMINA);

    // A fresh pool covers a shipped melee cost.
    CHECK(p->stamina >= 18.0f);

    // Regenerates continuously and stops at the ceiling.
    gs.tick(1.0f);
    CHECK(p->stamina == net::SERVER_MAX_STAMINA);

    p->stamina = 10.0f;
    gs.tick(1.0f);
    CHECK(p->stamina > 10.0f);
    CHECK(p->stamina <= net::SERVER_MAX_STAMINA);

    // A pool that cannot cover a swing is what the server's MELEE_HIT gate
    // rejects; drain it and confirm the ordering the handler relies on.
    p->stamina = 5.0f;
    CHECK(!(p->stamina >= 18.0f));

    // The caps are ceilings, not trusts: a client claiming a huge reach or
    // damage is clamped to these.
    CHECK(net::MELEE_MAX_REACH >= 3.5f);      // longest shipped reach
    CHECK(net::MELEE_MAX_REACH <= 5.0f);
    CHECK(net::MELEE_MAX_DAMAGE >= 55);      // etheral_waver's damage
    CHECK(net::MELEE_MAX_DAMAGE <= 500);
    CHECK(net::MELEE_MIN_TICKS >= 1);
    PASS(); return 0; END_TEST();
}

static int test_damage_player_honors_armor() {
    TEST("damage_player mitigates by the shared armor formula");
    GameState gs;
    uint32_t pid = gs.add_player(20, "Armored");
    ServerPlayer* p = gs.get_player(pid);
    CHECK(p != nullptr);

    // No armor: full damage.
    p->health = 100.0f;
    gs.damage_player(*p, 50);
    CHECK_APROX(p->health, 50.0f, 0.01f);

    // defense 100 halves incoming damage (100/(100+100) = 0.5).
    p->health = 100.0f;
    p->armor = 100.0f;
    gs.damage_player(*p, 50);
    CHECK_APROX(p->health, 75.0f, 0.01f);

    // Negative defense must not amplify damage.
    p->health = 100.0f;
    p->armor = -50.0f;
    gs.damage_player(*p, 50);
    CHECK_APROX(p->health, 50.0f, 0.01f);

    // Health floors at zero rather than going negative.
    p->health = 5.0f;
    p->armor = 0.0f;
    gs.damage_player(*p, 50);
    CHECK_EQ(p->health, 0.0f);
    PASS(); return 0; END_TEST();
}

// The server -> client damage path. damage_player used to reduce the server's
// copy only, so the victim's HUD never moved, no hurt/death feedback fired, and
// the 3 s respawn teleport was invisible. The callback is what the server turns
// into PLAYER_STATE.
static int test_damage_notifies_player_state() {
    TEST("damage_player and respawn notify the player-state callback");
    GameState gs;
    uint32_t pid = gs.add_player(30, "Notified");
    ServerPlayer* p = gs.get_player(pid);
    CHECK(p != nullptr);
    p->health = 100.0f;
    p->max_health = 100.0f;

    WorldState ws = make_test_world(0);
    ws.has_spawn = true;
    ws.spawn_x = 5.0f; ws.spawn_y = 1.0f; ws.spawn_z = -5.0f;
    gs.worlds().push_back(ws);

    // NOTE: no CHECK macros inside the lambda. They expand to `return 1;`, which
    // gives the lambda an int return type while other paths fall off the end -
    // undefined behaviour, and GCC emits ud2 there (SIGILL on the success path).
    int damageCalls = 0, respawnCalls = 0, lastDamage = -1;
    bool sawDead = false, respawnAlive = false, respawnFull = false;
    gs.set_on_player_state([&](const ServerPlayer& sp,
                               GameState::PlayerStateEvent ev, int damage) {
        if (ev == GameState::PlayerStateEvent::Damage) {
            damageCalls++;
            lastDamage = damage;
            sawDead = sp.dead;
        } else {
            respawnCalls++;
            respawnAlive = !sp.dead;
            respawnFull = (sp.health == sp.max_health);
        }
    });

    gs.damage_player(*p, 25);
    CHECK_EQ(damageCalls, 1);
    CHECK_EQ(lastDamage, 25);
    CHECK(!sawDead);

    // The killing blow must notify again, this time with dead set.
    gs.damage_player(*p, 500);
    CHECK_EQ(damageCalls, 2);
    CHECK(sawDead);
    CHECK_EQ(p->health, 0.0f);

    // Already dead: no further notifications (damage_player early-outs).
    gs.damage_player(*p, 10);
    CHECK_EQ(damageCalls, 2);

    // The respawn event is what tells the client to follow the server's teleport.
    CHECK(gs.respawn_dead_player(*p));
    CHECK_EQ(respawnCalls, 1);
    CHECK(respawnAlive);
    CHECK(respawnFull);
    CHECK_APROX(p->position.x, 5.0f, 0.01f);
    CHECK_APROX(p->position.z, -5.0f, 0.01f);
    PASS(); return 0; END_TEST();
}

// --- Tier 0: trust / idempotency regressions ---

static int test_add_player_idempotent() {
    TEST("add_player is idempotent for the same id (no duplicate)");
    GameState gs;
    uint32_t a = gs.add_player(7, "First");
    uint32_t b = gs.add_player(7, "Renamed");
    CHECK_EQ(a, (uint32_t)7);
    CHECK_EQ(b, (uint32_t)7);
    CHECK_EQ(gs.player_count(), (int)1);
    ServerPlayer* p = gs.get_player(7);
    CHECK(p != nullptr);
    CHECK_EQ(std::strcmp(p->name, "Renamed"), 0);
    PASS(); return 0; END_TEST();
}

static int test_player_position_flag() {
    TEST("update_player_position flips has_position after first update");
    GameState gs;
    uint32_t id = gs.add_player(3, "Mover");
    ServerPlayer* p = gs.get_player(id);
    CHECK(p != nullptr);
    CHECK_EQ(p->has_position, false);
    gs.update_player_position(id, 1.0f, 2.0f, 3.0f, 0.5f, 0.25f);
    CHECK(p->has_position);
    CHECK_APROX(p->position.x, 1.0f, 0.0001f);
    PASS(); return 0; END_TEST();
}

static int test_npc_death_and_revive() {
    TEST("damage_npc sets DEAD; tick revives after 10s at spawn");
    GameState gs;
    WorldState ws = make_test_world(0);
    ServerNPC npc;
    npc.active = true;
    npc.state = NpcState::CHASE;
    npc.health = 100;
    npc.max_health = 100;
    npc.spawn_pos = {5, 0, 5};
    npc.position = {20, 0, 20}; // dragged away from spawn while chasing
    ws.global_npcs.push_back(npc);

    gs.damage_npc(ws.global_npcs[0], 150, UINT32_MAX);
    CHECK_EQ(ws.global_npcs[0].health, 0);
    CHECK(!ws.global_npcs[0].active);
    CHECK(ws.global_npcs[0].state == NpcState::DEAD);
    // Re-killing a corpse does nothing (no double XP)
    gs.damage_npc(ws.global_npcs[0], 50, UINT32_MAX);

    // 10s of ticking revives the NPC
    for (int i = 0; i < 11; i++) gs.tick_npcs(ws, 1.0f);
    CHECK(ws.global_npcs[0].active);
    CHECK(ws.global_npcs[0].state != NpcState::DEAD);
    CHECK_EQ(ws.global_npcs[0].health, ws.global_npcs[0].max_health);
    CHECK_APROX(ws.global_npcs[0].position.x, 5.0f, 0.001f);
    PASS(); return 0; END_TEST();
}

static int test_player_save_load_roundtrip() {
    TEST("save_player_data / load_player_record round-trip by name");
    {
        GameState gs;
        gs.init_worlds("build_test_gamedata", {"nonexistent_world"}); // captures gamedata_dir
        uint32_t id = gs.add_player(1, "HeroSave");
        ServerPlayer* p = gs.get_player(id);
        CHECK(p != nullptr);
        p->position = {12, 34, 56};
        p->health = 77;
        p->max_health = 120;
        p->mana = 44.0f;
        p->level = 3;
        p->xp = 250;
        p->xp_to_next = 400;
        p->inventory[0] = 5;
        p->ammo = 33.0f;
        strncpy(p->weapon_def[2], "flux_carbine", sizeof(p->weapon_def[2]) - 1);
        p->weapon_ammo[2] = 7;
        p->weapon_magazine[2] = 20;
        gs.save_player_data();
    }
    // Fresh GameState + same-named player restores the stats
    {
        GameState gs2;
        gs2.init_worlds("build_test_gamedata", {"nonexistent_world"});
        uint32_t id = gs2.add_player(9, "HeroSave");
        ServerPlayer* p = gs2.get_player(id);
        CHECK(p != nullptr);
        CHECK_APROX(p->position.x, 12.0f, 0.001f);
        CHECK_APROX(p->position.z, 56.0f, 0.001f);
        CHECK_EQ(p->health, 77);
        CHECK_EQ(p->max_health, 120);
        CHECK_APROX(p->mana, 44.0f, 0.001f);
        CHECK_EQ(p->level, 3);
        CHECK_EQ(p->xp, 250);
        CHECK_EQ(p->inventory[0], 5);
        CHECK_APROX(p->ammo, 33.0f, 0.001f);
        CHECK(std::strcmp(p->weapon_def[2], "flux_carbine") == 0);
        CHECK_EQ(p->weapon_ammo[2], 7);
        CHECK_EQ(p->weapon_magazine[2], 20);
    }
    // Cleanup
    std::remove("build_test_gamedata/Saves/PlayerData.dat");
    PASS(); return 0; END_TEST();
}

static int test_world_seeding_from_file() {
    TEST("init_worlds seeds NPCs/pickups from World.ozone (EngineTest)");
    // Derive the expected counts by re-reading the file rather than hard-coding
    // them. The point of this test is "seeding follows the world file", and a
    // literal count turns every content edit - adding a wave of NPCs to the
    // showcase arena, say - into a failing test that proves nothing.
    size_t wantNpcs = 0, wantPickups = 0;
    {
        FILE* f = fopen("GameData/Worlds/EngineTest/World.ozone", "r");
        if (!f) { fprintf(stdout, "FAIL: cannot open EngineTest World.ozone\n"); return 1; }
        char line[512];
        while (fgets(line, sizeof line, f)) {
            if (strncmp(line, "npc ", 4) == 0) wantNpcs++;
            else if (strncmp(line, "pickup ", 7) == 0) wantPickups++;
        }
        fclose(f);
    }
    CHECK(wantNpcs > 0 && wantPickups > 0);

    GameState gs;
    gs.init_worlds("GameData", {"EngineTest"});
    WorldState* ws = gs.get_world(0);
    CHECK(ws != nullptr);
    CHECK_EQ(ws->global_npcs.size(), wantNpcs);
    CHECK_EQ(ws->global_pickups.size(), wantPickups);
    // Type names come from the file; stats resolved from PawnDefs
    CHECK(!ws->global_npcs[0].typeName.empty());
    CHECK(ws->global_npcs[0].max_health > 0);
    PASS(); return 0; END_TEST();
}

static int test_npc_follows_path_nodes() {
    TEST("NPC PATROL follows the PathNode graph");
    GameState gs;
    WorldState ws = make_test_world(0);
    ServerPathNode a;
    a.name = "A"; a.position = {0, 0, 0}; a.radius = 1.0f; a.next = {"B"};
    ServerPathNode b;
    b.name = "B"; b.position = {10, 0, 0}; b.radius = 1.0f; b.next = {"A"};
    ws.path_nodes.push_back(a);
    ws.path_nodes.push_back(b);

    ServerNPC npc;
    npc.active = true;
    npc.state = NpcState::PATROL;
    npc.position = {0, 0, 0};
    npc.spawn_pos = {0, 0, 0};
    npc.speed = 10.0f;
    npc.aggro_range = 0.0f;
    npc.path_target = 0; // start at node A
    ws.global_npcs.push_back(npc);

    gs.tick_npcs(ws, 0.1f); // at A -> advance to linked node B
    gs.tick_npcs(ws, 0.1f); // move toward B
    CHECK(ws.global_npcs[0].path_target == 1);
    CHECK(ws.global_npcs[0].position.x > 0.0f);
    PASS(); return 0; END_TEST();
}

static int test_resolve_pickup_item_id() {
    TEST("ResolvePickupItemId maps every pickup type onto a valid item id");
    // The mapping must agree with the client's ItemDB, otherwise the server
    // grants an item the client cannot display. ItemDB is only reachable from
    // the client build (it pulls raylib), so this pins the mapping's own
    // invariants; both sides now use the same item_id:: constants.
    CHECK_EQ(ResolvePickupItemId(PickupType::HEALTH, 25).itemId, item_id::HEALTH_VIAL);
    CHECK_EQ(ResolvePickupItemId(PickupType::MANA, 20).itemId, item_id::MANA_VIAL);
    CHECK_EQ(ResolvePickupItemId(PickupType::KEY, 1).itemId, item_id::KEY);
    CHECK_EQ(ResolvePickupItemId(PickupType::COIN, 1).itemId, item_id::COIN);
    CHECK_EQ(ResolvePickupItemId(PickupType::POWERUP, 1).itemId, item_id::POWERUP);
    CHECK_EQ(ResolvePickupItemId(PickupType::WEAPON, 1).itemId, item_id::WEAPON);
    // ARMOR/AMMO previously fell through to `default: break`, leaving itemId
    // -1: the pickup was consumed and hidden for everyone but granted to nobody.
    CHECK_EQ(ResolvePickupItemId(PickupType::ARMOR, 50).itemId, item_id::ARMOR);
    CHECK_EQ(ResolvePickupItemId(PickupType::AMMO, 30).itemId, item_id::AMMO);

    // Psychic energy steps one tier per crystal value: 111 -> 3, 999 -> 11.
    CHECK_EQ(PickupEnergyCrystalId(111), item_id::ENERGY_FIRST);
    CHECK_EQ(PickupEnergyCrystalId(999), item_id::ENERGY_LAST);
    CHECK_EQ(ResolvePickupItemId(PickupType::PSYCHIC, 333).itemId, 5);
    // Out-of-range values clamp into the table rather than escaping it.
    CHECK_EQ(PickupEnergyCrystalId(0), item_id::ENERGY_FIRST);
    CHECK_EQ(PickupEnergyCrystalId(5000), item_id::ENERGY_LAST);

    // Stackables carry the pickup value as quantity, floored at 1.
    CHECK_EQ(ResolvePickupItemId(PickupType::COIN, 7).quantity, 7);
    CHECK_EQ(ResolvePickupItemId(PickupType::COIN, 0).quantity, 1);
    CHECK_EQ(ResolvePickupItemId(PickupType::AMMO, -3).quantity, 1);
    // Non-stackables stay at one regardless of value.
    CHECK_EQ(ResolvePickupItemId(PickupType::HEALTH, 999).quantity, 1);
    PASS(); return 0; END_TEST();
}

// ---------------------------------------------------------------------------
// Pickup id lockstep.
//
// PickupNode::netId (client) and ServerPickup::id (server) are both the
// file-order index of an ENTITY_PICKUP primitive in World.ozone. Nothing
// enforces that: if either side ever enumerates differently, a client's
// "collect pickup N" silently targets a different physical pickup. This walks the
// world file independently and pins both the server's ids and the order the
// client must reproduce.
// ---------------------------------------------------------------------------
static int test_seed_pickup_ids_are_file_order() {
    TEST("seeded pickup ids are the World.ozone file order (netId lockstep)");
    GameState gs;
    gs.init_worlds("GameData", {"EngineTest"});
    WorldState* ws = gs.get_world(0);
    CHECK(ws != nullptr);
    CHECK(!ws->global_pickups.empty());

    // Independent expectation: the Nth `pickup` line in the file is id N.
    std::vector<std::string> fromFile;
    {
        FILE* f = fopen("GameData/Worlds/EngineTest/World.ozone", "r");
        CHECK(f != nullptr);
        char line[512];
        while (fgets(line, sizeof(line), f)) {
            // Match a leading `pickup` token only; indented and commented lines
            // in other sections must not count.
            const char* p = line;
            while (*p == ' ' || *p == '\t') ++p;
            if (strncmp(p, "pickup ", 7) != 0) continue;
            p += 7;
            std::string name;
            while (*p && *p != ' ' && *p != '\r' && *p != '\n') name += *p++;
            if (!name.empty()) fromFile.push_back(name);
        }
        fclose(f);
    }
    CHECK_EQ(fromFile.size(), ws->global_pickups.size());

    for (size_t i = 0; i < fromFile.size(); i++) {
        CHECK_EQ(ws->global_pickups[i].id, (int)i);
        // typeName travels as the optional tail of PICKUP_RESPAWN so a client can
        // tell a server-issued pickup from one it is drawing on its own.
        CHECK_STR(ws->global_pickups[i].typeName, fromFile[i]);
    }
    PASS(); return 0; END_TEST();
}

// ---------------------------------------------------------------------------
// Reject reasons. These were silent `return false`s; the whole point of the enum
// is that each one is distinguishable.
// ---------------------------------------------------------------------------
static int test_collect_pickup_reject_reasons() {
    TEST("collect_pickup names why it refused, for every rejection path");

    GameState gs;
    {
        WorldState ws = make_test_world(0);
        ws.global_pickups.resize(2);
        ws.global_pickups[0].id = 0;
        ws.global_pickups[0].type = PickupType::COIN;
        ws.global_pickups[0].value = 5;
        ws.global_pickups[0].active = true;
        ws.global_pickups[0].position = {0, 0, 0};
        ws.global_pickups[1].id = 1;
        ws.global_pickups[1].type = PickupType::COIN;
        ws.global_pickups[1].value = 5;
        ws.global_pickups[1].active = true;
        ws.global_pickups[1].position = {0, 0, 0};
        gs.worlds().push_back(ws);
    }
    // UNKNOWN_PLAYER
    {
        PickupReject r = PickupReject::NONE;
        CHECK(!gs.collect_pickup(999, 0, 0, nullptr, nullptr, nullptr, 0, &r));
        CHECK(r == PickupReject::UNKNOWN_PLAYER);
    }
    // WRONG_WORLD: the player is in world 0 and asks for world 1.
    {
        gs.add_player(1, "p1", 0, 0);
        PickupReject r = PickupReject::NONE;
        CHECK(!gs.collect_pickup(1, 0, 1, nullptr, nullptr, nullptr, 0, &r));
        CHECK(r == PickupReject::WRONG_WORLD);
    }
    // NOT_FOUND for an id that does not exist.
    {
        PickupReject r = PickupReject::NONE;
        CHECK(!gs.collect_pickup(1, 77, 0, nullptr, nullptr, nullptr, 0, &r));
        CHECK(r == PickupReject::NOT_FOUND);
    }
    // OUT_OF_RANGE: valid id, but the player is far away. This is the case a laggy
    // client legitimately sends, and it used to be indistinguishable from every
    // other failure. Walk there in steps — update_player_position rejects a
    // per-update move over 25 units, which is itself worth remembering when
    // writing a test that relocates a player.
    {
        for (int step = 1; step <= 4; step++)
            CHECK(gs.update_player_position(1, step * 25.0f, 0.0f, 0.0f, 0.0f, 0.0f));
        PickupReject r = PickupReject::NONE;
        CHECK(!gs.collect_pickup(1, 0, 0, nullptr, nullptr, nullptr, 0, &r));
        CHECK(r == PickupReject::OUT_OF_RANGE);
    }
    // Success clears the reason rather than leaving a stale one.
    {
        for (int step = 1; step <= 4; step++)
            CHECK(gs.update_player_position(1, 100.0f - step * 25.0f, 0.0f, 0.0f, 0.0f, 0.0f));
        PickupReject r = PickupReject::NOT_FOUND;
        CHECK(gs.collect_pickup(1, 0, 0, nullptr, nullptr, nullptr, 0, &r));
        CHECK(r == PickupReject::NONE);
        // And the consumed pickup now reports NOT_FOUND, not a success.
        r = PickupReject::NONE;
        CHECK(!gs.collect_pickup(1, 0, 0, nullptr, nullptr, nullptr, 0, &r));
        CHECK(r == PickupReject::NOT_FOUND);
    }
    // Every reason has a distinct, non-empty message (it goes straight into a log).
    {
        const PickupReject all[] = {
            PickupReject::NONE, PickupReject::UNKNOWN_PLAYER, PickupReject::WRONG_WORLD,
            PickupReject::UNKNOWN_WORLD, PickupReject::NOT_FOUND, PickupReject::OUT_OF_RANGE,
            PickupReject::ALREADY_OWNED,
        };
        for (size_t i = 0; i < sizeof(all) / sizeof(all[0]); i++) {
            const char* s = pickup_reject_str(all[i]);
            CHECK(s != nullptr && s[0] != '\0' && std::string(s) != "?");
        }
    }
    PASS(); return 0; END_TEST();
}

// A weapon pickup must not be collectable twice. The old rule only looked for an
// empty hotbar slot, so every respawning WEAPON pickup (30 s) could be taken
// again and again, each time adding another instance of the same gun - and in MP
// the pickup was consumed for everyone even when the collector could not use it.
static int test_weapon_pickup_refuses_duplicate() {
    TEST("collect_pickup refuses a weapon the player already carries");
    GameState gs;
    uint32_t pid = gs.add_player(21, "DupWeapon");

    WorldState ws = make_test_world(0);
    ServerPickup pickup;
    pickup.id = 5;
    pickup.type = PickupType::WEAPON;
    pickup.value = 0;
    pickup.active = true;
    pickup.respawnable = true;
    pickup.position = {0, 0, 0};
    std::strncpy(pickup.weapon_def_name, "rifle_01", sizeof(pickup.weapon_def_name) - 1);
    ws.global_pickups.push_back(pickup);
    gs.worlds().push_back(ws);

    ServerPlayer* p = gs.get_player(pid);
    CHECK(p != nullptr);
    std::strncpy(p->weapon_def[0], "rifle_01", sizeof(p->weapon_def[0]) - 1);

    PickupReject r = PickupReject::NONE;
    CHECK(!gs.collect_pickup(pid, 5, 0, nullptr, nullptr, nullptr, 0, &r));
    CHECK(r == PickupReject::ALREADY_OWNED);
    // The pickup is UNTOUCHED: someone without the rifle can still take it.
    // NOTE: worlds() holds a COPY of `ws`, so every later edit has to go through
    // it - renaming the local `ws` would leave the GameState holding "rifle_01".
    CHECK(gs.worlds()[0].global_pickups[0].active);

    // A different weapon is still collectable.
    std::strncpy(gs.worlds()[0].global_pickups[0].weapon_def_name, "automag",
                 sizeof(gs.worlds()[0].global_pickups[0].weapon_def_name) - 1);
    r = PickupReject::NONE;
    CHECK(gs.collect_pickup(pid, 5, 0, nullptr, nullptr, nullptr, 0, &r));
    CHECK(r == PickupReject::NONE);
    CHECK(!gs.worlds()[0].global_pickups[0].active);
    PASS(); return 0; END_TEST();
}

// Death takes every weapon (and the legacy inventory flags) with it. The client
// strips its hotbar on the same event; this is the copy that survives a
// reconnect and that the duplicate-pickup rule above reads.
static int test_death_clears_loadout() {
    TEST("death clears weapon_def/ammo and the legacy inventory");
    GameState gs;
    uint32_t pid = gs.add_player(22, "LosesAll");
    ServerPlayer* p = gs.get_player(pid);
    CHECK(p != nullptr);

    std::strncpy(p->weapon_def[0], "rifle_01", sizeof(p->weapon_def[0]) - 1);
    std::strncpy(p->weapon_def[3], "shotgun_01", sizeof(p->weapon_def[3]) - 1);
    p->weapon_ammo[0] = 17;
    p->weapon_magazine[0] = 30;
    p->inventory[2] = 1;

    gs.damage_player(*p, 100000);
    CHECK(p->dead);
    CHECK_EQ(p->weapon_def[0][0], '\0');
    CHECK_EQ(p->weapon_def[3][0], '\0');
    CHECK_EQ(p->weapon_ammo[0], 0);
    CHECK_EQ(p->weapon_magazine[0], 0);
    CHECK_EQ(p->inventory[2], 0);
    PASS(); return 0; END_TEST();
}

static int test_kill_callback_names_both_players() {
    TEST("set_on_player_kill reports credited kills and uncredited deaths once");
    GameState gs;
    uint32_t killer = gs.add_player(23, "Killer");
    uint32_t victim = gs.add_player(24, "Victim");
    ServerPlayer* k = gs.get_player(killer);
    ServerPlayer* v = gs.get_player(victim);
    CHECK(k && v);

    int calls = 0;
    uint32_t last_killer = 0, last_victim = 0;
    gs.set_on_player_kill([&](uint32_t kid, uint32_t vid) {
        calls++;
        last_killer = kid;
        last_victim = vid;
    });

    gs.damage_player(*v, 100000, killer);
    CHECK_EQ(calls, 1);
    CHECK_EQ(last_killer, killer);
    CHECK_EQ(last_victim, victim);

    // A suicide reports no killer (UINT32_MAX) but still reports the death.
    gs.damage_player(*k, 100000, killer);
    CHECK_EQ(calls, 2);
    CHECK(last_killer == UINT32_MAX);
    CHECK_EQ(last_victim, killer);
    PASS(); return 0; END_TEST();
}

// ---------------------------------------------------------------------------
// Full loopback round trip: the real OmegaClient against a net::NetworkServer
// running the production collect rules.
//
// This is the regression test for "pickups do not work in multiplayer". The bug
// lived in the seam between three lists (the server's, the client's shadow copy,
// and the drawn PickupNodes) and none of the individual hops was wrong, so it can
// only be caught end to end.
// ---------------------------------------------------------------------------
namespace {

// Mirrors Server.cpp's PICKUP_COLLECT handler: collect, then broadcast the grant,
// and on refusal log the reason and answer with a re-sync snapshot.
struct PickupTestServer {
    GameState gs;
    net::NetworkServer server;
    std::vector<std::string> log;

    void send_snapshot(const net::NetworkPlayer& player, int world_index) {
        gs.for_each_pickup(world_index, [&](WorldState&, ServerPickup& p) {
            net::PickupRespawnData prd{};
            prd.pickup_id = p.id;
            prd.world_index = world_index;
            prd.position = {p.position.x, p.position.y, p.position.z};
            prd.type = static_cast<int>(p.type);
            prd.value = p.value;
            strncpy(prd.typeName, p.typeName, sizeof(prd.typeName) - 1);
            prd.active = p.active ? 1 : 0;
            net::NetworkMessage m{};
            m.magic = net::MAGIC;
            m.type = static_cast<uint32_t>(net::MessageType::PICKUP_RESPAWN);
            m.size = sizeof(prd);
            m.sequence = 0;
            m.timestamp = 0;
            memcpy(m.payload, &prd, sizeof(prd));
            server.send_message(const_cast<net::NetworkPlayer&>(player), m);
        });
    }

    void on_join(net::NetworkPlayer& player) {
        gs.add_player(player.id, player.name, 0, 0);
        ServerPlayer* sp = gs.get_player(player.id);
        send_snapshot(player, sp ? sp->world_index : 0);
    }

    void on_message(const net::NetworkMessage& msg, const net::NetworkPlayer& sender) {
        auto type = static_cast<net::MessageType>(msg.type);
        if (type == net::MessageType::PICKUP_COLLECT) {
            if (msg.size < sizeof(net::PickupCollectData)) return;
            net::PickupCollectData pcd;
            memcpy(&pcd, msg.payload, sizeof(pcd));
            PickupType ptype;
            int pvalue;
            PickupReject why = PickupReject::NONE;
            if (!gs.collect_pickup(sender.id, pcd.pickup_id, pcd.world_index,
                                   &ptype, &pvalue, nullptr, 0, &why)) {
                log.push_back(std::string("refused:") + pickup_reject_str(why));
                ServerPlayer* sp = gs.get_player(sender.id);
                if (sp) send_snapshot(sender, sp->world_index);
                return;
            }
            const PickupGrant grant = ResolvePickupItemId(ptype, pvalue);
            net::PickupCollectedData out{};
            out.player_id = sender.id;
            out.pickup_id = pcd.pickup_id;
            out.world_index = pcd.world_index;
            out.item_id = grant.itemId;
            out.quantity = grant.quantity;
            net::NetworkMessage m{};
            m.magic = net::MAGIC;
            m.type = static_cast<uint32_t>(net::MessageType::PICKUP_COLLECTED);
            m.size = sizeof(out);
            m.sequence = 0;
            m.timestamp = 0;
            memcpy(m.payload, &out, sizeof(out));
            server.broadcast_message(m);
            return;
        }
        if (type == net::MessageType::PICKUP_RESYNC) {
            log.push_back("resync");
            ServerPlayer* sp = gs.get_player(sender.id);
            if (sp) send_snapshot(sender, sp->world_index);
            return;
        }
        if (type == net::MessageType::PLAYER_UPDATE) {
            if (msg.size < sizeof(net::PlayerUpdateData)) return;
            net::PlayerUpdateData pud;
            memcpy(&pud, msg.payload, sizeof(pud));
            gs.update_player_position(sender.id, pud.position.x, pud.position.y,
                                      pud.position.z, pud.yaw, pud.pitch);
        }
    }
};

// NetworkServer binds its own socket in start(), so ask the library for a free
// port rather than guessing one.
uint16_t find_free_port_for_test() { return net::find_free_port(); }

// Pump both ends until `pred` is satisfied or we run out of patience.
template <typename Pred>
bool pump_until(net::NetworkServer& server, OmegaClient& client, Pred pred,
                int max_ms = 4000) {
    for (int i = 0; i < max_ms / 5; i++) {
        server.update();
        client.update(0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
        if (pred()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    server.update();
    client.update(0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
    return pred();
}

} // namespace

static int test_pickup_loopback_roundtrip() {
    TEST("pickup: join snapshot, collect, grant, and the drawn node is hidden");

    const uint16_t port = find_free_port_for_test();
    CHECK(port != 0);

    PickupTestServer ts;
    {
        WorldState ws = make_test_world(0);
        ServerPickup p;
        p.id = 0;
        p.type = PickupType::COIN;
        p.value = 7;
        p.active = true;
        p.position = {0, 0, 0};
        strncpy(p.typeName, "Coin", sizeof(p.typeName) - 1);
        ws.global_pickups.push_back(p);
        ts.gs.worlds().push_back(ws);
    }

    net::ServerCallbacks scb;
    scb.on_player_join = [&ts](net::NetworkPlayer& pl) { ts.on_join(pl); };
    scb.on_message_received = [&ts](const net::NetworkMessage& m, const net::NetworkPlayer& s) {
        ts.on_message(m, s);
    };
    ts.server.set_callbacks(scb);
    CHECK(ts.server.init(port));
    CHECK(ts.server.start());

    OmegaClient client;
    CHECK(client.connect("127.0.0.1", port));

    CHECK(pump_until(ts.server, client, [&] { return client.is_connected(); }));

    // The join snapshot must arrive: the pickup is in the client's view, active,
    // with the world index the server assigned and the authored name from the
    // optional tail.
    CHECK(pump_until(ts.server, client, [&] {
        auto p = client.pickups();
        return !p.empty();
    }));
    {
        auto p = client.pickups();
        CHECK_EQ(p.size(), (size_t)1);
        CHECK_EQ(p[0].id, 0);
        CHECK_EQ(p[0].world_index, 0);
        CHECK(p[0].active);
        CHECK_STR(p[0].typeName, "Coin");
    }

    // Grant notification wired to the same callback the game loop uses.
    int granted_item = -1, granted_qty = -1;
    int pickup_updates = 0;
    client.set_on_item_collected([&](int id, int qty) { granted_item = id; granted_qty = qty; });
    client.set_on_pickups_changed([&](const std::vector<ClientPickup>&) { pickup_updates++; });

    // Stand next to the pickup, then walk over it.
    pump_until(ts.server, client, [] { return false; }, 100);
    client.send_pickup_collect(0, 0, nullptr);

    CHECK(pump_until(ts.server, client, [&] { return granted_item > 0; }));
    CHECK_EQ(granted_item, item_id::COIN);
    CHECK_EQ(granted_qty, 7);       // COIN carries its value as the stack size

    // The client's view must be marked inactive, and the consumer notified, so the
    // drawn PickupNode can be hidden. This is the assertion the original bug
    // failed: the flag was set on a list nothing rendered.
    CHECK(pump_until(ts.server, client, [&] { return pickup_updates > 0; }));
    {
        auto p = client.pickups();
        CHECK_EQ(p.size(), (size_t)1);
        CHECK(!p[0].active);
    }

    // Collecting it again is refused and must NOT grant a second time. The server
    // answers the refusal with a snapshot rather than silence.
    granted_item = -1;
    client.send_pickup_collect(0, 0, nullptr);
    CHECK(pump_until(ts.server, client, [&] {
        for (const auto& s : ts.log) if (s.rfind("refused:", 0) == 0) return true;
        return false;
    }));
    CHECK_EQ(granted_item, -1);

    // And an explicit re-sync request works, for the client that knows it is out
    // of step without having attempted a collect.
    const size_t before = ts.log.size();
    client.request_pickup_resync();
    CHECK(pump_until(ts.server, client, [&] {
        for (size_t i = before; i < ts.log.size(); i++)
            if (ts.log[i] == "resync") return true;
        return false;
    }));

    client.disconnect();
    ts.server.stop();
    PASS(); return 0; END_TEST();
}

static int test_pickup_state_cleared_on_disconnect() {
    TEST("pickup state does not survive a disconnect");
    // Rejoining a different server previously started from the previous server's
    // list, and any unanswered collect was still queued — so a pickup the new
    // server never issued could still grant an item.
    const uint16_t port = find_free_port_for_test();
    CHECK(port != 0);

    PickupTestServer ts;
    {
        WorldState ws = make_test_world(0);
        ServerPickup p;
        p.id = 0;
        p.type = PickupType::COIN;
        p.value = 7;
        p.active = true;
        p.position = {0, 0, 0};
        ws.global_pickups.push_back(p);
        ts.gs.worlds().push_back(ws);
    }
    net::ServerCallbacks scb;
    scb.on_player_join = [&ts](net::NetworkPlayer& pl) { ts.on_join(pl); };
    scb.on_message_received = [&ts](const net::NetworkMessage& m, const net::NetworkPlayer& s) {
        ts.on_message(m, s);
    };
    ts.server.set_callbacks(scb);
    CHECK(ts.server.init(port));
    CHECK(ts.server.start());

    OmegaClient client;
    CHECK(client.connect("127.0.0.1", port));
    CHECK(pump_until(ts.server, client, [&] {
        return client.is_connected() && !client.pickups().empty();
    }));

    // Queue a collect that the server will never answer, then drop the link.
    client.send_pickup_collect(0, 0, nullptr);
    client.disconnect();
    ts.server.update();

    CHECK(client.pickups().empty());
    CHECK(!client.has_pickup_world(0));
    // The dropped link also invalidates the session: a reconnect must re-handshake
    // rather than assume it is still joined.
    CHECK(!client.is_connected());

    ts.server.stop();
    PASS(); return 0; END_TEST();
}

static int test_pickup_respawn_tail_is_optional() {
    TEST("PICKUP_RESPAWN without the typeName tail is still accepted");
    // The tail is optional on purpose (see kPickupRespawnSizeBase). Requiring
    // sizeof() made a client drop every message from a server that predates the
    // field — silently, which is how a whole world's pickups vanish at once.
    CHECK(net::kPickupRespawnSizeBase < sizeof(net::PickupRespawnData));

    const uint16_t port = find_free_port_for_test();
    CHECK(port != 0);

    net::NetworkServer server;
    int seed = 0;
    net::ServerCallbacks scb;
    scb.on_player_join = [&server, &seed](net::NetworkPlayer& pl) {
        // Hand-roll a message carrying ONLY the base layout.
        net::PickupRespawnData prd{};
        prd.pickup_id = 3;
        prd.world_index = 0;
        prd.position = {1.0f, 2.0f, 3.0f};
        prd.type = static_cast<int>(PickupType::COIN);
        prd.value = 7;
        net::NetworkMessage m{};
        m.magic = net::MAGIC;
        m.type = static_cast<uint32_t>(net::MessageType::PICKUP_RESPAWN);
        m.size = net::kPickupRespawnSizeBase;   // tail deliberately omitted
        m.sequence = 0;
        m.timestamp = 0;
        memcpy(m.payload, &prd, m.size);
        server.send_message(const_cast<net::NetworkPlayer&>(pl), m);
        ++seed;
    };
    server.set_callbacks(scb);
    CHECK(server.init(port));
    CHECK(server.start());

    OmegaClient client;
    CHECK(client.connect("127.0.0.1", port));
    CHECK(pump_until(server, client, [&] {
        return seed > 0 && !client.pickups().empty();
    }));
    {
        auto p = client.pickups();
        CHECK_EQ(p.size(), (size_t)1);
        CHECK_EQ(p[0].id, 3);
        CHECK_EQ(p[0].value, 7);
        // Absent tail reads as empty, never as garbage or an over-read.
        CHECK_STR(p[0].typeName, "");
        // ...and an absent `active` tail means ACTIVE (a legacy server only ever
        // sent live pickups), never hidden.
        CHECK(p[0].active);
    }
    client.disconnect();
    server.stop();
    PASS(); return 0; END_TEST();
}

static int test_pickup_snapshot_carries_inactive_state() {
    TEST("pickup snapshot includes consumed entries so they are hidden, not uncollectable");
    // The server contract: for_each_pickup walks consumed entries too. Sending
    // active ones only is why a rifle another player had already taken stayed
    // DRAWN on a joiner's screen forever (the client renders its own World.ozone
    // copy) while every walk-over was refused NOT_FOUND.
    {
        GameState gs;
        WorldState ws = make_test_world(0);
        ServerPickup live{};
        live.id = 1;
        live.type = PickupType::COIN;
        live.value = 1;
        live.active = true;
        ServerPickup taken{};
        taken.id = 2;
        taken.type = PickupType::WEAPON;
        taken.active = false;
        strncpy(taken.typeName, "rifle_01", sizeof(taken.typeName) - 1);
        ws.global_pickups.push_back(live);
        ws.global_pickups.push_back(taken);
        gs.worlds().push_back(ws);

        int seen = 0, inactive = 0;
        gs.for_each_pickup(0, [&](WorldState&, ServerPickup& p) {
            seen++;
            if (!p.active) inactive++;
        });
        CHECK_EQ(seen, 2);
        CHECK_EQ(inactive, 1);
    }

    // The wire contract: the optional trailing `active` byte is honoured, and 0
    // reaches the client as "hidden". Without it the client keeps the node live.
    const uint16_t port = find_free_port_for_test();
    CHECK(port != 0);

    net::NetworkServer server;
    int seed = 0;
    net::ServerCallbacks scb;
    scb.on_player_join = [&server, &seed](net::NetworkPlayer& pl) {
        net::PickupRespawnData prd{};
        prd.pickup_id = 9;
        prd.world_index = 0;
        prd.position = {4.0f, 5.0f, 6.0f};
        prd.type = static_cast<int>(PickupType::WEAPON);
        prd.value = 1;
        strncpy(prd.typeName, "rifle_01", sizeof(prd.typeName) - 1);
        prd.active = 0;   // already collected by someone else
        net::NetworkMessage m{};
        m.magic = net::MAGIC;
        m.type = static_cast<uint32_t>(net::MessageType::PICKUP_RESPAWN);
        m.size = sizeof(prd);
        m.sequence = 0;
        m.timestamp = 0;
        memcpy(m.payload, &prd, sizeof(prd));
        server.send_message(const_cast<net::NetworkPlayer&>(pl), m);
        ++seed;
    };
    server.set_callbacks(scb);
    CHECK(server.init(port));
    CHECK(server.start());

    OmegaClient client;
    CHECK(client.connect("127.0.0.1", port));
    CHECK(pump_until(server, client, [&] {
        return seed > 0 && !client.pickups().empty();
    }));
    {
        auto p = client.pickups();
        CHECK_EQ(p.size(), (size_t)1);
        CHECK_EQ(p[0].id, 9);
        CHECK(!p[0].active);
        CHECK_STR(p[0].typeName, "rifle_01");
    }
    client.disconnect();
    server.stop();
    PASS(); return 0; END_TEST();
}

// ---------------------------------------------------------------------------
// The three-lists reconciliation rule, exercised directly.
//
// Pickup ids restart at 0 in every world, so a snapshot is only meaningful once
// scoped to one world. Main.cpp's set_on_pickups_changed lambda does that
// filtering; this pins the rule so a future caller cannot hand
// PawnSystem::ApplyPickupNetState a merged list and get whichever world happened
// to be appended last.
//
// The stand-in for PickupNode is deliberate: that struct pulls in raylib
// (Vector3) and this suite is raylib-free. Only the id/active pair matters here.
// ---------------------------------------------------------------------------
struct NetPickupLite {
    int netId = -1;
    bool active = true;
};

static int test_pickup_net_state_is_world_scoped() {
    TEST("pickup ids restart per world, so the net snapshot must be world-scoped");
    // The premise: two worlds legitimately both have a pickup id 3.
    {
        GameState gs;
        WorldState a = make_test_world(0);
        WorldState b = make_test_world(1);
        for (WorldState* w : {&a, &b}) {
            ServerPickup p;
            p.id = 3;
            p.type = PickupType::COIN;
            p.value = 1;
            p.active = true;
            w->global_pickups.push_back(p);
        }
        gs.worlds().push_back(a);
        gs.worlds().push_back(b);
        CHECK_EQ(gs.get_world(0)->global_pickups[0].id,
                 gs.get_world(1)->global_pickups[0].id);
    }
    // The consequence, spelled out: reconciling a merged snapshot would let the
    // last world's entry decide both. This is why the filter lives at the call
    // site, and why ApplyPickupNetState documents `net` as already scoped.
    {
        std::vector<NetPickupLite> merged;
        for (int world = 0; world < 2; world++) {
            NetPickupLite n;
            n.netId  = 3;                    // same id in both worlds
            n.active = (world == 1);         // world 1 consumed it
            merged.push_back(n);
        }
        std::unordered_map<int, bool> collapsed;
        for (const auto& n : merged) collapsed[n.netId] = n.active;
        CHECK_EQ(collapsed.size(), (size_t)1);   // world 0's entry is lost
        CHECK(collapsed[3]);                    // ...and world 1's state decides it

        // Scoped per world, the two stay distinct.
        std::unordered_map<int, bool> w0, w1;
        for (const auto& n : merged) (n.active ? w1 : w0)[n.netId] = n.active;
        CHECK_EQ(w0.size(), (size_t)1);
        CHECK_EQ(w1.size(), (size_t)1);
    }
    PASS(); return 0; END_TEST();
}

// ---------------------------------------------------------------------------
// Source-text lint: no printf-style log call passes the SAME identifier twice
// in a row. That is the shape of the "server full (%u/%u)" bug, which logged
// m_max_players twice and therefore read 32/32 at every occupancy. Two hand-
// maintained artefacts (the format string and the argument list) cannot be
// checked against each other in one language, so the source is read as text.
// ---------------------------------------------------------------------------
static std::string ReadSourceFile(const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f) return std::string();
    std::string out; char buf[4096]; size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) out.append(buf, n);
    fclose(f);
    return out;
}

static int scan_duplicate_log_args(const std::string& src, std::vector<std::string>& outBad) {
    static const char* macros[] = {"OZ_WARN(", "OZ_INFO(", "OZ_ERROR("};
    int flagged = 0;
    for (const char* m : macros) {
        size_t pos = 0;
        while ((pos = src.find(m, pos)) != std::string::npos) {
            size_t open = pos + std::strlen(m) - 1;   // the '('
            // Balanced scan to the matching ')'.
            int depth = 0; size_t i = open; bool inStr = false, inChr = false;
            for (; i < src.size(); i++) {
                char ch = src[i];
                if (inStr) { if (ch == '\\') i++; else if (ch == '"') inStr = false; continue; }
                if (inChr) { if (ch == '\\') i++; else if (ch == '\'') inChr = false; continue; }
                if (ch == '"') { inStr = true; continue; }
                if (ch == '\'') { inChr = true; continue; }
                if (ch == '(') depth++;
                else if (ch == ')') { depth--; if (depth == 0) break; }
            }
            std::string args = src.substr(open + 1, i - open - 1);
            // Split at top-level commas.
            std::vector<std::string> parts;
            int d = 0; bool s2 = false, c2 = false; size_t start = 0;
            for (size_t k = 0; k <= args.size(); k++) {
                char ch = (k < args.size()) ? args[k] : ',';
                if (s2) { if (ch == '\\') k++; else if (ch == '"') s2 = false; continue; }
                if (c2) { if (ch == '\\') k++; else if (ch == '\'') c2 = false; continue; }
                if (ch == '"') s2 = true;
                else if (ch == '\'') c2 = true;
                else if (ch == '(' || ch == '[' || ch == '{') d++;
                else if (ch == ')' || ch == ']' || ch == '}') d--;
                else if (ch == ',' && d == 0) { parts.push_back(args.substr(start, k - start)); start = k + 1; }
            }
            auto trim = [](std::string s) {
                size_t b = s.find_first_not_of(" \t\r\n");
                size_t e = s.find_last_not_of(" \t\r\n");
                if (b == std::string::npos) return std::string();
                return s.substr(b, e - b + 1);
            };
            for (size_t p = 1; p < parts.size(); p++) {
                std::string a = trim(parts[p - 1]), b = trim(parts[p]);
                if (a.empty() || b.empty() || a != b) continue;
                // Only flag identifier-like duplicates; a repeated literal is
                // legitimate (e.g. a format string containing "%d %d").
                if (a.find_first_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_") != std::string::npos) {
                    outBad.push_back(a);
                    flagged++;
                }
            }
            pos = i + 1;
        }
    }
    return flagged;
}

static int test_log_calls_have_no_duplicate_args() {
    TEST("No OZ_WARN/INFO/ERROR passes the same identifier twice in a row");

    // Self-check first: the scanner MUST fire on the exact bug it exists to
    // catch, or a silently-broken lint would pass forever.
    {
        std::vector<std::string> bad;
        int n = scan_duplicate_log_args(
            "OZ_WARN(\"server full (%u/%u)\", m_max_players, m_max_players);\n", bad);
        CHECK(n == 1);
    }

    static const char* files[] = {
        "Source/Server/GameState.cpp",
        "Source/Server/Server.cpp",
        "Source/Server/Master/Master.cpp",
    };
    int flagged = 0, missing = 0;
    for (const char* path : files) {
        std::string src = ReadSourceFile(path);
        if (src.empty()) { missing++; continue; }
        std::vector<std::string> bad;
        int n = scan_duplicate_log_args(src, bad);
        for (const auto& ident : bad)
            fprintf(stdout, "FAIL: %s: log call passes '%s' twice in a row\n",
                    path, ident.c_str());
        flagged += n;
    }
    if (missing == (int)(sizeof(files) / sizeof(files[0]))) {
        printf("  SKIP  log-arg lint (source files not found from cwd)\n");
        return 0;
    }
    CHECK(flagged == 0);
    PASS(); return 0; END_TEST();
}

static int test_objective_id_fits_wire_field() {
    TEST("Objective ids fit OBJECTIVE_STATE's fixed id[32] field");

    // The wire struct's field, pinned: the send site strncpy's into it, so an
    // id of kObjectiveIdMax or more chars truncates silently mid-campaign.
    CHECK_EQ((int)net::kObjectiveIdMax, 32);

    // Shipped ids (def names) top out at 24 chars.
    CHECK(net::ObjectiveIdFits("Objective_CollectRelics"));
    CHECK(net::ObjectiveIdFits("Objective_ClearArea"));
    CHECK(net::ObjectiveIdFits("ClearArea"));

    // Boundary: 31 chars + NUL fits, 32 chars does not.
    CHECK(net::ObjectiveIdFits(std::string(31, 'x')));
    CHECK(!net::ObjectiveIdFits(std::string(32, 'x')));
    CHECK(!net::ObjectiveIdFits(std::string(64, 'y')));
    CHECK(net::ObjectiveIdFits(""));
    PASS(); return 0; END_TEST();
}

// --- --mission starting-mission pin (Phase 4) ---

static int test_starting_mission_flag_roundtrip() {
    TEST("--mission round-trips; IsFrontier is the shared frontier predicate");
    GameState gs;
    CHECK(gs.starting_mission().empty());
    gs.set_starting_mission("Sektor_02_MegacityGrid");
    CHECK_STR(gs.starting_mission(), "Sektor_02_MegacityGrid");

    // IsFrontier is what BOTH join placement and Server's transition loop read,
    // so each of its three clauses gets pinned here rather than at the callers.
    WorldState ws = make_test_world(1);
    WorldState::Objective o; o.id = "Obj"; o.type = "kill"; o.target = 1;
    ws.objectives.push_back(o);
    CHECK(GameState::IsFrontier(ws));
    ws.mission_skipped = true;                      // behind a --mission start
    CHECK(!GameState::IsFrontier(ws));
    ws.mission_skipped = false;
    ws.mission_transitioned = true;                 // already played/advanced
    CHECK(!GameState::IsFrontier(ws));
    ws.mission_transitioned = false;
    ws.objectives.clear();                          // plain co-op world
    CHECK(!GameState::IsFrontier(ws));
    PASS(); return 0; END_TEST();
}

// A skipped world must never be handed to a joiner: that is the whole difference
// between "--mission starts the arc here" and "start where you asked, then get
// yanked back to mission 1 by the next join".
static int test_starting_mission_pins_frontier() {
    TEST("mission_skipped worlds are never the join frontier");
    GameState gs;
    gs.set_campaign_enabled(true);
    for (int i = 0; i < 3; i++) {
        WorldState ws = make_test_world(i);
        WorldState::Objective o; o.id = "Obj"; o.type = "kill"; o.target = 1;
        ws.objectives.push_back(o);
        gs.worlds().push_back(ws);
    }
    CHECK_EQ(gs.current_mission_world_index(), 0);

    gs.worlds()[0].mission_skipped = true;          // as --mission would mark them
    gs.worlds()[1].mission_skipped = true;
    CHECK_EQ(gs.current_mission_world_index(), 2);

    gs.worlds()[2].mission_transitioned = true;     // arc complete -> world 0
    CHECK_EQ(gs.current_mission_world_index(), 0);
    PASS(); return 0; END_TEST();
}

// Integration: --mission resolves through the real GameManager and marks every
// EARLIER mission world skipped. Reads the real GameData hierarchy (like
// tests/GameManager.test.cpp), so it may run last.
static int test_starting_mission_skips_earlier_worlds() {
    TEST("--mission skips every earlier mission world (real hierarchy)");
    LightningEntityRegistry::Instance().Init();
    auto& gm = oz::game::GameManager::Instance();
    gm.Init();
    CHECK(gm.Loaded());
    // A mission that is NOT the campaign's first, so the walk has work to do.
    CHECK_STR(gm.FirstMissionWorld(), "Sektor_01_SilentPines");
    CHECK_STR(gm.MissionWorld("Sektor_03_AegisBaseAlpha"), "Sektor_03_AegisBaseAlpha");
    CHECK(!gm.NextMissionWorld("Sektor_02_MegacityGrid").empty());

    GameState gs;
    gs.set_campaign_enabled(true);
    gs.set_starting_mission("Sektor_03_AegisBaseAlpha");
    gs.init_worlds("GameData", {"Sektor_01_SilentPines",
                                "Sektor_02_MegacityGrid",
                                "Sektor_03_AegisBaseAlpha"});

    CHECK_EQ(gs.world_count(), 3);
    CHECK(gs.worlds()[0].mission_skipped);          // behind the chosen start
    CHECK(gs.worlds()[1].mission_skipped);
    CHECK(!gs.worlds()[2].mission_skipped);         // the chosen start
    CHECK_EQ(gs.current_mission_world_index(), 2);

    // The chosen mission still runs: its objectives are seeded, not skipped.
    CHECK(!gs.worlds()[2].objectives.empty());
    PASS(); return 0; END_TEST();
}

// The campaign rule this whole pass is about: a world is completed by LEAVING
// through the door that leads to its mission's `next` world — not by a kill
// count, and not by any other world change (a return portal, a manual jump).
static int test_mission_completes_at_its_exit() {
    TEST("a mission completes at its authored exit, not at a kill count");
    LightningEntityRegistry::Instance().Init();
    auto& gm = oz::game::GameManager::Instance();
    gm.Init();
    CHECK(gm.Loaded());

    GameState gs;
    gs.set_campaign_enabled(true);
    gs.init_worlds("GameData", {"Sektor_01_SilentPines",
                                "Sektor_02_MegacityGrid",
                                "Sektor_03_AegisBaseAlpha"});
    CHECK_EQ(gs.world_count(), 3);
    WorldState& s1 = gs.worlds()[0];
    WorldState& s2 = gs.worlds()[1];
    WorldState& s3 = gs.worlds()[2];
    CHECK_STR(s1.mission, "Sektor_01_SilentPines");
    CHECK(!s1.objectives.empty());
    // Objectives at 0/4: completion must not depend on them.
    CHECK_EQ(s1.objectives.empty() ? -1 : s1.objectives[0].progress, 0);

    // Leaving for a world that is NOT this mission's next one: no completion.
    CHECK(!gs.complete_mission_at_exit(s1, s3));
    CHECK(!s1.mission_transitioned);

    // The authored exit (S01 -> S02): completes exactly once.
    CHECK(gs.complete_mission_at_exit(s1, s2));
    CHECK(s1.mission_transitioned);
    CHECK(!gs.complete_mission_at_exit(s1, s2));

    // The flag gates the rule: a non-campaign server never completes anything.
    GameState plain;
    plain.set_campaign_enabled(false);
    plain.init_worlds("GameData", {"Sektor_01_SilentPines", "Sektor_02_MegacityGrid"});
    CHECK_EQ(plain.world_count(), 2);
    CHECK(plain.worlds()[0].objectives.empty());     // OFF seeds none
    CHECK(!plain.complete_mission_at_exit(plain.worlds()[0], plain.worlds()[1]));
    PASS(); return 0; END_TEST();
}

// A RELEASED install has no GameData/Worlds tree at all - build-data.ps1 packs
// each world directory into System/Data/Zones/world_<name>.ozone. The server
// read only the authored path, refused to start ("no worlds found under
// 'GameData/Worlds'") and therefore killed --host, the Co-op pane's Host button
// and every self-hosted session from the installer. Pin both halves of the
// resolver, and that an authored tree still WINS when both layouts exist (a dev
// checkout must not load a stale package instead of the world being edited).
static int test_server_world_paths_handle_packaged_install() {
    TEST("server resolves packaged worlds when GameData/Worlds is absent");
    namespace fs = std::filesystem;
    const fs::path root  = fs::path("build_test_gamedata") / "install";
    const fs::path gd    = root / "GameData";
    const fs::path zones = root / "System" / "Data" / "Zones";
    fs::remove_all(root);
    fs::create_directories(gd);
    fs::create_directories(zones);
    const fs::path packed = zones / "world_PackedOnly.ozone";
    { std::ofstream out(packed.string()); out << "levelinfo 0 8 5 0 10 50 0\n"; }

    CHECK_STR(ServerWorldOzonePath(gd.string(), "PackedOnly"), packed.string());
    auto names = ServerPackagedWorlds(gd.string());
    CHECK_EQ((int)names.size(), 1);
    CHECK_STR(names[0], "PackedOnly");

    // Authored tree wins when both exist.
    const fs::path authored = gd / "Worlds" / "PackedOnly" / "World.ozone";
    fs::create_directories(authored.parent_path());
    { std::ofstream out(authored.string()); out << "levelinfo 0 8 5 0 10 50 0\n"; }
    CHECK_STR(ServerWorldOzonePath(gd.string(), "PackedOnly"), authored.string());

    // And the world really is seeded from the packaged container: remove the
    // authored copy and let init_worlds resolve it.
    fs::remove_all(authored.parent_path());
    GameState gs;
    gs.init_worlds(gd.string(), {"PackedOnly"});
    CHECK_EQ(gs.world_count(), 1);
    CHECK_STR(gs.worlds()[0].name, "PackedOnly");

    fs::remove_all(root);
    PASS(); return 0; END_TEST();
}

// An unknown name must not silently start earlier than asked. GameState itself
// only warns (Server.cpp turns the same condition into a startup error before
// init_worlds is ever reached), so pin "no worlds skipped" here.
static int test_starting_mission_unknown_is_inert() {
    TEST("unknown --mission skips nothing (Server refuses it earlier)");
    namespace fs = std::filesystem;
    const fs::path worldDir = fs::path("build_test_gamedata") / "Worlds" / "CampaignGateTest";
    fs::create_directories(worldDir);
    {
        std::ofstream out((worldDir / "World.ozone").string());
        out << "levelinfo 0 8 5 0 10 50 0 gametype=cooperative\n";
    }
    GameState gs;
    gs.set_campaign_enabled(true);
    gs.set_starting_mission("NoSuchMission_XYZ");
    gs.init_worlds("build_test_gamedata", {"CampaignGateTest"});
    CHECK_EQ(gs.world_count(), 1);
    CHECK(!gs.worlds()[0].mission_skipped);
    CHECK_EQ(gs.current_mission_world_index(), 0);
    fs::remove_all(worldDir);
    PASS(); return 0; END_TEST();
}

// Join placement must scan MISSION-GRAPH order, not world-list order. Under
// --campaign every unplayed mission world IsFrontier simultaneously (all are
// seeded upfront), so the old first-frontier-in-list-order scan returned
// whichever mission world sorted first in the directory scan — on a real
// server that is Aethelgard_Ruins (world 0, a LATER-sector mission), and a
// pinned --mission start was overwritten at the next join. Both halves fail
// on the old code (it returned worlds()[0] in each).
// Reads the real GameData hierarchy (like test_starting_mission_skips_
// earlier_worlds), so it runs after every test that reads the registry.
static int test_frontier_placement_walks_mission_graph() {
    TEST("join placement follows the mission graph, not world-list order");
    LightningEntityRegistry::Instance().Init();
    auto& gm = oz::game::GameManager::Instance();
    gm.Init();
    CHECK(gm.Loaded());
    CHECK_STR(gm.FirstMissionWorld(), "Sektor_01_SilentPines");

    {   // Plain --campaign: the arc's FIRST mission is the frontier, even
        // though Aethelgard_Ruins (later sector) sorts before it in the list.
        GameState gs;
        gs.set_campaign_enabled(true);
        gs.init_worlds("GameData", {"Aethelgard_Ruins",
                                    "Sektor_01_SilentPines",
                                    "Sektor_02_MegacityGrid"});
        CHECK_EQ(gs.world_count(), 3);
        CHECK(!gs.worlds()[0].objectives.empty());      // later missions run too —
        CHECK_EQ(gs.current_mission_world_index(), 1);  // …the arc start still wins
    }

    {   // --mission Sektor_02: the pinned start wins over both the arc start
        // (mission_skipped by the pin) and the later mission world that sorts
        // first. Aethelgard_Ruins is NOT skipped — it comes after in the graph.
        GameState gs;
        gs.set_campaign_enabled(true);
        gs.set_starting_mission("Sektor_02_MegacityGrid");
        gs.init_worlds("GameData", {"Aethelgard_Ruins",
                                    "Sektor_01_SilentPines",
                                    "Sektor_02_MegacityGrid"});
        CHECK_EQ(gs.world_count(), 3);
        CHECK(!gs.worlds()[0].mission_skipped);         // later in the graph
        CHECK(gs.worlds()[1].mission_skipped);          // behind the pinned start
        CHECK(!gs.worlds()[2].mission_skipped);         // the pinned start
        CHECK_EQ(gs.current_mission_world_index(), 2);
    }
    PASS(); return 0; END_TEST();
}

// --- Campaign gating (--campaign opt-in, Phase G) ---

static int test_campaign_flag_defaults_off() {
    TEST("--campaign flag defaults OFF and round-trips");
    GameState gs;
    CHECK(!gs.campaign_enabled());          // default OFF = classic co-op
    gs.set_campaign_enabled(true);
    CHECK(gs.campaign_enabled());
    gs.set_campaign_enabled(false);
    CHECK(!gs.campaign_enabled());
    PASS(); return 0; END_TEST();
}

// Join placement reads the same flag: with the campaign OFF a new player lands
// in world 0 even when a world holds live objectives. The seed gate already
// leaves every objective list empty in that mode, so this is belt-and-braces —
// it pins the gate itself against any future objective source (which is the
// reason the flag lives on GameState instead of buried in argv).
static int test_plain_coop_default_world() {
    TEST("--world pins plain-co-op join placement");
    GameState gs;
    WorldState a = make_test_world(0); a.name = "Alpha";
    WorldState b = make_test_world(1); b.name = "Beta";
    gs.worlds().push_back(a);
    gs.worlds().push_back(b);

    // Default (no --world) is world 0.
    CHECK_EQ(gs.current_mission_world_index(), 0);

    // --world Beta moves join placement; an unknown name is rejected and leaves
    // the previous choice intact rather than silently falling back.
    CHECK(gs.set_default_world("Beta"));
    CHECK_EQ(gs.current_mission_world_index(), 1);
    CHECK_EQ(gs.default_world_index(), 1);
    CHECK(!gs.set_default_world("NoSuchWorld"));
    CHECK_EQ(gs.current_mission_world_index(), 1);

    // Campaign owns placement; the plain-co-op pin must not override it.
    WorldState::Objective o;
    o.id = "DefaultWorldGate";
    o.type = "kill";
    o.target = 1;
    gs.worlds()[0].objectives.push_back(o);
    gs.set_campaign_enabled(true);
    CHECK_EQ(gs.current_mission_world_index(), 0);

    PASS(); return 0; END_TEST();
}

static int test_default_world_rules_follow_the_pin() {
    TEST("--world engages the selected world's game rules, not world 0's");
    GameState gs;
    gs.init_worlds("GameData", {"Aethelgard_Ruins", "Northwind_Refinery", "Moonlit_Hill"});
    CHECK_EQ(gs.world_count(), 3);
    // Initial default is still world 0 (single-player showcase rules).
    CHECK(!gs.arena_mode());
    CHECK(gs.gametype_id() == oz::gametype::GameType::SINGLEPLAYER);

    // --world Northwind_Refinery must switch the global match rules to DM
    // (this is the regression: init_worlds used to pin world 0's rules only).
    CHECK(gs.set_default_world("Northwind_Refinery"));
    CHECK_EQ(gs.default_world_index(), 1);
    CHECK(gs.arena_mode());
    CHECK(gs.gametype_id() == oz::gametype::GameType::DEATHMATCH);
    CHECK(gs.friendly_fire());
    CHECK_EQ(gs.max_players(), 12u);
    CHECK_EQ(gs.score_limit(), 30);

    // Moonlit_Hill is authored as Deathmatch now: its own rules must apply.
    CHECK(gs.set_default_world("Moonlit_Hill"));
    CHECK_EQ(gs.default_world_index(), 2);
    CHECK(gs.arena_mode());
    CHECK(gs.gametype_id() == oz::gametype::GameType::DEATHMATCH);
    CHECK(gs.friendly_fire());
    CHECK_EQ(gs.max_players(), 12u);

    // Unknown name is rejected without changing the active rules.
    CHECK(!gs.set_default_world("NoSuchWorld"));
    CHECK_EQ(gs.default_world_index(), 2);
    CHECK(gs.gametype_id() == oz::gametype::GameType::DEATHMATCH);
    PASS(); return 0; END_TEST();
}

static int test_campaign_gates_frontier_placement() {
    TEST("--campaign gates current_mission_world_index (join placement)");
    GameState gs;
    WorldState ws = make_test_world(1);
    WorldState::Objective o;
    o.id = "GateObj";
    o.type = "kill";
    o.target = 5;
    ws.objectives.push_back(o);
    gs.worlds().push_back(ws);

    // OFF (default): world 0 regardless of objectives.
    CHECK_EQ(gs.current_mission_world_index(), 0);

    // ON: the frontier — first world with objectives not yet transitioned.
    gs.set_campaign_enabled(true);
    CHECK_EQ(gs.current_mission_world_index(), 1);

    // ON, mission complete (all transitioned): back to world 0.
    gs.worlds()[0].mission_transitioned = true;
    CHECK_EQ(gs.current_mission_world_index(), 0);

    gs.set_campaign_enabled(false);
    PASS(); return 0; END_TEST();
}

// The seed gate itself: init_worlds seeds nothing when the flag is OFF
// (default) and the coop ClearArea fallback when ON. The fixture world carries
// gametype=cooperative because NO shipped world sets gametype= at all — a real
// world would make the ON half vacuous. With no entities the procedural
// fallback spawns 10 NPCs, so ClearArea's target is nonzero.
static int test_campaign_gates_objective_seeding() {
    TEST("--campaign gates objective seeding in init_worlds");
    namespace fs = std::filesystem;
    const fs::path worldDir = fs::path("build_test_gamedata") / "Worlds" / "CampaignGateTest";
    fs::create_directories(worldDir);
    {
        std::ofstream out((worldDir / "World.ozone").string());
        out << "levelinfo 0 8 5 0 10 50 0 gametype=cooperative\n";
    }

    {   // OFF (default): no objectives, no mission.
        GameState gs;
        gs.init_worlds("build_test_gamedata", {"CampaignGateTest"});
        CHECK_EQ(gs.world_count(), 1);
        CHECK(gs.worlds()[0].objectives.empty());
        CHECK(gs.worlds()[0].mission.empty());
    }
    {   // ON: the coop fallback seeds ClearArea against the procedural NPCs.
        GameState gs;
        gs.set_campaign_enabled(true);
        gs.init_worlds("build_test_gamedata", {"CampaignGateTest"});
        CHECK_EQ(gs.world_count(), 1);
        CHECK_EQ((int)gs.worlds()[0].objectives.size(), 1);
        if (!gs.worlds()[0].objectives.empty()) {
            CHECK(gs.worlds()[0].objectives[0].id == "ClearArea");
            CHECK(gs.worlds()[0].objectives[0].target > 0);
        }
    }

    fs::remove_all(worldDir);
    PASS(); return 0; END_TEST();
}

// TDM: friendly fire is ENEMY-only, and a same-team kill earns no score.
// The deployed TDM mode world authors friendlyFire=1; before this gate the
// projectile loop damaged teammates and register_kill awarded killScore to the
// killer's own team.
static int test_tdm_team_friendly_fire_and_scoring() {
    TEST("TDM: friendly fire is enemy-only and team kills do not score");
    namespace fs = std::filesystem;
    const fs::path worldDir = fs::path("build_test_gamedata") / "Worlds" / "TdmTeamTest";
    fs::create_directories(worldDir);
    {
        std::ofstream out((worldDir / "World.ozone").string());
        out << "levelinfo 3 8 5 0 10 50 1 GameData/Global/Sky/sky_noon.png\n";
        out << "playerstart 0 0 0 0\n";
        // A pickup keeps seed_world_entities from adding the procedural NPC
        // ring, which could otherwise sit in the projectile's path.
        out << "pickup HealthVial 50 50 0\n";
    }

    GameState gs;
    gs.init_worlds("build_test_gamedata", {"TdmTeamTest"});
    CHECK_EQ((int)gs.gametype_id(), (int)oz::gametype::GameType::ANGEL_TEAM_GAME);
    CHECK_EQ(gs.max_players(), (uint32_t)8);
    CHECK(gs.friendly_fire());

    uint32_t a = gs.add_player(1, "BlueA");
    uint32_t b = gs.add_player(2, "BlueB");
    ServerPlayer* pa = gs.get_player(a);
    ServerPlayer* pb = gs.get_player(b);
    CHECK(pa != nullptr && pb != nullptr);
    pa->team = 0; pb->team = 0;
    pa->connected = pb->connected = true;
    pa->position = {0, 0, 0};
    pb->position = {10, 0, 0};
    pa->health = pb->health = 100;

    WorldState* ws = gs.get_world(0);
    CHECK(ws != nullptr);

    // Same team: the projectile passes through, no damage, no score.
    gs.spawn_projectile(*ws, a, {0, 0, 0}, {1, 0, 0}, 20.0f, 50.0f, 5.0f);
    gs.tick_projectiles(*ws, 0.5f);
    CHECK_EQ(pb->health, 100);
    CHECK_EQ(pa->score, 0);

    // Enemy team: damage, death, kill credit and a team point.
    pb->team = 1;
    pb->health = 10;
    gs.spawn_projectile(*ws, a, {0, 0, 0}, {1, 0, 0}, 20.0f, 50.0f, 5.0f);
    gs.tick_projectiles(*ws, 0.5f);
    CHECK_EQ(pb->health, 0);
    CHECK(pb->dead);
    CHECK_EQ(pa->score, 1);
    CHECK_EQ(gs.team_score(0), 1);

    // Defense in depth: a direct same-team kill must not score either (the
    // scoring choke point must not depend on the projectile caller).
    uint32_t c = gs.add_player(3, "BlueC");
    ServerPlayer* pc = gs.get_player(c);
    CHECK(pc != nullptr);
    pc->team = 0;
    pc->connected = true;
    pc->health = 10;
    const int scoreBefore = pa->score;
    const int teamBefore = gs.team_score(0);
    gs.damage_player(*pc, 100, a, oz::gametype::DamageSource::PLAYER);
    CHECK(pc->dead);
    CHECK_EQ(pa->score, scoreBefore);
    CHECK_EQ(gs.team_score(0), teamBefore);

    fs::remove_all(worldDir);
    PASS(); return 0; END_TEST();
}

// A `kill` objective with `target` set must count only that NPC def, and a
// `collect` objective only that pickup. Every objective used to count every
// death / every pickup, so "kill 4 Walkers" was satisfied by Brutes and
// Objective_CollectRelics by a health vial.
static int test_objective_target_filter() {
    TEST("objectives honour their target filter (kill by def, collect by name)");
    GameState gs;
    WorldState ws = make_test_world(0);

    WorldState::Objective walkers;
    walkers.id = "GorgeWatch"; walkers.type = "kill"; walkers.target = 2;
    walkers.targetName = "Walker";
    ws.objectives.push_back(walkers);

    WorldState::Objective vials;
    vials.id = "Relics"; vials.type = "collect"; vials.target = 2;
    vials.targetName = "HealthVial";
    ws.objectives.push_back(vials);

    WorldState::Objective any;
    any.id = "ClearArea"; any.type = "kill"; any.target = 10;  // no target
    ws.objectives.push_back(any);

    // A Brute satisfies only the untargeted objective.
    CHECK_EQ(gs.AdvanceObjectivesByType(ws, "kill", 1, "Brute"), 1);
    CHECK_EQ(ws.objectives[0].progress, 0);
    CHECK_EQ(ws.objectives[2].progress, 1);

    // A Walker satisfies both the targeted one and the untargeted one.
    CHECK_EQ(gs.AdvanceObjectivesByType(ws, "kill", 1, "Walker"), 2);
    CHECK_EQ(ws.objectives[0].progress, 1);
    CHECK_EQ(ws.objectives[2].progress, 2);

    // collect is filtered by pickup name, not by pickup type.
    CHECK_EQ(gs.AdvanceObjectivesByType(ws, "collect", 1, "ManaVial"), 0);
    CHECK_EQ(ws.objectives[1].progress, 0);
    CHECK_EQ(gs.AdvanceObjectivesByType(ws, "collect", 1, "HealthVial"), 1);
    CHECK_EQ(ws.objectives[1].progress, 1);

    // Progress never runs past the target count.
    gs.AdvanceObjectivesByType(ws, "kill", 5, "Walker");
    CHECK_EQ(ws.objectives[0].progress, 2);
    PASS(); return 0; END_TEST();
}

// The server has no weapon-def loader, so WeaponMagazines.hpp is a hand copy of
// every weapon def's `magazine` stat. This is what makes a retune that forgets
// the server a CI failure instead of a multiplayer reload that disagrees.
static int test_weapon_magazine_table_matches_defs() {
    TEST("Server magazine table matches every shipped weapon .ozls");
    namespace fs = std::filesystem;
    if (!fs::exists("GameData/Global/Gun")) { fprintf(stdout, "SKIP (run from repo root) "); PASS(); return 0; }
    int checked = 0;
    for (const auto& e : fs::recursive_directory_iterator("GameData/Global/Gun")) {
        if (!e.is_regular_file() || e.path().extension() != ".ozls") continue;
        std::ifstream f(e.path());
        std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        const EntityDef def = LightningScriptParser::Parse(text, e.path().string());
        if (def.type != EntityType::WEAPON || def.name.empty()) continue;
        auto it = def.stats.floats.find("magazine");
        const int authored = (it != def.stats.floats.end()) ? (int)it->second : 0;  // melee: none
        const int server = DefaultMagazineForWeapon(def.name.c_str());
        if (server != authored) {
            fprintf(stdout, "FAIL: %s magazine: def %d, server table %d (Source/Server/WeaponMagazines.hpp)\n",
                    def.name.c_str(), authored, server);
            return 1;
        }
        ++checked;
    }
    CHECK(checked >= 8);
    PASS(); return 0; END_TEST();
}

// --- Spawn placement (multiplayer) ------------------------------------------
// The selection RULE is unit-tested in tests/SpawnSelect.test.cpp. This is the
// integration half: the server must actually COLLECT every playerstart and place
// players through the chooser. The bug this locks out is the old
// `if (!ws.has_spawn)` gate, which kept pad #1 and threw the other seven away,
// so an eight-pad deathmatch map spawned everybody on one tile.
static int test_spawns_collect_every_playerstart() {
    TEST("init_worlds keeps EVERY playerstart, not just the first");
    GameState gs;
    gs.init_worlds("GameData", {"Northwind_Refinery"});
    WorldState* ws = gs.get_world(0);
    CHECK(ws != nullptr);
    CHECK(ws->spawns.size() >= 2);

    // Independent expectation: count the lines in the file rather than
    // hard-coding 8, so adding a pad to the level cannot silently skip this.
    int want = 0;
    {
        std::ifstream in("GameData/Worlds/Northwind_Refinery/World.ozone");
        std::string line;
        while (std::getline(in, line))
            if (line.rfind("playerstart ", 0) == 0) want++;
    }
    CHECK(want >= 8);
    CHECK_EQ((int)ws->spawns.size(), want);

    // spawn_x/y/z stays spawns[0] for the callers that only want "where does
    // this world start" (HTTP /map, the old single-point tail).
    CHECK_APROX(ws->spawns[0].x, ws->spawn_x, 0.0001f);
    CHECK_APROX(ws->spawns[0].y, ws->spawn_y, 0.0001f);
    CHECK_APROX(ws->spawns[0].z, ws->spawn_z, 0.0001f);
    PASS(); return 0; END_TEST();
}

static int test_eight_players_get_eight_spawns() {
    TEST("8 players joining one by one land on 8 different pads");
    GameState gs;
    gs.init_worlds("GameData", {"Northwind_Refinery"});
    WorldState* ws = gs.get_world(0);
    CHECK(ws != nullptr);
    CHECK(ws->spawns.size() >= 8);

    std::vector<oz::spawn::Point> chosen;
    for (int i = 0; i < 8; ++i) {
        const uint32_t id = gs.add_player((uint32_t)(100 + i), "P");
        CHECK(id != 0);

        oz::spawn::Point p;
        CHECK(gs.choose_spawn(0, id, p));

        // Never on top of anyone already placed.
        for (const auto& q : chosen) {
            const float dx = p.x - q.x, dy = p.y - q.y, dz = p.z - q.z;
            CHECK(dx * dx + dy * dy + dz * dz >
                  oz::spawn::kOccupiedRadius * oz::spawn::kOccupiedRadius);
        }
        chosen.push_back(p);

        // The server's copy stands there - that is what makes the NEXT choice
        // treat the pad as taken.
        ServerPlayer* sp = gs.get_player(id);
        CHECK(sp != nullptr);
        sp->position = {p.x, p.y, p.z};
        sp->has_position = true;
    }
    CHECK_EQ((int)chosen.size(), 8);
    PASS(); return 0; END_TEST();
}

static int test_respawn_uses_a_chosen_pad() {
    TEST("respawn_dead_player places at an authored pad, with its yaw");
    GameState gs;
    gs.init_worlds("GameData", {"Northwind_Refinery"});
    WorldState* ws = gs.get_world(0);
    CHECK(ws != nullptr);

    const uint32_t id = gs.add_player(7, "Respawner");
    ServerPlayer* p = gs.get_player(id);
    CHECK(p != nullptr);
    p->world_index = 0;
    p->dead = true;
    p->health = 0;

    CHECK(gs.respawn_dead_player(*p));
    CHECK(!p->dead);
    CHECK(p->has_position);

    bool matched = false;
    for (const auto& s : ws->spawns) {
        const float dx = p->position.x - s.x;
        const float dy = p->position.y - s.y;
        const float dz = p->position.z - s.z;
        if (dx * dx + dy * dy + dz * dz < 0.0001f) {
            matched = true;
            // Authored yaw is degrees; ServerPlayer::yaw is radians (what the
            // client sends in PLAYER_UPDATE).
            CHECK_APROX(p->yaw, s.yaw * 0.017453292519943295f, 0.001f);
        }
    }
    CHECK(matched);
    PASS(); return 0; END_TEST();
}

static int test_server_refuses_empty_world_list() {
    TEST("AngelServ resolves the install root and refuses a worldless start");
    // Source check: the real thing needs a process and a cwd, and the failure it
    // guards is silent. Started as System\AngelServ.exe from System\ (how an end
    // user starts a server), every relative path - GameData, System/Data, the
    // .ini - pointed at System\<...>. scan_worlds logged one ERROR, the server
    // came up with ZERO worlds anyway, and a joining client kept rendering its
    // own local world, so the session looked hosted while no pickup, NPC or
    // collect could work (every collect rejected UNKNOWN_WORLD).
    std::string srv;
    {
        std::ifstream in("Source/Server/Server.cpp");
        srv.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    if (srv.empty()) { fprintf(stdout, "SKIP (run from repo root) "); PASS(); return 0; }

    CHECK(srv.find("EnsureProjectRoot(") != std::string::npos);
    // The System/ layout: derive the root from the working directory...
    CHECK(srv.find("cwd.parent_path()") != std::string::npos);
    // ...and from the executable, for a shortcut that starts us anywhere.
    CHECK(srv.find("exe.parent_path().parent_path()") != std::string::npos);
    // It must run BEFORE anything reads a relative path (the log file is first).
    {
        const size_t call = srv.find("EnsureProjectRoot(argc > 0");
        const size_t log  = srv.find("Log::set_file_name(\"AngelServ.log\")");
        CHECK(call != std::string::npos && log != std::string::npos && call < log);
    }
    // A server with no worlds must EXIT, not host an empty session.
    CHECK(srv.find("if (g_world_list.empty())") != std::string::npos);
    CHECK(srv.find("Refusing to host an empty server") != std::string::npos);
    PASS(); return 0; END_TEST();
}

static int test_hosted_server_dies_with_client() {
    TEST("a locally hosted server stops when the client that spawned it exits");
    // Source check, for the same reason as the worldless-start test above: the
    // real behaviour needs two processes and a closed window. What regressed was
    // LIFETIME, and it regressed silently - the child is spawned detached
    // (`start /B` / `nohup &`), so closing the game left AngelServ running: it
    // held UDP 27015 (the NEXT Host then failed to bind), kept heartbeating to
    // the masters, and never reached the shutdown path that calls
    // save_all_worlds(). The contract is two-sided, and either half alone is
    // useless: the client names its pid, the server watches it.
    std::string core, srv;
    {
        std::ifstream in("Source/Core.hpp");
        core.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    {
        std::ifstream in("Source/Server/Server.cpp");
        srv.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    if (core.empty() || srv.empty()) { fprintf(stdout, "SKIP (run from repo root) "); PASS(); return 0; }

    // Client side: the launched child is told which process spawned it, and the
    // pid comes from the OS, not a guess.
    CHECK(core.find("--parent-pid") != std::string::npos);
    CHECK(core.find("_getpid()") != std::string::npos);
    // Server side: it parses the flag and polls it...
    CHECK(srv.find("\"--parent-pid\"") != std::string::npos);
    CHECK(srv.find("parent_process_alive(g_parent_pid)") != std::string::npos);
    // ...and the poll turns into the ORDINARY shutdown (g_running), which is what
    // saves world state. Terminating the process here would lose the session.
    CHECK(srv.find("exited - stopping hosted server") != std::string::npos);
    // Default 0 + the `if (g_parent_pid)` gate keep a STANDALONE server (the VPS
    // fleet, a manually started one) alive: it must outlive every client.
    CHECK(srv.find("unsigned long g_parent_pid = 0;") != std::string::npos);
    CHECK(srv.find("if (g_parent_pid)") != std::string::npos);
    PASS(); return 0; END_TEST();
}

static int test_spawn_grace_adopts_first_update() {
    TEST("a server-side spawn lets the client's position updates through for its grace window");
    GameState gs;
    gs.init_worlds("GameData", {"Northwind_Refinery"});
    CHECK(gs.get_world(0) != nullptr);

    const uint32_t id = gs.add_player(5, "Grace");
    ServerPlayer* p = gs.get_player(id);
    CHECK(p != nullptr);
    p->world_index = 0;

    // What send_world_change()/respawn_dead_player() leave behind: a position the
    // client may not have adopted, plus a short window.
    p->position = {0.0f, 1.0f, 0.0f};
    p->has_position = true;
    p->position_grace_until = (double)time(nullptr) + 10.0;

    // Far away: adopted instead of clamping the player out of every relay.
    CHECK(gs.update_player_position(id, 150.0f, 2.0f, 74.0f, 0.0f, 0.0f));
    CHECK_APROX(p->position.x, 150.0f, 0.001f);
    CHECK(p->position_grace_until > 0.0);           // the window stays open

    // Still inside the window: a joining client reports its pre-load camera first
    // and lands on the server's pad a moment later - that second jump is adopted
    // too (the old one-shot window dropped it ~30 times as a "teleport").
    CHECK(gs.update_player_position(id, 400.0f, 2.0f, 200.0f, 0.0f, 0.0f));
    CHECK_APROX(p->position.x, 400.0f, 0.001f);

    // Window over: the clamp behaves exactly as before.
    p->position_grace_until = 0.0;
    CHECK(!gs.update_player_position(id, 100.0f, 2.0f, 60.0f, 0.0f, 0.0f));
    CHECK_APROX(p->position.x, 400.0f, 0.001f);

    // Small moves are always fine.
    CHECK(gs.update_player_position(id, 402.0f, 2.0f, 200.0f, 0.0f, 0.0f));
    PASS(); return 0; END_TEST();
}

// Northwind is a Deathmatch with a 30-frag limit. Three players at 29 each is
// 87 frags in total, which ended the old team-0 match long ago.
static int test_ffa_match_ends_on_one_players_frag_limit() {
    TEST("DM: the match ends when ONE player reaches the frag limit");
    GameState gs;
    gs.init_worlds("GameData", {"Northwind_Refinery"});
    CHECK(gs.get_world(0) != nullptr);
    CHECK(!gs.gametype_info().teamBased);
    const int limit = gs.score_limit();
    CHECK(limit > 1);
    const uint32_t a = gs.add_player(1, "Alpha");
    const uint32_t b = gs.add_player(2, "Bravo");
    const uint32_t c = gs.add_player(3, "Charlie");
    for (int i = 0; i < limit - 1; ++i) {
        gs.register_kill(a, b);
        gs.register_kill(b, c);
        gs.register_kill(c, a);
    }
    CHECK(!gs.match_over());
    gs.register_kill(b, a);                       // Bravo's frag #limit
    CHECK(gs.match_over());
    CHECK_EQ(gs.winning_player(), b);
    CHECK(gs.intermission_left() > 0.0f);
    // The table is frozen: a kill during the intermission changes nothing.
    const int scoreA = gs.get_player(a)->score;
    gs.register_kill(a, c);
    CHECK_EQ(gs.get_player(a)->score, scoreA);
    PASS(); return 0; END_TEST();
}

static int test_intermission_then_new_match() {
    TEST("DM: after the intermission scores reset, everyone respawns, pickups return");
    GameState gs;
    gs.init_worlds("GameData", {"Northwind_Refinery"});
    WorldState* ws = gs.get_world(0);
    CHECK(ws != nullptr);
    const uint32_t a = gs.add_player(1, "Alpha");
    const uint32_t b = gs.add_player(2, "Bravo");
    ServerPlayer* pa = gs.get_player(a);
    ServerPlayer* pb = gs.get_player(b);
    CHECK(pa && pb);

    // Take one pickup so the reset has something to restore.
    ServerPickup* taken = nullptr;
    gs.for_each_pickup(0, [&](WorldState&, ServerPickup& p) { if (!taken) taken = &p; });
    CHECK(taken != nullptr);
    taken->active = false;
    taken->respawn_time = 1000.0f;               // it must not come back on its own
    gs.consume_respawned_pickups();

    std::vector<uint32_t> respawned;
    gs.set_on_player_state([&](const ServerPlayer& p, GameState::PlayerStateEvent e, int) {
        if (e == GameState::PlayerStateEvent::Respawn) respawned.push_back(p.id);
    });

    pb->health = 5.0f;
    for (int i = 0; i < gs.score_limit(); ++i) gs.register_kill(a, b);
    CHECK(gs.match_over());
    CHECK_EQ(gs.winning_player(), a);
    const uint32_t gen = gs.match_generation();

    // Nobody can be hurt during the intermission.
    pb->dead = false;
    pb->health = 50.0f;
    gs.damage_player(*pb, 40, a, oz::gametype::DamageSource::PLAYER);
    CHECK_APROX(pb->health, 50.0f, 0.001f);

    // Half the intermission: still over.
    const float hold = gs.intermission_left();
    for (int i = 0; i < (int)(hold * 5.0f); ++i) gs.tick(0.1f);
    CHECK(gs.match_over());
    // The rest of it (plus a tick): a new match.
    for (int i = 0; i < (int)(hold * 5.0f) + 2; ++i) gs.tick(0.1f);
    CHECK(!gs.match_over());
    CHECK_EQ(gs.match_generation(), gen + 1);
    CHECK_EQ(pa->score, 0);
    CHECK_EQ(pa->kills, 0u);
    CHECK_EQ(pb->deaths, 0u);
    CHECK(!pa->dead && !pb->dead);
    CHECK_APROX(pb->health, pb->max_health, 0.001f);
    // Both were placed (and told), on different pads.
    CHECK(std::count(respawned.begin(), respawned.end(), a) >= 1);
    CHECK(std::count(respawned.begin(), respawned.end(), b) >= 1);
    const float dx = pa->position.x - pb->position.x, dz = pa->position.z - pb->position.z;
    CHECK(dx * dx + dz * dz > 1.0f);
    CHECK(taken->active);
    CHECK(gs.consume_respawned_pickups().size() >= 1);   // and clients are told
    // The new match scores again.
    gs.register_kill(b, a);
    CHECK_EQ(pb->score, 1);
    PASS(); return 0; END_TEST();
}

static int test_kill_and_death_counters() {
    TEST("kill/death counters feed the scoreboard (killer +1 kill, victim +1 death)");
    GameState gs;
    // A deathmatch world: register_kill only scores in arena modes.
    gs.init_worlds("GameData", {"Northwind_Refinery"});
    WorldState* ws = gs.get_world(0);
    CHECK(ws != nullptr);
    CHECK(oz::gametype::IsDeathmatchFamily(ws->gameTypeInfo.id));

    const uint32_t killerId = gs.add_player(1, "Killer");
    const uint32_t victimId = gs.add_player(2, "Victim");
    ServerPlayer* killer = gs.get_player(killerId);
    ServerPlayer* victim = gs.get_player(victimId);
    CHECK(killer != nullptr && victim != nullptr);
    killer->world_index = 0;
    victim->world_index = 0;
    victim->health = 10.0f;
    victim->max_health = 100.0f;

    const int scoreBefore = killer->score;
    gs.damage_player(*victim, 50, killerId, oz::gametype::DamageSource::PLAYER);

    CHECK(victim->dead);
    CHECK_EQ(victim->deaths, 1u);          // the scoreboard's D column
    CHECK_EQ(killer->kills, 1u);           // the K column
    CHECK(killer->score > scoreBefore);

    // A second hit on a dead player changes nothing (damage_player early-outs).
    gs.damage_player(*victim, 50, killerId, oz::gametype::DamageSource::PLAYER);
    CHECK_EQ(victim->deaths, 1u);
    CHECK_EQ(killer->kills, 1u);

    // Suicide: a death, no kill credit for anyone.
    ServerPlayer* reckless = gs.get_player(gs.add_player(3, "Reckless"));
    CHECK(reckless != nullptr);
    reckless->world_index = 0;
    reckless->health = 5.0f;
    const uint32_t killsBefore = reckless->kills;
    gs.damage_player(*reckless, 50, reckless->id, oz::gametype::DamageSource::PLAYER);
    CHECK(reckless->dead);
    CHECK_EQ(reckless->deaths, 1u);
    CHECK_EQ(reckless->kills, killsBefore);
    PASS(); return 0; END_TEST();
}

static int test_pickup_respawns_repeatedly() {
    TEST("a collected pickup respawns, and keeps respawning on every collect");
    GameState gs;
    const uint32_t pid = gs.add_player(12, "Farmer");
    ServerPlayer* p = gs.get_player(pid);
    CHECK(p != nullptr);

    WorldState ws = make_test_world(0);
    ServerPickup pickup;
    pickup.id = 3;
    pickup.type = PickupType::WEAPON;
    pickup.value = 1;
    pickup.respawn_time = 30.0f;
    pickup.respawnable = true;
    pickup.active = true;
    strncpy(pickup.typeName, "shotgun_01", sizeof(pickup.typeName) - 1);
    ws.global_pickups.push_back(pickup);
    gs.worlds().push_back(ws);

    // The 10 Hz server tick is what ages the timer; 31 s covers a 30 s delay.
    auto tick_seconds = [&](float seconds) {
        for (int i = 0; i < (int)(seconds * 10.0f); i++) gs.tick(0.1f);
    };
    auto server_pickup = [&]() -> ServerPickup* {
        WorldState* w = gs.get_world(0);
        if (!w || w->global_pickups.empty()) return nullptr;
        return &w->global_pickups[0];
    };

    // Cycle 1.
    CHECK(gs.collect_pickup(pid, 3, 0, nullptr, nullptr));
    CHECK(!server_pickup()->active);
    tick_seconds(31.0f);
    CHECK(server_pickup()->active);                 // came back
    CHECK(gs.consume_respawned_pickups().size() >= 1);   // and the client was told

    // Cycle 2: the SAME pickup must come back again. This is the half that a
    // single-cycle test would miss - "always", not "once".
    CHECK(gs.collect_pickup(pid, 3, 0, nullptr, nullptr));
    CHECK(!server_pickup()->active);
    tick_seconds(31.0f);
    CHECK(server_pickup()->active);
    PASS(); return 0; END_TEST();
}

static int test_pickup_delay_is_never_zero() {
    TEST("no pickup can be authored into 'picked up once and gone' in MP");
    // The types whose table entry is 0 (KEY/COIN) and an authored 0 both resolve
    // to a real delay, because the server seeds respawnable = true from it.
    CHECK(pickup_respawn_delay(PickupType::KEY, 0.0f) > 0.0f);
    CHECK(pickup_respawn_delay(PickupType::COIN, 0.0f) > 0.0f);
    CHECK(pickup_respawn_delay(PickupType::HEALTH, 0.0f) > 0.0f);
    CHECK(pickup_respawn_delay(PickupType::WEAPON, 0.0f) > 0.0f);
    // An authored delay is respected.
    CHECK_EQ(pickup_respawn_delay(PickupType::WEAPON, 12.0f), 12.0f);
    CHECK_EQ(pickup_respawn_delay(PickupType::KEY, 45.0f), 45.0f);
    PASS(); return 0; END_TEST();
}

int main() {
    // Unbuffered: when a suite dies without a summary line, a piped stdout keeps
    // the last "TEST:" line in the log, which is what names the culprit (the
    // MSYS2-only std::system_error this suite hit printed no test name at all).
    setvbuf(stdout, nullptr, _IONBF, 0);
    fprintf(stdout, "GameState Tests\n");
    fprintf(stdout, "===============\n");

    int failures = 0;
    failures += test_resolve_pickup_item_id();
    failures += test_weapon_magazine_table_matches_defs();
    failures += test_melee_stamina_and_limits();
    failures += test_spawn_projectile();
    failures += test_tick_projectile_movement();
    failures += test_tick_projectile_expiry();
    failures += test_projectile_hits_npc();
    failures += test_projectile_misses_npc();
    failures += test_projectile_hits_partition_npc();
    failures += test_projectile_avoids_owner();
    failures += test_projectile_hits_other_player();
    failures += test_projectile_hits_body_volume();
    failures += test_spell_area_damage();
    failures += test_npc_cannot_reach_a_hovering_player();
    failures += test_tdm_team_friendly_fire_and_scoring();
    failures += test_ammo_pickup_grants_ammo();
    failures += test_ammo_pickup_no_xp_granted();
    failures += test_collect_pickup_rejects_foreign_world();
    failures += test_damage_player_honors_armor();
    failures += test_damage_notifies_player_state();
    failures += test_add_player_idempotent();
    failures += test_player_position_flag();
    failures += test_npc_death_and_revive();
    failures += test_npc_follows_path_nodes();
    failures += test_player_save_load_roundtrip();
    failures += test_world_seeding_from_file();
    failures += test_seed_pickup_ids_are_file_order();
    failures += test_collect_pickup_reject_reasons();
    failures += test_weapon_pickup_refuses_duplicate();
    failures += test_death_clears_loadout();
    failures += test_kill_callback_names_both_players();
    failures += test_pickup_respawn_tail_is_optional();
    failures += test_pickup_snapshot_carries_inactive_state();
    failures += test_pickup_net_state_is_world_scoped();
    failures += test_pickup_loopback_roundtrip();
    failures += test_pickup_state_cleared_on_disconnect();
    failures += test_log_calls_have_no_duplicate_args();
    failures += test_objective_id_fits_wire_field();
    failures += test_campaign_flag_defaults_off();
    failures += test_campaign_gates_frontier_placement();
    failures += test_plain_coop_default_world();
    failures += test_default_world_rules_follow_the_pin();
    failures += test_campaign_gates_objective_seeding();
    failures += test_objective_target_filter();
    failures += test_spawns_collect_every_playerstart();
    failures += test_eight_players_get_eight_spawns();
    failures += test_respawn_uses_a_chosen_pad();
    failures += test_server_refuses_empty_world_list();
    failures += test_hosted_server_dies_with_client();
    failures += test_spawn_grace_adopts_first_update();
    failures += test_kill_and_death_counters();
    failures += test_ffa_match_ends_on_one_players_frag_limit();
    failures += test_intermission_then_new_match();
    failures += test_pickup_respawns_repeatedly();
    failures += test_pickup_delay_is_never_zero();
    failures += test_starting_mission_flag_roundtrip();
    failures += test_starting_mission_pins_frontier();
    // The integration test inits the real hierarchy (LightningEntityRegistry::
    // Init clears + rescans defs), so it runs after every test that reads the
    // registry, and the unknown-name case runs after it with the hierarchy
    // genuinely loaded.
    failures += test_starting_mission_skips_earlier_worlds();
    failures += test_mission_completes_at_its_exit();
    failures += test_starting_mission_unknown_is_inert();
    failures += test_server_world_paths_handle_packaged_install();
    failures += test_frontier_placement_walks_mission_graph();

    fprintf(stdout, "===============\n");
    fprintf(stdout, "%d/%d passed, %d failed\n",
            tests_passed, tests_total, tests_total - tests_passed);
    return failures;
}
