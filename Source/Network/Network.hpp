#ifndef OMEGA_NETWORK_HPP
#define OMEGA_NETWORK_HPP

#include <cstdint>
#include <cstddef>
#include <functional>
#include <string>
#include <vector>
#include <cstring>
#include <cstdlib>
#include <cstdio>
#include <cmath>
#include <ctime>

#ifdef _WIN32
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #include <winsock2.h>
    #include <ws2tcpip.h>
    #ifdef _MSC_VER
        #pragma comment(lib, "ws2_32.lib")
    #endif
    typedef int socklen_t;
#else
    #include <sys/socket.h>
    #include <netinet/in.h>
    #include <arpa/inet.h>
    #include <netdb.h>      // addrinfo / getaddrinfo / freeaddrinfo
    #include <ifaddrs.h>    // getifaddrs / ifaddrs / freeifaddrs
    #include <net/if.h>     // IFF_UP / IFF_BROADCAST / IFF_LOOPBACK
    #include <unistd.h>
    #include <errno.h>
#endif

namespace net {

constexpr uint32_t MAGIC = 0x4F5A574F;

// Wire protocol version. Sent in every CLIENT_AUTH (see ClientAuthPayload).
//   1 = pre-profile handshake (challenge token only)
//   2 = carries a profile block (ClientAuthPayload::structSize >= kAuthStructSizeV2)
//
// Bump this whenever a change would make an older peer misparse a message —
// NOT for purely additive optional fields. The server rejects a version it does
// not recognise rather than guessing, because a misparse here silently assigns
// the wrong identity to a player.
constexpr uint16_t PROTOCOL_VERSION = 2;

// Size of the v1 CLIENT_AUTH payload: the bare challenge token.
constexpr uint32_t kAuthSizeV1 = sizeof(uint32_t);
constexpr size_t MAX_MESSAGE_SIZE = 1024;
constexpr int HEARTBEAT_INTERVAL = 5;
// Weapon/hotbar slots per player. The server's per-player arrays
// (SERVER_WEAPON_SLOTS), its WEAPON_AMMO / save-file bounds checks and the
// client's LightningEntityManager::HOTBAR_SIZE must all agree; they used to be
// three spellings of a literal 8. The client static_asserts against this.
constexpr int kWeaponSlots = 8;
constexpr int TIMEOUT_INTERVAL = 30;
constexpr int DISCOVERY_PORT = 27100;
// The CLIENT's reply port. A probe is a BROADCAST, but the answer is a UNICAST
// from the server's own address, so Windows' stateful UDP filter does not
// associate it with the outbound probe and drops it unless the client has an
// inbound rule. An ephemeral port cannot be described by such a rule, so the
// client binds this fixed one (discovery_port + 1). That is also why one machine
// can see a server while the other sees nothing: the rule existed for
// AngelServ.exe but not for Angels95.exe.
constexpr int CLIENT_DISCOVERY_PORT = 27101;
constexpr int MAX_PLAYERS = 32;
constexpr int PLAYER_NAME_MAX = 64;
constexpr int IP_STRING_MAX = 48;

// Profile field caps on the wire. The server truncates to these; anything longer
// is discarded rather than trusted.
constexpr int PROFILE_MODEL_MAX = 128;
constexpr int PROFILE_VOICE_MAX = 48;

// Teams the server will ever be able to represent. A client asking for anything
// outside 0..MAX_TEAMS is clamped, not honoured. 0 means "no preference".
constexpr int MAX_TEAMS = 8;

struct NetVec3 {
    float x, y, z;
};

enum class MessageType : uint32_t {
    PING = 1,
    PONG = 2,
    PLAYER_JOIN = 3,
    PLAYER_LEAVE = 4,
    PLAYER_UPDATE = 5,
    GAME_STATE = 6,
    CHAT = 7,
    COMMAND = 8,
    FILE_TRANSFER = 9,
    SCENE_UPDATE = 10,
    // Phase 2: extended game state types
    PICKUP_COLLECT = 11,
    PICKUP_RESPAWN = 12,
    NPC_STATE_UPDATE = 13,
    XP_UPDATE = 14,
    PLAYER_HURT = 15,
    PLAYER_KILL = 16,
    PLAYER_ACTION = 17,
    PICKUP_COLLECTED = 18,
    NPC_DAMAGE = 19,
    WEAPON_AMMO = 20,
    SERVER_CHALLENGE = 21,
    CLIENT_AUTH = 22,
    MELEE_HIT = 23,
    // Server -> client: the profile the server actually accepted for this
    // player, after sanitising and de-duplicating it. The client's requested
    // values are advisory, so it must echo this rather than assume its own.
    PROFILE_STATE = 24,
    // Server -> client: per-player score + team + match-over flag. Additive
    // optional field; old clients hit the default case and ignore it.
    // PROTOCOL_VERSION stays at 2 — a new MessageType is forward/backward
    // compatible by definition.
    SCORE_STATE = 25,
    // Client -> server: "I have no (or stale) pickup state; re-send this
    // player's pickup list for the world they are in." Answered with a run of
    // PICKUP_RESPAWN messages. Added because pickups were otherwise only sent on
    // join and on respawn, so one lost datagram — or a client-side filter that
    // suppressed the request — left a pickup drawn on the floor that could never
    // be collected again. Like any new MessageType this is forward/backward
    // compatible by definition: an older client never sends it, an older server
    // ignores it. PROTOCOL_VERSION stays at 2.
    PICKUP_RESYNC = 26,
    // Client -> server: "put me in world N". The server validates N against its own
    // loaded world list and answers with WORLD_CHANGE; it never trusts the client's
    // idea of what exists.
    //
    // This exists because ServerPlayer::world_index was written once at creation and
    // never updated, so it was permanently 0. That made two authoritative checks
    // compare against 0 forever — collect_pickup's WRONG_WORLD reject (GameState.cpp
    // collect_pickup) and MELEE_HIT's world match — and it pinned the 15 s per-player
    // pickup resync to world 0. Any server whose active world was not index 0 rejected
    // every collect and dropped every melee hit, silently except for one OZ_WARN on
    // the melee path.
    //
    // PROTOCOL_VERSION stays at 2: a new MessageType is forward/backward compatible
    // by definition (an older client never sends it; an older server ignores it),
    // which is the same reasoning as SCORE_STATE and PICKUP_RESYNC.
    REQUEST_WORLD = 27,
    // Server -> client: the world the server actually moved this player into, plus
    // that world's spawn point. Sent as the answer to REQUEST_WORLD and on join, so
    // the client learns the server's decision rather than assuming its request
    // succeeded. `accepted == 0` means the request was refused; `world_index` is
    // then the world the player remains in.
    WORLD_CHANGE = 28,
    // Server -> client (COOP): one world objective's progress. Sent periodically
    // for the player's own world (like SCORE_STATE) and on join, so a lost
    // datagram self-heals. Additive; no PROTOCOL_VERSION bump.
    OBJECTIVE_STATE = 29,
    // --- Party / lobby (Phase 4 scaffold) ---
    PARTY_HELLO = 30,   // C->S  request to join/create a party
    PARTY_STATE = 31,   // S->C  party membership snapshot
    // S->C: a player's cosmetic character + colour. Sent on join for every
    // player already present and broadcast when a new player joins. The id is
    // a strict roster token (no path separators); clients resolve it against
    // characters.cfg and fall back to the default model. A new MessageType is
    // forward/backward compatible by definition, so no PROTOCOL_VERSION bump.
    PLAYER_PROFILE = 32,
    // Client -> server: request a world chunk by index. Server answers with a
    // WORLD_CHANGE-style payload scoped to that chunk (Phase 6 scaffold).
    REQUEST_CHUNK = 33,
    // Server -> client: THIS player's authoritative health/death state. Sent only
    // to the player it names. Server-side damage (NPC contact, projectiles, PvP)
    // used to be invisible to its victim: the server deducted health, set
    // dead/respawn_at and teleported them to spawn 3 s later, but the client was
    // told nothing, so the HUD stayed at 100 and the player kept playing from the
    // death spot. A brand-new MessageType is forward/backward compatible by
    // definition (an older client hits `default` and ignores it), so
    // PROTOCOL_VERSION stays at 2 - the same reasoning as SCORE_STATE.
    PLAYER_STATE = 34,
    // Server -> client(s): a projectile hit a PLAYER. Sent to the attacker and to
    // every client near the impact, so the blood/impact FX is visible to the
    // shooter AND to spectators. NPC hits only ever draw on the shooter's own
    // client, so a PvP hit had no feedback anywhere. Additive: no
    // PROTOCOL_VERSION bump (same reasoning as PLAYER_PROFILE / PLAYER_STATE).
    PLAYER_HIT = 35,
    // Server -> client(s): a one-shot sound another player made (gunshot,
    // footstep), with the position it came from so the receiver can place it in
    // 3D - distance attenuation plus a stereo pan - against its own camera.
    // Gunshots cannot be derived locally (only the shooter knows the trigger
    // broke and which weapon def fired); footsteps ride the same message so a
    // remote player's stride is audible instead of silent.
    //
    // The ASSET PATH never travels: the payload names a def and the receiving
    // client resolves the sound from its own copy of the content, so an older or
    // differently-packed client still agrees, and a hostile client cannot make
    // its peers load an arbitrary file. Additive MessageType: no
    // PROTOCOL_VERSION bump.
    PLAYER_SOUND = 36,
    // Server -> client(s): a combat IMPACT happened at a point (bullet or spell
    // hit an NPC, a wall or a player). The shooter already drew its own FX; this
    // is what lets everyone ELSE see it. `kind` picks the effect (impact spark,
    // blood, spell burst), `element` tints it.
    //
    // It exists because impacts were shooter-local: NPC hits only broadcast the
    // NPC's health, and a round that hit a wall was never reported at all, so a
    // firefight looked like two players shooting at nothing. Additive
    // MessageType - no PROTOCOL_VERSION bump.
    COMBAT_FX = 37,
    // Both ways: worn gear ids by equipment slot plus the active vial. Sent by
    // a client about itself, relayed by the server to the others. Additive
    // MessageType - no PROTOCOL_VERSION bump.
    GEAR_STATE = 38,

    // NPC dialogue, quests and trade (Game/Rpg/RpgWire.hpp). The client asks,
    // the server decides and answers with the player's ledger. Additive - no
    // PROTOCOL_VERSION bump.
    NPC_REQUEST = 39,
    NPC_REPLY = 40,
};

// Melee stamina: the server keeps its own pool per player so a swinging client
// cannot bypass stamina_cost. The regen rate lives in Server/GameState.hpp
// (which the client cannot include); keep the two in step.
constexpr float SERVER_MAX_STAMINA = 100.0f;

// Hard ceiling on the damage ONE PLAYER_ACTION may claim. The client sends the
// VOLLEY total for a multi-pellet weapon (the shotgun's 8 pellets x 9 = 72), so
// this sits far above any shipped weapon while still stopping a client that
// sends INT_MAX and one-shots everything (or a negative value, which used to
// HEAL the target because nothing clamped `npc.health` upward either).
constexpr int PLAYER_MAX_ACTION_DAMAGE = 250;

// The clamp the server applies to a PLAYER_ACTION's `power`. Exposed so the
// rule is testable without a socket, and so a future caller cannot re-derive a
// different bound. A non-positive value becomes 1 rather than 0 or negative:
// damage_player ADDS `-amount`, so a negative claim healed its target.
inline int ClampActionDamage(int power) {
    if (power < 1) return 1;
    if (power > PLAYER_MAX_ACTION_DAMAGE) return PLAYER_MAX_ACTION_DAMAGE;
    return power;
}

// The profile as the server holds it. `displayName` is always safe to print;
// `modelPath`/`voiceSet` are OPAQUE STRINGS THE SERVER NEVER OPENS OR RESOLVES
// — they exist so the client can be told what it asked for. Any future code that
// loads modelPath server-side must treat it as untrusted input.
struct ServerProfile {
    std::string displayName;
    std::string modelPath;
    std::string voiceSet;
    int         team = 0;          // server-assigned; 0 until teams exist
    int         requestedTeam = 0; // UNTRUSTED client hint, clamped on receipt
    int         party_id = 0;      // server-assigned party; 0 = ungrouped
};

struct NetworkPlayer {
    uint32_t id;
    char name[PLAYER_NAME_MAX];
    char ip_address[IP_STRING_MAX];
    uint16_t port;
    bool connected;
    double last_ping;
    double last_seen;
    // Sanitised client profile (protocol v2). `name` above is kept in sync with
    // profile.displayName so existing consumers stay correct.
    ServerProfile profile;
    // True once this player authenticated at v2 or later.
    bool profile_received = false;
};

#pragma pack(push, 1)
struct NetworkMessage {
    uint32_t magic;
    uint32_t type;
    uint32_t size;
    uint32_t sequence;
    uint32_t timestamp;
    uint8_t payload[MAX_MESSAGE_SIZE];
};
#pragma pack(pop)

// Header bytes in front of `payload` on the wire.
constexpr size_t kMessageHeaderSize = offsetof(NetworkMessage, payload);

// Validate a received datagram and normalise the buffer. Accepts any datagram
// that carries the header plus `size` payload bytes, not only a full
// sizeof(NetworkMessage): today every sender transmits the whole 1044-byte
// struct regardless of payload, and a receiver that insisted on that size made
// it impossible to ever send less. Shipping this receiver FIRST is what makes a
// later "send header + size" change backward compatible (review plan E3).
// Also rejects a `size` beyond MAX_MESSAGE_SIZE (previously never checked) and
// zeroes the payload past `size`, so a handler that memcpy()s a full struct to
// read an optional tail sees zeros, never the previous datagram's bytes.
inline bool AcceptDatagram(NetworkMessage& msg, size_t bytes) {
    if (bytes < kMessageHeaderSize) return false;
    if (msg.magic != MAGIC) return false;
    if (msg.size > MAX_MESSAGE_SIZE) return false;
    if (bytes < kMessageHeaderSize + msg.size) return false;
    std::memset(msg.payload + msg.size, 0, MAX_MESSAGE_SIZE - msg.size);
    return true;
}

// Build the on-the-wire record: the header plus exactly `size` payload bytes,
// inside a ZEROED message.
//
// Every sender declares `NetworkMessage msg;` (uninitialised) and memcpy's only
// its payload into it, then sends sizeof(msg). The bytes past the payload were
// therefore whatever the stack held - previously parsed packets from other
// players, pointers, possibly strings - and both peers stop reading at `size`,
// so nothing ever looked wrong. ONE builder instead of every call site having to
// remember `{}`, and `size` is clamped to the buffer it describes.
inline NetworkMessage MakeSendRecord(const NetworkMessage& msg) {
    NetworkMessage out{};
    out.magic     = msg.magic;
    out.type      = msg.type;
    out.sequence  = msg.sequence;
    out.timestamp = msg.timestamp;
    const size_t n = (msg.size < sizeof(out.payload)) ? (size_t)msg.size
                                                      : sizeof(out.payload);
    std::memcpy(out.payload, msg.payload, n);
    out.size = (uint32_t)n;
    return out;
}

// ---------------------------------------------------------------------------
// Client profile sync (protocol v2)
// ---------------------------------------------------------------------------
// Everything in ClientAuthPayload is CLIENT-CLAIMED and therefore UNTRUSTED.
// The server treats it as a request and answers with the values it accepted
// (PROFILE_STATE), so a client can never assume its own copy was honoured.
//
// In particular `requestedTeam` is a *preference hint only*. The server owns
// team assignment: it has no team concept yet, and when one lands the
// server-side decision is authoritative. Nothing about scoring may ever read
// this field as if it were verified.
//
// `structSize` makes the tail forward-compatible: a peer that recognises only
// the first N bytes can read those and ignore the rest, so optional fields can
// be appended later without another version bump.
#pragma pack(push, 1)
struct ClientAuthPayload {
    uint32_t challengeToken;                       // also the v1 payload, alone
    uint16_t protocolVersion;
    uint16_t structSize;                           // == sizeof(ClientAuthPayload)
    char     displayName[PLAYER_NAME_MAX];
    char     modelPath[PROFILE_MODEL_MAX];         // opaque to the server
    char     voiceSet[PROFILE_VOICE_MAX];          // opaque to the server
    int32_t  requestedTeam;                        // UNTRUSTED hint, 0 = none
};

// Minimum bytes the server must see before it may read the version/profile.
// A shorter payload is a v1 client, which is still accepted (see below).
constexpr uint32_t kAuthSizeV2 = offsetof(ClientAuthPayload, displayName);

// Server -> client: the sanitised profile actually in force for a player.
struct ProfileStateData {
    uint32_t playerId;
    int32_t  team;                                  // server-assigned (always 0 today)
    int32_t  requestedTeam;                         // what the server stored from the client
    uint8_t  nameWasChanged;                        // 1 => server rewrote displayName
    char     displayName[PLAYER_NAME_MAX];
};
#pragma pack(pop)

// Is a DIRECTED server message (PLAYER_STATE, the PLAYER_HURT echo) meant for
// this client?
//
// `have_self` is the PROFILE_STATE validity flag, not a sentinel id: player ids
// are slot indices, so 0 is a REAL player and "-1 means unknown" is not
// expressible. Comparing against 0 would drop every message addressed to the
// first player; requiring a valid flag before filtering keeps a message that
// arrives before PROFILE_STATE (UDP orders nothing) from being discarded.
inline bool DirectedIsForSelf(bool have_self, uint32_t self_id, uint32_t message_id) {
    return !have_self || message_id == self_id;
}

// ---------------------------------------------------------------------------
// Profile sanitising (server side; exposed for tests)
// ---------------------------------------------------------------------------
// Strip control characters, collapse nothing else, and cap the length.
// Returns an empty string when nothing printable survives, so callers can
// substitute a fallback rather than accepting an empty identity.
std::string SanitizeDisplayName(const std::string& raw, size_t max_len);

// Cap and scrub an asset reference (model path / voice set). Rejects any path
// containing a ".." segment and drops characters outside printable ASCII.
// Never resolves or opens the result.
std::string SanitizeAssetRef(const std::string& raw, size_t max_len);

// Character roster id: ASCII alphanumerics, '_' and '-', 1..31 chars. Unlike an
// asset ref this contains no path separators at all, because the id is
// rebroadcast to every client and must never become a path a peer can ask
// another peer to load.
std::string SanitizeCharacterId(const std::string& raw, size_t max_len = 31);

// Clamp a client-claimed team into 0..MAX_TEAMS. Out-of-range becomes 0
// ("no preference") rather than clamping to an arbitrary team, so a hostile
// value cannot steer team assignment by sitting near a boundary.
int ClampRequestedTeam(int32_t raw);

// Make `name` unique among `taken` by appending "(2)", "(3)", ... Truncates the
// base name as needed so the result always fits.
std::string MakeUniqueName(const std::string& name, const std::vector<std::string>& taken);

// Player stance, replicated so remote clients can render crouch/sprint.
enum PlayerStance : uint8_t {
    STANCE_STAND  = 0,
    STANCE_CROUCH = 1,
    STANCE_SPRINT = 2
};

struct PlayerUpdateData {
    uint32_t player_id;  // 0 for client→server; server fills when relaying
    NetVec3 position;
    float yaw;
    float pitch;
    float health;
    float mana;
    float psychic_energy;
    int level;
    int xp;
    int inventory[5]; // Objects 1-5 ownership flags
    uint8_t stance;   // net::PlayerStance of the sender (crouch/sprint)
};

struct PickupCollectData {
    uint32_t player_id;
    int pickup_id;
    int world_index;
    char weapon_def_name[64]; // for weapon pickups
};

// Server -> client: a pickup's state. Also used as the re-sync answer to a
// rejected collect and for the periodic full snapshot. The join snapshot sends
// EVERY pickup in the world, including consumed ones (`active == 0`), so the
// client hides a pickup another player already took instead of drawing it
// forever and getting NOT_FOUND on every walk-over.
//
// FORWARD COMPATIBILITY: `typeName` and `active` are optional trailing fields,
// following the same pattern as ClientAuthPayload::structSize. A reader MUST
// accept a message whose `size` stops before them (missing name = empty;
// missing `active` = active) and must never require them. That is why the client
// checks against kPickupRespawnSizeBase / kPickupRespawnSizeWithActive rather
// than sizeof(): bumping PROTOCOL_VERSION is for changes that would make an
// older peer MISPARSE a message, and an unread tail does not.
struct PickupRespawnData {
    int pickup_id;
    int world_index;
    NetVec3 position;
    int type;       // PickupType as int
    int value;
    char weapon_def_name[64]; // for weapon pickups
    // --- optional tail; may be absent on an older peer ---
    char typeName[64];        // authored World.ozone pickup name, "" if unknown
    // --- optional tail #2; absent on a peer that predates it ---
    // 0 = the server has this pickup consumed/inactive. The join snapshot and
    // every re-sync send INACTIVE pickups too, so a client learns that a pickup
    // another player already took must not be drawn (and therefore not walked
    // into forever — the server would answer NOT_FOUND every time). A legacy
    // reader ignores this byte and keeps the old "present means active" rule.
    uint8_t active;
};

// Bytes a reader must see before it can use everything except `typeName`.
constexpr uint32_t kPickupRespawnSizeBase = offsetof(PickupRespawnData, typeName);
// Bytes a reader must see before it can trust `active` (everything before it,
// inclusive). Shorter messages are treated as active, never as inactive.
constexpr uint32_t kPickupRespawnSizeWithActive =
    offsetof(PickupRespawnData, active) + sizeof(uint8_t);

struct NpcStateUpdateData {
    int world_index;
    int npc_index;       // index in global_npcs or partition_npcs
    int partition_index; // -1 for global NPCs
    NetVec3 position;
    float yaw;
    int state;          // NpcState as int
    int health;
    bool active;
    char npc_type[32];  // pawn def name (e.g. "Walker") so clients spawn the right sprite/scream
};

// Client -> server world request. The client names a world by its INDEX into the
// server's loaded world list, because that is what every other message already
// carries (`world_index` on pickup, melee and NPC payloads) and what the client
// itself learned from SCENE_UPDATE's world list.
//
// UNTRUSTED: the client-claimed index is validated against the server's own world
// count before use. A client cannot create a world, move itself into a world that
// does not exist, or move a DIFFERENT player.
struct RequestWorldData {
    int world_index;
};

// Server -> client world assignment. See WORLD_CHANGE in MessageType.
struct WorldChangeData {
    int world_index;   // the world the player is now IN (never -1)
    int accepted;      // 1 = the request was honoured, 0 = refused, player unchanged
    float spawnX;      // optional tail: authoritative spawn for that world
    float spawnY;
    float spawnZ;
    // Optional SECOND tail: the `: mission` this world implements ("" when the
    // world is not in the hierarchy or the arc is OFF). Co-op clients use it for
    // the mission's authored start/complete beats; objectives stay
    // OBJECTIVE_STATE's job, and the name is deliberately NOT bound into the
    // client's GameManager — a multiplayer session must not overwrite a
    // single-player `Campaign.sav`.
    char mission[40];
};

// Bytes a reader must see before it can trust the trailing spawn. The world
// assignment itself is what gates pickup and melee validation, so a peer predating
// the tail still gets the part that matters.
//
// Gate on THESE, never on sizeof(WorldChangeData) — requiring the full size made a
// client drop every message from a server predating the field, which is the same
// trap as PickupRespawnData::typeName. Each tail has its own gate so adding one
// does not silently hide the one before it.
constexpr uint32_t kWorldChangeSizeBase = offsetof(WorldChangeData, spawnX);
constexpr uint32_t kWorldChangeSizeWithSpawn = offsetof(WorldChangeData, mission);
constexpr uint32_t kWorldChangeSizeWithMission = sizeof(WorldChangeData);

// The mission field is fixed-size and the send site uses strncpy, so a longer
// name truncates on the wire with no error anywhere. Shipped max is 24 chars;
// Server::send_world_change warns when this fails, the same rule as
// kObjectiveIdMax.
constexpr size_t kMissionNameMax = sizeof(WorldChangeData::mission);
constexpr bool MissionNameFits(const std::string& name) {
    return name.size() < kMissionNameMax;
}

// Server -> client COOP objective progress (OBJECTIVE_STATE). One objective per
// message; the server sends the player's own world's objectives periodically, so
// a lost datagram self-heals. See OBJECTIVE_STATE in MessageType.
struct ObjectiveStateData {
    int  world_index;      // which world the objective belongs to
    int  progress;
    int  target;           // <= 0 = binary objective
    char id[32];           // objective id (null-terminated)
};
// The id field is a fixed 32 bytes and the send site uses strncpy: a longer id
// is silently truncated on the wire, so the client's copy stops matching the
// server's. Objective ids are def names (shipped max: 24 chars). GameState
// warns at seed time when this fails; this predicate is the one definition.
constexpr size_t kObjectiveIdMax = sizeof(ObjectiveStateData::id);
constexpr bool ObjectiveIdFits(const std::string& id) {
    return id.size() < kObjectiveIdMax;
}

// --- Party / lobby (Phase 4 scaffold) ---
constexpr size_t kMaxName = PLAYER_NAME_MAX;
struct PartyHelloData {
    char displayName[kMaxName];   // untrusted; server sanitises
    int  requested_team;          // untrusted hint
};

// S->C cosmetic profile. `character` is a roster id (not a path). `color` is
// the client's requested palette index, validated by the server; 0 = unassigned
// (clients fall back to their deterministic id colour).
struct PlayerProfileData {
    uint32_t player_id;
    char     character[32];
    uint8_t  color;
    uint8_t  reserved[3];
};
constexpr size_t kPlayerProfileSizeBase = sizeof(PlayerProfileData);

struct XpUpdateData {
    uint32_t player_id;
    int xp;
    int level;
    int xp_to_next;
};

struct PlayerHurtData {
    uint32_t player_id; // victim
    int damage;
    float remaining_health;
};

// Server -> client: one player's authoritative health/death state.
//
// SCALE/UNITS: health and max_health are the SERVER's integers. `teleport` is 1
// only on a respawn (the server has already moved its own copy of the player, so
// the client must follow); a damage update must never yank the player to spawn.
// `respawn_seconds` is the remaining wait, for a countdown UI.
//
// Gated on sizeof(): unlike a tail appended to an existing message, an older peer
// has no case for this type at all, so a full-size requirement costs no
// compatibility. Extending it later should follow the optional-tail pattern.
struct PlayerStateData {
    uint32_t player_id;
    int32_t  health;
    int32_t  max_health;
    // Health actually removed by this event. The client needs it for the hurt
    // feedback and the `player.hurt` event: deriving it from consecutive health
    // values would fire a false hurt on the first message of a session (health
    // restored from a save is often below max).
    int32_t  damage;
    uint32_t dead;             // 1 = dead, respawn pending
    float    respawn_seconds;  // remaining wait; 0 when alive
    uint32_t teleport;         // 1 = move the local player to (x,y,z)
    float    x, y, z;
};

struct PlayerKillData {
    uint32_t killer_id;
    uint32_t victim_id;
};

struct PickupCollectedData {
    uint32_t player_id;
    int pickup_id;
    // Required: pickup ids restart at 0 per world, so (pickup_id) alone is not
    // unique across the partition set the client holds. Without this, collecting
    // pickup 4 in world 1 also hides pickup 4 in every other loaded world.
    int world_index;
    int item_id;
    int quantity;
    char weapon_def_name[64]; // for weapon pickups
};

struct WeaponAmmoData {
    uint32_t player_id;
    int slot;           // hotbar slot 0-7
    int ammo;           // current ammo count
    int magazine;       // max ammo
    int action;         // 0=fire, 1=reload, 2=sync
};

struct GearStateData {
    uint32_t player_id;
    int32_t ids[8];
    int32_t vial_tier;
};

struct WeaponFireData {
    uint32_t player_id;
    float origin_x, origin_y, origin_z;
    float dir_x, dir_y, dir_z;
    int weapon_type; // 1 = wand/energy bolt
    int power;       // damage multiplier

    // OPTIONAL TAIL (everything below `kWeaponFireSizeBase`). A pre-tail client
    // sends only the fields above, which is why the size gate is the base and
    // the tail is zero-filled when it is missing.
    //
    // `def` is what makes a shot reproducible on the server: the old packet
    // carried a hardcoded `weapon_type` and `power`, so the server simulated
    // every weapon with speed 20 / lifetime 2 and had no idea a spell was even
    // being cast (`spells sent NOTHING`). The def NAME (not a path) is resolved
    // against the server's own content, so a hostile client cannot invent stats.
    char     def[32];
    uint8_t  kind;        // 0 = bullet, 1 = spell
    uint8_t  element;     // SpellElement index (spell FX tint; 0 for bullets)
    uint8_t  count;       // projectiles in this volley (>= 1)
    uint8_t  reserved;
    float    speed;       // observed projectile speed (hint; server clamps)
    float    lifetime;    // observed lifetime (hint; server clamps)
    float    spread;      // degrees (hint; server clamps)
};
constexpr size_t kWeaponFireSizeBase = offsetof(WeaponFireData, def);
constexpr size_t kWeaponFireSizeWithTail = sizeof(WeaponFireData);
constexpr size_t kWeaponDefNameMax = sizeof(WeaponFireData::def);

// Server -> client(s): one combat impact. `x,y,z` is the impact point and
// `dir_*` the OUTWARD normal (the shot's travel reversed, the same convention
// PlayerHitData uses), so the receiver can hand it straight to CombatFX.
enum CombatFxKind : uint8_t {
    COMBAT_FX_WORLD  = 0,   // spark + decal on geometry
    COMBAT_FX_BLOOD  = 1,   // NPC/pawn blood
    COMBAT_FX_SPELL  = 2,   // elemental burst (uses `element`)
};
struct CombatFxData {
    uint32_t kind;          // CombatFxKind
    uint32_t element;       // SpellElement index (0 = default)
    float    x, y, z;
    float    dir_x, dir_y, dir_z;
};
constexpr size_t kCombatFxSize = sizeof(CombatFxData);

struct NpcDamageData {
    uint32_t player_id;
    int world_index;
    int npc_index;
    int partition_index; // -1 for global NPCs
    int damage;
};

// Melee hit reporting to the server. The client resolves the target locally
// (nearest pawn in reach, unobstructed by geometry) and the server
// re-validates the distance against the NPC's own position before applying
// damage, so a client cannot claim a hit it did not make. reach/stamina_cost
// travel with the report so the server can enforce the same limits and keep
// its own stamina pool in step with the client.
struct MeleeHitData {
    uint32_t player_id;
    int world_index;
    int npc_index;
    int partition_index;   // -1 = global NPC
    int damage;
    float reach;
    float stamina_cost;
    float origin_x, origin_y, origin_z;
    float dir_x, dir_y, dir_z;
};

struct ChatData {
    char text[256];
};

struct ScoreStateData {
    uint32_t player_id;
    int32_t  score;
    int32_t  team;          // server-assigned, authoritative
    int32_t  winningTeam;   // -1 when match not over
    uint8_t  matchOver;
};

// Optional tail on SCORE_STATE: the scoreboard's own columns. Servers that do
// not fill it (and clients that predate it) keep the base record, so this is the
// usual additive-tail shape and NOT a PROTOCOL_VERSION bump. A client must gate
// on `msg.size >= kScoreStateSizeWithTotals` before reading name/kills/deaths,
// exactly like WorldChangeData's spawn/mission tails.
//
// The wire layout is `ScoreStateData` followed immediately by `ScoreStateTotals`
// (built by memcpy in Server.cpp), NOT one struct: the base has tail padding, so
// a combined struct's field offset depends on the compiler while the reader
// slices by sizeof(ScoreStateData). Keep the two sizes explicit.
constexpr size_t kScoreStateSizeBase = sizeof(ScoreStateData);

struct ScoreStateTotals {
    char     name[24];      // display name; "" when the server does not send it
    uint16_t kills;
    uint16_t deaths;
};
constexpr size_t kScoreStateSizeWithTotals = kScoreStateSizeBase + sizeof(ScoreStateTotals);

// Second optional tail, after ScoreStateTotals: the match result and the
// intermission countdown. Gate on `msg.size >= kScoreStateSizeWithMatch`; an
// older server stops at the totals and the client falls back to `winningTeam`.
// `winningPlayer` is the free-for-all winner (UINT32_MAX = draw or team mode) -
// a Deathmatch puts everyone on team 0, so winningTeam alone could only ever
// announce "Team 0 wins". `intermissionSeconds` counts down to the next match
// while matchOver is set (0 = no restart is coming).
struct ScoreStateMatch {
    uint32_t winningPlayer;
    uint16_t intermissionSeconds;
    uint16_t reserved;
};
constexpr size_t kScoreStateSizeWithMatch = kScoreStateSizeWithTotals + sizeof(ScoreStateMatch);

struct CommandData {
    char cmd[64];
    char args[256];
};

// S->C: one player-on-player projectile hit. `x,y,z` is the projectile's impact
// point and `dir_*` the OUTWARD normal there (the shot's travel reversed, the
// same vector the local NPC-hit path computes as normalize(-velocity)), so the
// receiver sprays the impact/blood with the exact calls an NPC hit uses. The
// client draws it gated on the Gore setting.
struct PlayerHitData {
    uint32_t victim_id;
    uint32_t attacker_id;   // UINT32_MAX when nothing owns the shot
    float    x, y, z;
    float    dir_x, dir_y, dir_z;
    int32_t  damage;
};

// Kind of a PLAYER_SOUND event. The sound itself is resolved on the receiving
// client from the DEF named in the payload, so the wire carries no asset path.
enum PlayerSoundKind : uint8_t {
    PLAYER_SOUND_FIRE      = 0,   // def = weapon def -> fire_sound / _volume / _pitch
    PLAYER_SOUND_STEP_WALK = 1,   // def = ""       -> Player walk_sound
    PLAYER_SOUND_STEP_RUN  = 2,   // def = ""       -> Player run_sound
};
constexpr int kPlayerSoundKindCount = 3;

// C->S: the sender made a sound at (x,y,z); the server overwrites player_id.
// S->C: relayed to the other players in the SAME WORLD. `def` is a def NAME
// (not a path) and is validated by the server: printable, no separators, and
// shorter than the field.
struct PlayerSoundData {
    uint32_t player_id;
    uint8_t  kind;          // PlayerSoundKind
    uint8_t  reserved[3];
    float    x, y, z;       // engine space (Y up)
    char     def[32];
};
constexpr size_t kPlayerSoundDefMax = sizeof(PlayerSoundData::def);

// Is `def` usable as a def NAME? Printable ASCII, no path separators and no
// drive/URL colon, and short enough to fit `maxLen` (NUL included). An EMPTY
// name is valid: it means "the Player def" (footsteps).
//
// This is the trust boundary between what a client claims and what its peers
// resolve against their own content, so it lives next to the payload it guards
// and is unit-tested, instead of being an inline loop in one handler.
inline bool IsDefNameToken(const char* def, size_t maxLen) {
    if (!def) return false;
    size_t n = 0;
    for (const char* c = def; *c; ++c, ++n) {
        if (n + 1 >= maxLen) return false;          // would need truncation
        const unsigned char u = (unsigned char)*c;
        if (u < 0x20 || u == 0x7F) return false;    // control characters
        if (*c == '/' || *c == '\\' || *c == ':') return false;
    }
    return true;
}

struct SceneUpdateData {
    uint32_t data_size;
    char data[MAX_MESSAGE_SIZE - sizeof(uint32_t)];
};

struct ServerCallbacks {
    std::function<void(NetworkPlayer& player)> on_player_join;
    std::function<void(NetworkPlayer& player)> on_player_leave;
    std::function<void(const NetworkMessage& msg, const NetworkPlayer& sender)> on_message_received;
};

struct ClientCallbacks {
    std::function<void()> on_connected;
    std::function<void()> on_disconnected;
    std::function<void(const NetworkMessage& msg)> on_message_received;
};

// ---------------------------------------------------------------------------
// Platform socket helpers (internal)
// ---------------------------------------------------------------------------
#ifdef _WIN32
    #define TO_SOCK(fd)  ((SOCKET)(intptr_t)(fd))
    #define sock_fd_good(fd) ((int)(fd) >= 0)
    #define sock_fd_bad(fd)  ((int)(fd) < 0)
    #define close_sock(fd)  closesocket(TO_SOCK(fd))
    #define sock_set_opt(opt,optlen) (const char*)(opt),(optlen)
    #define sock_sendto_buf(buf,len) (const char*)(buf),(int)(len)
    #define sock_recvfrom_buf(buf,len) (char*)(buf),(int)(len)
#else
    #define TO_SOCK(fd)  (fd)
    #define sock_fd_good(fd) ((fd) >= 0)
    #define sock_fd_bad(fd)  ((fd) < 0)
    #define close_sock(fd)  close(fd)
    #define sock_set_opt(opt,optlen) (opt),(optlen)
    #define sock_sendto_buf(buf,len) (buf),(len)
    #define sock_recvfrom_buf(buf,len) (buf),(len)
#endif

// ---------------------------------------------------------------------------
// NetworkServer
// ---------------------------------------------------------------------------
class NetworkServer {
public:
    NetworkServer();
    ~NetworkServer();
    NetworkServer(const NetworkServer&) = delete;
    NetworkServer& operator=(const NetworkServer&) = delete;
    NetworkServer(NetworkServer&&) = delete;
    NetworkServer& operator=(NetworkServer&&) = delete;

    // bind_ip: literal IPv4 to bind the GAME socket to, or nullptr/"" for all
    // interfaces. AngelServ's --bind used to reach only the HTTP listener,
    // leaving the UDP game port open on every interface.
    bool init(uint16_t port, uint32_t max_players = MAX_PLAYERS,
              const char* bind_ip = nullptr);
    bool start();
    void stop();
    void update();

    void set_callbacks(ServerCallbacks cb) { m_callbacks = std::move(cb); }

    bool send_message(const NetworkPlayer& player, const NetworkMessage& msg);
    bool broadcast_message(const NetworkMessage& msg);

    // Force-disconnect a player by id (admin kick). Fires on_player_leave.
    // Returns false if the id is unknown.
    bool kick_player(uint32_t id);

    uint32_t player_count() const { return m_player_count; }
    const std::vector<NetworkPlayer>& players() const { return m_players; }
    bool is_running() const { return m_running; }

private:
    bool        m_winsock_initialized = false;
    int         m_socket_fd = -1;
    struct sockaddr_in m_address;
    uint16_t    m_port = 0;
    bool        m_running = false;
    std::vector<NetworkPlayer> m_players;
    uint32_t    m_player_count = 0;
    uint32_t    m_message_sequence = 0;
    double      m_last_heartbeat = 0;
    ServerCallbacks m_callbacks;

    // Pending connection tracking (3-way handshake)
    static constexpr int MAX_PENDING_PER_IP = 3;
    static constexpr double PENDING_TIMEOUT = 5.0;
    struct PendingConnection {
        char ip_address[IP_STRING_MAX];
        uint16_t port;
        uint32_t challenge_token;
        double start_time;
        int retries;
    };
    std::vector<PendingConnection> m_pending;
    uint32_t m_next_challenge = 1;
};

// ---------------------------------------------------------------------------
// NetworkClient
// ---------------------------------------------------------------------------
class NetworkClient {
public:
    NetworkClient();
    ~NetworkClient();
    NetworkClient(const NetworkClient&) = delete;
    NetworkClient& operator=(const NetworkClient&) = delete;

    bool connect(const char* server_ip, uint16_t port);
    void disconnect();
    void update();
    bool send_message(const NetworkMessage& msg);
    void set_callbacks(ClientCallbacks cb) { m_callbacks = std::move(cb); }

    // Profile to present at authentication (protocol v2). Called by the client
    // layer from the active PlayerProfile; the transport itself just ships the
    // strings, so it stays independent of where they came from.
    void set_profile(const std::string& displayName,
                     const std::string& modelPath,
                     const std::string& voiceSet,
                     int requestedTeam) {
        m_profile_display = displayName;
        m_profile_model   = modelPath;
        m_profile_voice   = voiceSet;
        m_profile_team    = requestedTeam;
    }

    // The profile the server accepted for us (PROFILE_STATE). Empty until the
    // server replies; `has_server_profile` tells them apart.
    bool has_server_profile() const { return m_server_profile_valid; }
    const ServerProfile& server_profile() const { return m_server_profile; }

    // The id the server assigned us, from PROFILE_STATE. A separate validity flag
    // because 0 is a REAL id (ids are slot indices): "not told yet" and "I am
    // player 0" must not be conflated - the same distinction server_world_index()
    // makes with -1.
    bool has_profile_player_id() const { return m_profile_player_id_valid; }
    uint32_t profile_player_id() const { return m_profile_player_id; }
    void clear_server_profile() {
        m_server_profile_valid = false;
        m_server_profile = ServerProfile();
        m_profile_player_id_valid = false;
        m_profile_player_id = 0;
    }

    bool is_connected() const { return m_connected; }
    bool is_connecting() const { return m_connecting; }
    const std::string& get_server_ip() const { return m_server_ip; }
    uint16_t server_port() const { return m_server_port; }
    double get_last_ping_time() const { return m_last_ping_time; }
    double get_last_pong_time() const { return m_last_pong_time; }
    double get_rtt_s() const { return m_rtt; }
    int get_ping_ms() const { return static_cast<int>(std::round(m_rtt * 1000.0)); }
    void set_ping_interval(double seconds) { m_ping_interval = seconds; }

private:
    bool        m_winsock_initialized = false;
    int         m_socket_fd = -1;
    struct sockaddr_in m_server_address;
    bool        m_connected = false;
    bool        m_connecting = false;
    std::string m_server_ip;
    uint16_t    m_server_port = 0;
    uint32_t    m_message_sequence = 0;
    double      m_last_ping_time = 0;
    double      m_last_pong_time = 0;
    ClientCallbacks m_callbacks;

    // Real RTT measurement: the client sends PING with an incremented
    // sequence and records the send time; the server echoes the sequence on
    // PONG, which pairs the round trip.
    double      m_rtt = 0;
    double      m_ping_sent_at = 0;
    double      m_last_ping_sent = 0;
    double      m_ping_interval = 5.0;
    uint32_t    m_pending_ping_seq = 0xFFFFFFFF;

    // Handshake state
    int         m_handshake_retries = 0;
    uint32_t    m_challenge_token = 0;
    double      m_handshake_start = 0;
    static constexpr int MAX_HANDSHAKE_RETRIES = 5;
    static constexpr double HANDSHAKE_TIMEOUT = 2.0;

    // Outgoing profile (see set_profile).
    std::string m_profile_display;
    std::string m_profile_model;
    std::string m_profile_voice;
    int         m_profile_team = 0;

    // Profile the server confirmed via PROFILE_STATE.
    ServerProfile m_server_profile;
    bool          m_server_profile_valid = false;
    // Our own server-assigned id, from PROFILE_STATE (see has_profile_player_id).
    uint32_t      m_profile_player_id = 0;
    bool          m_profile_player_id_valid = false;

    // Fill `out` with the auth payload for `token`, truncating every string to
    // its wire cap so the copy into NetworkMessage::payload is always safe.
    void BuildAuthPayload(uint32_t token, ClientAuthPayload& out) const;
};

// ---------------------------------------------------------------------------
// NetworkDiscovery
// ---------------------------------------------------------------------------
struct DiscoveredServer {
    std::string name;
    std::string version;
    std::string ip;
    uint16_t port = 0;
    uint32_t cur_players = 0;
    uint32_t max_players = 0;
    // Optional tail fields (new servers). Old servers omit them; old clients
    // ignore them because they stop parsing after the players token.
    std::string map;
    uint16_t http_port = 0;
    bool password = false;
    double last_seen = 0.0;   // monotonic seconds, for staleness pruning
};

class NetworkDiscovery {
public:
    NetworkDiscovery();
    ~NetworkDiscovery();
    NetworkDiscovery(const NetworkDiscovery&) = delete;
    NetworkDiscovery& operator=(const NetworkDiscovery&) = delete;

    // Server mode: pass the game port (announces presence + answers probes).
    // Client mode: pass 0 (sends probes, collects OZRESPONSE replies).
    // `discovery_port` defaults to DISCOVERY_PORT; tests pin an unusual one so a
    // real server on the host cannot answer for the one under test.
    bool init(const char* game_name, const char* game_version, uint16_t port,
              uint16_t discovery_port = DISCOVERY_PORT);
    bool start();
    void stop();
    void update();
    bool send_request();
    bool parse_response(const char* response,
                        std::string& out_name,
                        std::string& out_version,
                        uint32_t& out_cur_players,
                        uint32_t* out_max_players,
                        uint16_t* out_port = nullptr,
                        std::string* out_map = nullptr,
                        uint16_t* out_http_port = nullptr,
                        bool* out_password = nullptr);

    // Server mode: keep the announced player counts current.
    void set_player_count(uint32_t cur, uint32_t max) {
        m_current_players = cur;
        m_max_players = max;
    }

    // Server mode: publish the optional tail (map/HTTP port/password) in the
    // discovery reply. Call on startup and whenever the active map changes.
    void set_server_info(uint16_t http_port, const char* map, bool password) {
        m_http_port = http_port;
        m_server_map = map ? map : "";
        m_has_password = password;
    }

    // Client mode: copy currently-known servers (entries unseen for >9s are dropped).
    void poll_discovered(std::vector<DiscoveredServer>& out);

    bool is_running() const { return m_running; }

    // ---- diagnostics ------------------------------------------------------
    // A scan that finds nothing is a RESULT, not an endless "scanning..." state.
    // Everything below exists so "I don't see the server" can be answered from
    // the log or the UI instead of guessed at.
    struct TargetInfo {
        char address[32] = {0};   // "255.255.255.255", "127.0.0.1", "192.168.2.255"
        char iface[32]   = {0};   // adapter name when the OS reports one
        bool loopback    = false;
    };
    enum class ScanState { Idle, Scanning, Found, TimedOut };

    const std::vector<TargetInfo>& targets() const { return m_targets; }
    const std::string& last_error() const { return m_last_error; }
    unsigned probes_sent()   const { return m_probes_sent; }
    unsigned send_failures() const { return m_send_failures; }
    unsigned replies_seen()  const { return m_replies; }
    bool probe_left_host()   const { return m_probe_left_host; }
    int      discovered_count() const { return (int)m_discovered.size(); }
    // The port start() bound: the discovery port in server mode, discovery+1 in
    // client mode, 0 when the client had to fall back to an ephemeral one.
    unsigned bound_port() const { return (unsigned)m_bound_port; }

    // Client: start a scan. Clears results and counters; `now` is the caller's
    // clock (GetTime in the menu) so TickScan uses the same one.
    void BeginScan(double now);
    // Client: what the UI should show. Ends in Found (something answered) or
    // TimedOut (nothing did) instead of scanning forever.
    ScanState TickScan(double now, double timeout_seconds = 5.0);
    int found_count() const { return (int)m_discovered.size(); }

private:
    void handle_datagram(char* buf, size_t len, uint32_t sender_addr, uint16_t sender_port);

    bool        m_winsock_initialized = false;
    int         m_socket_fd = -1;
    // Every destination a probe/announce goes to: the global broadcast, loopback
    // and one REAL per-interface broadcast (SIO_GET_INTERFACE_LIST / getifaddrs -
    // no /24 guess). Index i of m_broadcasts corresponds to index i of m_targets.
    std::vector<struct sockaddr_in> m_broadcasts;
    std::vector<TargetInfo> m_targets;
    std::string m_last_error;
    unsigned    m_probes_sent = 0;
    unsigned    m_send_failures = 0;
    unsigned    m_replies = 0;
    bool        m_probe_left_host = false;
    bool        m_broadcast_warned = false;
    bool        m_partial_warned = false;
    bool        m_running = false;
    uint16_t    m_discovery_port = DISCOVERY_PORT;
    uint16_t    m_bound_port = 0;   // what start() actually bound (0 = ephemeral)
    double      m_scan_start = 0.0;
    bool        m_scan_started = false;
    double      m_last_announce = 0.0;
    std::string m_game_name;
    std::string m_game_version;
    uint16_t    m_game_port = 0;
    uint32_t    m_max_players = 32;
    uint32_t    m_current_players = 0;
    uint16_t    m_http_port = 0;
    std::string m_server_map;
    bool        m_has_password = false;
    std::vector<DiscoveredServer> m_discovered;
};

// ---------------------------------------------------------------------------
// Melee limits enforced by the server.
//
// A melee report is client-originated, so each of these is a ceiling on what a
// client may claim. Reach is capped rather than trusted outright; damage is
// capped so a spoofed swing cannot one-shot; the tick gap bounds swing rate.
// ---------------------------------------------------------------------------
constexpr float MELEE_MAX_REACH = 5.0f;   // longest shipped reach is 3.5
constexpr int   MELEE_MAX_DAMAGE = 500;  // above the toughest NPC's health
constexpr uint32_t MELEE_MIN_TICKS = 1;  // 1 server tick between swings (10/s cap)

// NPC_DAMAGE is also client-originated (the shipped client no longer sends it
// for weapons -- MELEE_HIT / server projectiles own those -- but any client may).
// Its damage ceiling is separate from the melee one because the two paths have
// different legit maxima: melee is a single swing, ranged is a projectile that
// may be tuned higher. Both are ceilings on a client claim, not gameplay tuning.
constexpr int   NPC_MAX_DAMAGE = 500;    // above the toughest NPC's health
constexpr float NPC_MAX_RANGE  = 20.0f;  // max weapon range the server accepts

// ---------------------------------------------------------------------------
// Utility
// ---------------------------------------------------------------------------
const char* message_type_string(MessageType type);
bool is_valid_ip(const char* ip);
uint16_t find_free_port();

} // namespace net

#endif // OMEGA_NETWORK_HPP