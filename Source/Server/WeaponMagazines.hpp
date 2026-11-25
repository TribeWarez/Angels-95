#pragma once
// ============================================================================
// WeaponMagazines.hpp - the server's copy of each weapon def's `magazine` stat
// ============================================================================
// Header-only so tests/GameState.test.cpp can compare it with the shipped
// GameData weapon .ozls files (test_weapon_magazine_table_matches_defs). That
// test is what turns "silently drifts if a weapon is retuned" below into a CI
// failure.
#include <cstring>

// Magazine size the server records when a player collects a weapon pickup.
//
// The server has NO weapon-def loader: `magazine` lives in the client's `.ozls`
// and the network layer only ever carries the def NAME. This table is therefore
// the server's copy of the defs' authored magazines, and it silently drifts if a
// weapon is retuned on the client. It used to be two strcmps inline at the
// collect site (automag 12, selenite_blade 0, everything else 12), so a rifle
// collected in multiplayer was tracked as a 12-round magazine while the client
// fired 30 - every reload disagreed with the server's accounting.
//
// A melee weapon has no magazine (0). Unknown defs keep the old 12.
inline int DefaultMagazineForWeapon(const char* defName) {
    struct Entry { const char* name; int magazine; };
    static const Entry kWeapons[] = {
        { "pistol_01",     15 },   // Pistol_01.ozls
        { "rifle_01",      30 },   // Rifle_01.ozls
        { "smg_01",        32 },   // SMG_01.ozls
        { "shotgun_01",     6 },   // Shotgun_01.ozls
        { "automag",       12 },   // automag.ozls
        { "flux_carbine",  24 },   // flux_carbine.ozls
        { "selenite_blade", 0 },   // melee
        { "etheral_waver",  0 },   // melee
    };
    if (!defName) return 12;
    for (const Entry& e : kWeapons) {
        if (strcmp(defName, e.name) == 0) return e.magazine;
    }
    return 12;
}

