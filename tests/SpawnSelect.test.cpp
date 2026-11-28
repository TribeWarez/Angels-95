// Spawn selection - standalone, no raylib dependency.
//   make test_spawn && ./test_spawn
//   g++ -std=c++20 -ISource tests/SpawnSelect.test.cpp
//
// The rule lives in Source/Pawn/SpawnSelect.hpp and is used by BOTH the client's
// local respawn and the server's authoritative join/world-change/respawn. It is
// raylib-free precisely so this suite can exist: the failure it prevents ("every
// player spawns on pad #1") is otherwise only visible with eight real clients.
//
// The last case is the one the level was built for: 8 pads, 8 players joining
// one after another, and every one of them lands somewhere different.
#include "Pawn/SpawnSelect.hpp"
#include <cstdio>
#include <cmath>

static int g_fail = 0;
static int g_checks = 0;

#define CHECK(cond) do { \
    g_checks++; \
    if (!(cond)) { g_fail++; printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); } \
} while (0)

using namespace oz::spawn;

static Point MakePoint(float x, float y, float z, float yaw = 0.0f) {
    Point p; p.x = x; p.y = y; p.z = z; p.yaw = yaw; return p;
}

// ---------------------------------------------------------------------------
// The RNG
// ---------------------------------------------------------------------------
static void test_rng() {
    Rng a(12345), b(12345);
    bool same = true;
    for (int i = 0; i < 64; ++i)
        if (a.Next() != b.Next()) same = false;
    CHECK(same);   // a fixed seed replays exactly

    Rng c(12345), d(54321);
    int differ = 0;
    for (int i = 0; i < 64; ++i)
        if (c.Next() != d.Next()) differ++;
    CHECK(differ > 60);   // different seeds diverge

    // A zero seed is replaced, not left at zero: xorshift is a fixed point at 0
    // and would return 0 forever.
    Rng z(0);
    bool anyNonZero = false;
    for (int i = 0; i < 8; ++i)
        if (z.Next() != 0) anyNonZero = true;
    CHECK(anyNonZero);

    // Below() is in range for the sizes that matter, and n<=1 always yields 0.
    Rng r(777);
    CHECK(r.Below(1) == 0);
    CHECK(r.Below(0) == 0);
    CHECK(r.Below(-5) == 0);
    bool inRange = true;
    bool sawEvery = false;
    for (int i = 0; i < 2000; ++i) {
        const int v = r.Below(8);
        if (v < 0 || v >= 8) inRange = false;
        (void)sawEvery;
    }
    CHECK(inRange);

    // Every slot of an 8-way choice must actually come up: a modulo bug that
    // biases away the last index would still pass the range check above.
    bool seen[8] = {false};
    for (int i = 0; i < 4000; ++i) seen[r.Below(8)] = true;
    bool allSeen = true;
    for (bool s : seen) if (!s) allSeen = false;
    CHECK(allSeen);

    // SeedFromClock must not hand back the same value twice in a row (two
    // GameStates built in the same second), and never 0 (handled, but the point
    // is the counter).
    const uint32_t s1 = SeedFromClock();
    const uint32_t s2 = SeedFromClock();
    CHECK(s1 != s2);
    CHECK(s1 != 0 && s2 != 0);
}

// ---------------------------------------------------------------------------
// Occupancy
// ---------------------------------------------------------------------------
static void test_occupied_mask() {
    Point starts[4] = {
        MakePoint(0, 0, 0), MakePoint(10, 0, 0),
        MakePoint(0, 10, 0), MakePoint(10, 10, 0),
    };
    CHECK(OccupiedMask(starts, 4, nullptr, 0, kOccupiedRadius) == 0u);

    const Occupant onPad1[1] = {{10.0f, 0.0f, 0.5f}};
    CHECK(OccupiedMask(starts, 4, onPad1, 1, kOccupiedRadius) == 0x2u);

    // A player standing between pads claims NEITHER (10 units apart).
    const Occupant between[1] = {{5.0f, 0.0f, 0.0f}};
    CHECK(OccupiedMask(starts, 4, between, 1, kOccupiedRadius) == 0u);

    // Just inside / just outside the radius.
    const Occupant edgeIn[1]  = {{0.0f, 0.0f, kOccupiedRadius - 0.01f}};
    const Occupant edgeOut[1] = {{0.0f, 0.0f, kOccupiedRadius + 0.01f}};
    CHECK(OccupiedMask(starts, 4, edgeIn, 1, kOccupiedRadius) == 0x1u);
    CHECK(OccupiedMask(starts, 4, edgeOut, 1, kOccupiedRadius) == 0u);

    // radius <= 0 disables the test entirely (the local-respawn path).
    CHECK(OccupiedMask(starts, 4, onPad1, 1, 0.0f) == 0u);

    // Two players on two pads.
    const Occupant two[2] = {{0.0f, 0.0f, 0.0f}, {10.0f, 10.0f, 0.0f}};
    CHECK(OccupiedMask(starts, 4, two, 2, kOccupiedRadius) == 0x9u);
}

// ---------------------------------------------------------------------------
// Choose
// ---------------------------------------------------------------------------
static void test_choose_basics() {
    Rng rng(4242);
    Point none = MakePoint(0, 0, 0);

    CHECK(Choose(0, 0u, &none, nullptr, 0, rng) == -1);
    CHECK(Choose(-3, 0u, &none, nullptr, 0, rng) == -1);
    CHECK(Choose(1, 0u, nullptr, nullptr, 0, rng) == -1);   // no starts supplied

    // One pad, occupied or not, is always index 0.
    CHECK(Choose(1, 0u, &none, nullptr, 0, rng) == 0);
    CHECK(Choose(1, 1u, &none, nullptr, 0, rng) == 0);

    // A fixed seed and identical inputs must pick the same pad: the server's
    // choice is what the client is teleported to, so a replay must be stable.
    Point starts[5] = {
        MakePoint(0, 0, 0), MakePoint(10, 0, 0), MakePoint(20, 0, 0),
        MakePoint(30, 0, 0), MakePoint(40, 0, 0),
    };
    Rng a(99), b(99);
    bool identical = true;
    for (int i = 0; i < 20; ++i)
        if (Choose(5, 0u, starts, nullptr, 0, a) !=
            Choose(5, 0u, starts, nullptr, 0, b)) identical = false;
    CHECK(identical);

    // Never returns an occupied index, whatever the mask.
    for (uint32_t mask = 1; mask <= 0xFu; ++mask) {
        Rng r(1000u + mask);
        for (int i = 0; i < 50; ++i) {
            const int idx = Choose(5, mask, starts, nullptr, 0, r);
            CHECK(idx >= 0 && idx < 5);
            CHECK((mask & (1u << idx)) == 0u);
        }
    }
}

static void test_choose_when_all_taken() {
    // Four pads in a row; the only player stands on pad 0.
    Point starts[4] = {
        MakePoint(0, 0, 0), MakePoint(10, 0, 0),
        MakePoint(20, 0, 0), MakePoint(30, 0, 0),
    };
    const Occupant onPad0[1] = {{0.0f, 0.0f, 0.0f}};

    Rng rng(5);
    const int far = Choose(4, 0xFu, starts, onPad0, 1, rng);
    CHECK(far == 3);   // pad 3 is 30 units away, pad 1 is 10

    // Ties go to the LOWEST index, so the fallback is reproducible even if the
    // RNG is in an unknown state.
    Point sym[3] = {MakePoint(0, 0, 0), MakePoint(-10, 0, 0), MakePoint(10, 0, 0)};
    const Occupant origin[1] = {{0.0f, 0.0f, 0.0f}};
    Rng r2(123);
    CHECK(Choose(3, 0x7u, sym, origin, 1, r2) == 1);   // -10 and +10 tie -> index 1

    // All taken with no players to measure against: still in range.
    Rng r3(9);
    const int any = Choose(4, 0xFu, starts, nullptr, 0, r3);
    CHECK(any >= 0 && any < 4);

    // More than 32 pads: the 32-bit mask only covers the first 32, but a
    // selection must still come back in range rather than reading past the end.
    static Point many[40];
    for (int i = 0; i < 40; ++i) many[i] = MakePoint((float)i * 10.0f, 0, 0);
    Rng r4(11);
    const int idx = Choose(40, 0xFFFFFFFFu, many, nullptr, 0, r4);
    CHECK(idx >= 0 && idx < 40);
}

// ---------------------------------------------------------------------------
// THE case this exists for: 8 pads, 8 players, every spawn distinct.
// ---------------------------------------------------------------------------
static void test_eight_players_eight_pads() {
    // The Northwind_Refinery pads, in authored order (engine space, Y up).
    Point pads[8] = {
        MakePoint(-38, 0.2f, 58, 180),  MakePoint(38, 0.2f, 112, 0),
        MakePoint(-38, 0.2f, -112, 180), MakePoint(38, 0.2f, -58, 0),
        MakePoint(-112, 0.2f, 38, 90),  MakePoint(-60, 0.2f, -42, 90),
        MakePoint(112, 0.2f, 38, 270),  MakePoint(112, 0.2f, -38, 270),
    };

    // Join one at a time, exactly as GameState does: each living player is an
    // occupant for the next choice. 64 rounds with different seeds so a lucky
    // RNG sequence cannot hide a collision.
    for (uint32_t seed = 1; seed <= 64; ++seed) {
        Rng rng(seed);
        Occupant placed[8];
        int used = 0;
        bool collision = false;

        for (int player = 0; player < 8; ++player) {
            const int idx = ChooseFor(pads, 8, placed, used, kOccupiedRadius, rng);
            if (idx < 0 || idx >= 8) { collision = true; break; }
            for (int k = 0; k < used; ++k) {
                const float dx = placed[k].x - pads[idx].x;
                const float dy = placed[k].y - pads[idx].y;
                const float dz = placed[k].z - pads[idx].z;
                if (dx * dx + dy * dy + dz * dz <= kOccupiedRadius * kOccupiedRadius)
                    collision = true;
            }
            placed[used++] = {pads[idx].x, pads[idx].y, pads[idx].z};
        }
        CHECK(!collision);
        CHECK(used == 8);
    }

    // Distinctness itself: on one run, all eight indices must differ.
    Rng rng(2024);
    Occupant placed[8];
    int used = 0;
    bool seen[8] = {false};
    bool distinct = true;
    for (int player = 0; player < 8; ++player) {
        const int idx = ChooseFor(pads, 8, placed, used, kOccupiedRadius, rng);
        if (idx < 0 || seen[idx]) distinct = false;
        else seen[idx] = true;
        placed[used++] = {pads[idx].x, pads[idx].y, pads[idx].z};
    }
    CHECK(distinct);

    // A NINTH player (more players than pads): no free pad, so the chooser must
    // fall back to the farthest-from-nearest rule and still return a valid pad.
    const int ninth = ChooseFor(pads, 8, placed, 8, kOccupiedRadius, rng);
    CHECK(ninth >= 0 && ninth < 8);
}

// ---------------------------------------------------------------------------
// The wiring: the bug was never in the arithmetic, it was that nobody called
// anything. A source check, because the call sites need a GL/network context.
// ---------------------------------------------------------------------------
#include <string>
#include <fstream>
#include <sstream>

static std::string ReadFile(const char* path) {
    std::ifstream in(path, std::ios::binary);
    if (!in.good()) return std::string();
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

static void test_wiring() {
    const std::string gs   = ReadFile("Source/Server/GameState.cpp");
    const std::string gsh  = ReadFile("Source/Server/GameState.hpp");
    const std::string srv  = ReadFile("Source/Server/Server.cpp");
    const std::string pawn = ReadFile("Source/Pawn/OzPawnSystem.cpp");
    if (gs.empty() || gsh.empty() || srv.empty() || pawn.empty()) {
        printf("  SKIP  wiring (sources not found from cwd)\n");
        return;
    }

    // The server keeps EVERY playerstart, not just the first.
    CHECK(gs.find("ws.spawns.push_back(p)") != std::string::npos);
    CHECK(gsh.find("std::vector<oz::spawn::Point> spawns;") != std::string::npos);

    // ...and places players through the shared chooser.
    CHECK(gs.find("bool GameState::choose_spawn(") != std::string::npos);
    CHECK(gs.find("oz::spawn::ChooseFor(") != std::string::npos);
    CHECK(gs.find("choose_spawn(player.world_index, player.id, spawn)")
              != std::string::npos);

    // WORLD_CHANGE carries the PER-PLAYER spawn, and moves the server's copy so
    // the next joiner's occupancy test sees it.
    CHECK(srv.find("g_game_state.choose_spawn(world_index, player.id, spawn)")
              != std::string::npos);
    CHECK(srv.find("wcd.spawnX = spawn.x;") != std::string::npos);

    // The respawn teleport sends what the server just chose, not ws.spawn_*.
    CHECK(srv.find("ps.x = sp.position.x;") != std::string::npos);
    CHECK(srv.find("ps.x = ws->spawn_x;") == std::string::npos);

    // The client's local respawn uses the same rule, and no longer hard-codes
    // index 0.
    CHECK(pawn.find("oz::spawn::Choose(") != std::string::npos);
    CHECK(pawn.find("PlayerStartNode* ps = GetFirstPlayerStart();") == std::string::npos);
}

int main() {
    printf("Spawn selection tests\n");
    printf("=====================\n");

    test_rng();
    test_occupied_mask();
    test_choose_basics();
    test_choose_when_all_taken();
    test_eight_players_eight_pads();
    test_wiring();

    printf("=====================\n");
    printf("%d/%d checks passed, %d failed\n", g_checks - g_fail, g_checks, g_fail);
    return g_fail ? 1 : 0;
}
