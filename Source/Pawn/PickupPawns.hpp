#pragma once
#include "raylib.h"

class OmegaClient;

// PickupPawns — client-side handler for **networked** pickups only.
//
// Owns the throttled auto-collect loop (E key / walk-over) that queries the
// server-replicated pickup list and sends collect requests. Local/offline
// pickups remain owned by PawnSystem::UpdatePickups. Authoritative pickups are
// granted server-side; this handler only asks the server to collect, and the
// server's answer drives what is drawn via OmegaClient::set_on_pickups_changed
// -> PawnSystem::ApplyPickupNetState.
class PickupPawns {
public:
    static PickupPawns& Instance() {
        static PickupPawns instance;
        return instance;
    }

    void SetClient(OmegaClient* client) { m_client = client; }

    // Scan the server pickup list for a nearby active pickup and request a
    // collect. Called inside the network block of the game loop (throttled
    // internally; `pressedE` widens the range to the interact radius).
    // `local_world` restricts the scan to the world the player is actually in.
    void Update(bool pressedE, const Vector3& playerPos, int local_world, double now);

private:
    PickupPawns() = default;

    // Walk-over collection must be sampled often enough that a sprinting player
    // cannot pass a pickup BETWEEN two scans. At the Quake-ish 14.7 u/s sprint,
    // 0.35 s covered 5.1 u - more than twice the 2 u walk-over radius, so a run
    // past a pickup could miss it entirely. 0.12 s covers 1.76 u, just inside the
    // radius, and the scan itself is a distance check over a list of tens.
    static constexpr double kAutoCollectInterval = 0.12;
    static constexpr float kInteractRange = 5.0f;
    static constexpr float kWalkoverRange = 2.0f;

    // How long to wait before asking the server to re-send its pickup list. Only
    // fires when we are connected, we have local pickups to collect, and we have
    // none from the server — i.e. exactly the "pickups do not work in MP" state
    // that used to be indistinguishable from "nothing is nearby".
    static constexpr double kResyncInterval = 5.0;

    OmegaClient* m_client = nullptr;
    double m_lastCollectTry = 0.0;
    double m_lastResyncTry = -1e9;   // negative so the first frame may try
    bool m_warnedNoWorld = false;
};
