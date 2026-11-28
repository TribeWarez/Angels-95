#pragma once
// ---------------------------------------------------------------------------
// Pawn/SpawnSelect - which `playerstart` a player is placed at.
//
// Both sides need this rule and they must agree:
//   * the client, for a local death respawn (single-player / offline), and
//   * the server, which is authoritative for join and respawn placement.
//
// It lives here, raylib-free and header-only, for two reasons: the server must
// not pull raylib in just to pick a spawn, and the rule has to be unit-testable
// without a GL context (see tests/SpawnSelect.test.cpp).
//
// The rule:
//   1. A start is OCCUPIED while a LIVING player stands within
//      kOccupiedRadius of it. Dead players do not claim a pad - they are about
//      to be placed by this same function.
//   2. Among the free starts, pick one uniformly at random.
//   3. If every start is occupied (more players than pads), pick the one
//      farthest from its nearest player, so a respawn is never dropped on top
//      of an opponent. Ties go to the lowest index, so the choice is
//      reproducible for a given RNG state.
//
// Before this existed the engine read `m_playerStarts[0]` everywhere, so a
// deathmatch map with eight pads had eight decorations and one real spawn:
// everyone in a session appeared on the same tile, facing the same way.
// ---------------------------------------------------------------------------

#include <cstdint>
#include <ctime>

namespace oz::spawn {

// A spawn point. Coordinates are ENGINE space (Y up), which is what the loader,
// the camera and the server's player position all use.
struct Point {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float yaw = 0.0f;   // degrees, authored OZONE convention
};

// A living player's position, for the occupancy test.
struct Occupant {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

// How close a living player has to be to a pad to claim it. A player is about
// one unit wide, so anything this close is standing on it.
inline constexpr float kOccupiedRadius = 2.0f;

// The selection mask is 32 bits, so this is the hard cap on pads considered at
// once. Way beyond the 8-16 a level ships with.
inline constexpr int kMaxStarts = 32;

// Small xorshift32 RNG.
//
// Deliberately NOT std::rand: that stream is process-global and shared with
// every other caller, so a test cannot pin a sequence and two GameState
// instances in one process would advance the same generator.
struct Rng {
    uint32_t state = 0x9E3779B9u;

    Rng() = default;
    explicit Rng(uint32_t seed) { Seed(seed); }

    void Seed(uint32_t seed) { state = seed ? seed : 0x9E3779B9u; }

    uint32_t Next() {
        uint32_t s = state;
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        state = s;
        return s;
    }

    // Uniform in [0, n). n <= 1 always yields 0, so a one-pad level still works.
    int Below(int n) {
        if (n <= 1) return 0;
        return (int)(Next() % (uint32_t)n);
    }
};

// Seed from the wall clock plus a per-process counter, so two instances built
// in the same second still diverge.
inline uint32_t SeedFromClock() {
    static uint32_t counter = 0;
    counter += 0x9E3779B9u;
    return (uint32_t)std::time(nullptr) ^ counter;
}

// Bit i set = start i is claimed by a living player.
//
// `radius <= 0` disables the test (returns 0) - used by the local respawn, which
// has no other players to avoid.
inline uint32_t OccupiedMask(const Point* starts, int count,
                             const Occupant* players, int playerCount,
                             float radius) {
    if (!starts || count <= 0 || !players || playerCount <= 0 || radius <= 0.0f)
        return 0;
    const float r2 = radius * radius;
    const int n = (count < kMaxStarts) ? count : kMaxStarts;
    uint32_t mask = 0;
    for (int s = 0; s < n; ++s) {
        for (int p = 0; p < playerCount; ++p) {
            const float dx = starts[s].x - players[p].x;
            const float dy = starts[s].y - players[p].y;
            const float dz = starts[s].z - players[p].z;
            if (dx * dx + dy * dy + dz * dz <= r2) {
                mask |= (1u << s);
                break;
            }
        }
    }
    return mask;
}

// Squared distance between a start and an occupant.
inline float Dist2(const Point& s, const Occupant& p) {
    const float dx = s.x - p.x;
    const float dy = s.y - p.y;
    const float dz = s.z - p.z;
    return dx * dx + dy * dy + dz * dz;
}

// Choose a spawn index for one player. Returns -1 when there is nothing to
// choose from (an empty list, or no starts supplied).
inline int Choose(int count, uint32_t occupied,
                  const Point* starts,
                  const Occupant* players, int playerCount,
                  Rng& rng) {
    if (count <= 0 || !starts) return -1;

    // --- 1. A free pad, uniformly at random -------------------------------
    int freeCount = 0;
    const int masked = (count < kMaxStarts) ? count : kMaxStarts;
    for (int i = 0; i < masked; ++i)
        if (!(occupied & (1u << i))) ++freeCount;

    if (freeCount > 0) {
        int pick = rng.Below(freeCount);
        for (int i = 0; i < masked; ++i) {
            if (occupied & (1u << i)) continue;
            if (pick-- == 0) return i;
        }
    }

    // --- 2. Everything is taken: farthest from the nearest player ----------
    // Also the fallback when the list is longer than the 32-bit mask.
    if (!players || playerCount <= 0) return rng.Below(count);

    int best = 0;
    float bestDist = -1.0f;
    for (int s = 0; s < count; ++s) {
        float nearest = Dist2(starts[s], players[0]);
        for (int p = 1; p < playerCount; ++p) {
            const float d = Dist2(starts[s], players[p]);
            if (d < nearest) nearest = d;
        }
        if (nearest > bestDist) {   // strict: ties keep the lower index
            bestDist = nearest;
            best = s;
        }
    }
    return best;
}

// Convenience: mask + choose in one call. This is what both call sites use.
inline int ChooseFor(const Point* starts, int count,
                     const Occupant* players, int playerCount,
                     float radius, Rng& rng) {
    const uint32_t occupied = OccupiedMask(starts, count, players, playerCount, radius);
    return Choose(count, occupied, starts, players, playerCount, rng);
}

} // namespace oz::spawn
