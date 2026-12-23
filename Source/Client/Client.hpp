#ifndef OMEGA_CLIENT_HPP
#define OMEGA_CLIENT_HPP

#include "../Game/Rpg/RpgWireTypes.hpp"
#include "../Network/Network.hpp"
#include <string>
#include <vector>
#include <functional>
#include <mutex>

// Client-side NPC representation for rendering. `position`/`yaw` hold the
// interpolated render values; `*_target`/`*_prev` plus `snapshot_time` drive
// the lerp between the last two server snapshots (NPC updates ~2.5 Hz).
struct ClientNPC {
    int world_index;
    int npc_index;
    int partition_index;
    net::NetVec3 position{0,0,0};
    net::NetVec3 target{0,0,0};
    net::NetVec3 prev{0,0,0};
    float yaw = 0;
    float yaw_target = 0;
    float yaw_prev = 0;
    double snapshot_time = 0;
    bool has_snapshot = false;
    int state = 0;     // NpcState as int
    int health = 100;
    bool active = true;
    char npc_type[32] = {0}; // pawn def name (e.g. .Walker.), from server
};

// Client-side pickup representation.
//
// This is the CLIENT'S VIEW OF SERVER STATE, not the thing that gets drawn.
// The drawn node is `PickupNode` inside PawnSystem (fed from World.ozone), and
// the two are reconciled by netId — see PawnSystem::ApplyPickupNetState. Keeping
// two lists was the original defect: a collect cleared `active` here, on a list
// nothing renders, so the pickup stayed on the floor and every re-walk asked the
// server for something it had already consumed.
struct ClientPickup {
    int id;
    int world_index;
    net::NetVec3 position{0,0,0};
    int type = 0;
    int value = 0;
    bool active = true;
    char weapon_def_name[64] = {0};
    // Authored World.ozone name, replicated as an optional tail. Empty when the
    // server predates the field or the pickup came from the procedural fallback.
    char typeName[64] = {0};
};

// Server-owned COOP objective (OBJECTIVE_STATE). Mirrored per world.
struct ClientObjective {
    int world_index = -1;
    std::string id;
    int progress = 0;
    int target = 1;
};

// Remote player representation (other players connected)
struct RemotePlayer {
    uint32_t player_id;
    net::NetVec3 position{0,0,0};
    float yaw = 0;
    float pitch = 0;
    float health = 100;
    bool active = false;
    uint32_t color_packed = 0xFFFFFFFF; // RGBA
    std::string characterId;            // roster id from PLAYER_PROFILE ("" = default)
    int gear[8] = {};                   // worn gear ids by equipment slot (GEAR_STATE)
    int ammo = 0;           // current ammo in the remote player's selected weapon
    int magazine = 0;       // its magazine size
    uint8_t stance = 0;     // net::PlayerStance (crouch/sprint) for rendering
};

// Projectile from weapon fire for rendering
struct ClientProjectile {
    net::NetVec3 origin{0,0,0};
    net::NetVec3 direction{0,0,0};
    float spawn_time = 0;
    int weapon_type = 1;
    uint32_t owner_id = 0;
    uint32_t color_packed = 0xFFFFFFFF; // RGBA
    // Tail (present only from a tail-capable server): what the shot actually is,
    // so a remote bolt can be drawn at the right speed/size/colour. Defaults keep
    // the old tracer behaviour for a legacy server.
    float speed = 20.0f;
    float lifetime = 2.0f;
    bool  spell = false;
    int   element = 0;
};

// Game client networking module.
// Connects to AngelServ and syncs player position / receives updates.

class OmegaClient {
public:
    OmegaClient() = default;
    ~OmegaClient() {
        // Disconnect first (its handler touches members that are still alive),
        // then drop the callbacks. net::NetworkClient::~NetworkClient calls
        // disconnect() unconditionally, so without this it fires
        // on_disconnected() while THIS object is already being torn down - and
        // m_msg_mutex, m_pickups, m_scores and friends are all declared after
        // m_client, i.e. destroyed BEFORE it. Locking a destroyed mutex is
        // undefined; glibc happens to tolerate it, and MSYS2's std::mutex
        // reports it as std::system_error("Invalid argument") at process exit.
        disconnect();
        m_client.set_callbacks(net::ClientCallbacks{});
    }
    OmegaClient(const OmegaClient&) = delete;
    OmegaClient& operator=(const OmegaClient&) = delete;

    // Connect to a server. Returns true on success.
    bool connect(const char* ip, uint16_t port);

    // Disconnect from server
    void disconnect();

    // Call every frame: sends player position, processes incoming messages.
    // `stance` is a net::PlayerStance value replicated to other clients.
    // `mana`/`psychic_energy` are the LOCAL player's pools. The server spends them
    // for server-authoritative spells, so they travel with the position update
    // (clamped server-side to its own max). Kept as parameters rather than read
    // from the entity manager here: that header pulls raylib, and this TU already
    // has winsock/windows.h in front of it.
    void update(float cam_x, float cam_y, float cam_z,
                float cam_yaw, float cam_pitch, uint8_t stance = 0,
                float mana = 0.0f, float psychic_energy = 0.0f);

    // Send a chat message
    void send_chat(const char* text);

    // Send pickup collect request
    void send_pickup_collect(int pickup_id, int world_index, const char* weapon_def_name = nullptr);

    // Send NPC damage
    void send_npc_damage(int world_index, int npc_index, int partition_index, int damage);

    // Report a resolved melee hit. The server re-validates reach against the
    // NPC's own position and applies the damage, so melee is server-authoritative
    // in MP rather than a local-only ApplyPawnDamage that is skipped for
    // networkControlled pawns.
    void send_melee_hit(int world_index, int npc_index, int partition_index,
                        int damage, float reach, float stamina_cost,
                        float ox, float oy, float oz,
                        float dx, float dy, float dz);

    // Send weapon fire action. The tail (`def` + projectile stats) is what makes
    // the shot reproducible on the server; pass an empty def to keep the legacy
    // packet shape (older peers/servers still work).
    void send_gear(const int (&ids)[8], int vial_tier);
    // Ask the server to do something with an NPC; the answer arrives in
    // set_on_rpg, possibly in several parts.
    void send_rpg(const oz::rpg::WireRequest& request);
    void set_on_rpg(std::function<void(const oz::rpg::WireReply&)> cb) { m_on_rpg = std::move(cb); }
    void send_weapon_fire(float ox, float oy, float oz,
                          float dx, float dy, float dz,
                          int weapon_type, int power = 10,
                          const char* def = nullptr,
                          int kind = 0, int element = 0, int count = 1,
                          float speed = 0.0f, float lifetime = 0.0f, float spread = 0.0f);

    // Report a combat impact the local client saw (a round hitting a wall, which
    // only the shooter can detect - the server has no geometry). The server
    // relays it to nearby players so they see the same sparks.
    void send_combat_fx(int kind, int element,
                        float x, float y, float z,
                        float nx, float ny, float nz);

    // Tell the server about a one-shot sound the LOCAL player made, so the other
    // players can hear it placed in 3D. `kind` is a net::PlayerSoundKind;
    // `def` is a def NAME (weapon def for fire, nullptr/"" for a footstep) and
    // never an asset path - see net::PlayerSoundData.
    void send_player_sound(uint8_t kind, float x, float y, float z,
                           const char* def = nullptr);

    // Send weapon ammo update (fire/reload/sync)
    void send_weapon_ammo(int slot, int ammo, int magazine, int action);

    // Status
    bool is_connected() const { return m_client.is_connected(); }
    // True while the handshake is in flight. Distinct from is_connected(): a
    // connecting client is not yet connected, and treating that as "offline"
    // would tear down a session that is still authenticating.
    bool is_connecting() const { return m_client.is_connecting(); }
    int get_ping_ms() const { return m_client.get_ping_ms(); }
    // Ping cadence, seconds between PING samples. The Advanced Options dialog
    // drives this from [AngelTech.Network] ping_interval.
    void set_ping_interval(double seconds) { m_client.set_ping_interval(seconds); }
    const std::string& get_server_ip() const { return m_client.get_server_ip(); }

    // Identity the server accepted for us (protocol v2). Valid only after the
    // server has replied; differs from the local profile whenever the server
    // sanitised or de-duplicated the display name.
    const net::ServerProfile& server_profile() const;
    bool has_server_profile() const;

    // Incoming scene data — call from game loop to apply dynamic WDL
    std::string consume_pending_scene_data();

    // Incoming chat messages
    std::string consume_pending_chat_message();

    // Access received NPC / pickup state.
    // These return snapshots by value: the vectors are mutated by the network
    // thread under m_msg_mutex, and handing out a reference let the game thread
    // iterate while push_back reallocated (iterator-invalidation data race).
    std::vector<ClientNPC> npcs() const { std::lock_guard<std::mutex> l(m_msg_mutex); return m_npcs; }
    std::vector<ClientPickup> pickups() const { std::lock_guard<std::mutex> l(m_msg_mutex); return m_pickups; }

    // COOP objectives for a world (copy under the lock).
    std::vector<ClientObjective> objectives(int world_index) const {
        std::lock_guard<std::mutex> l(m_msg_mutex);
        std::vector<ClientObjective> out;
        for (const auto& o : m_objectives)
            if (o.world_index == world_index) out.push_back(o);
        return out;
    }
    // Snapshots BY VALUE, like npcs()/pickups() above. Returning a reference let
    // the game thread iterate while the receive path push_back'd into the same
    // vector, so a PLAYER_UPDATE arriving mid-frame could reallocate it and the
    // draw pass then read freed memory. Small N - a copy per frame is cheap.
    std::vector<RemotePlayer> remote_players() const {
        std::lock_guard<std::mutex> l(m_msg_mutex);
        return m_remote_players;
    }
    std::vector<ClientProjectile> projectiles() const {
        std::lock_guard<std::mutex> l(m_msg_mutex);
        return m_projectiles;
    }
    // The clock ClientProjectile::spawn_time is stamped with (steady_clock
    // seconds). The renderer needs the SAME clock to age a tracer, and
    // GetTime() is raylib's own frame clock, not this one.
    double now() const;
    int get_xp() const { return m_xp; }
    int get_level() const { return m_level; }
    int get_xp_to_next() const { return m_xp_to_next; }

    // Score state (from SCORE_STATE packets)
    //
    // BY VALUE, like remote_players()/npcs() above: the receive thread writes
    // these under m_msg_mutex, so handing out a reference let the HUD iterate a
    // map a concurrent SCORE_STATE could rehash. A copy per frame is nothing at
    // 8 players, and the HUD needs a stable snapshot anyway so the rows cannot
    // shuffle between frames.
    std::unordered_map<uint32_t, net::ScoreStateData> scores() const {
        std::lock_guard<std::mutex> l(m_msg_mutex);
        return m_scores;
    }
    // Scoreboard totals (name/kills/deaths) from SCORE_STATE's optional tail.
    // Empty when the server predates it, in which case the scoreboard shows
    // "P<id> <score>" exactly as before.
    std::unordered_map<uint32_t, net::ScoreStateTotals> score_totals() const {
        std::lock_guard<std::mutex> l(m_msg_mutex);
        return m_scoreTotals;
    }
    bool match_over() const {
        std::lock_guard<std::mutex> l(m_msg_mutex);
        return m_matchOver;
    }
    double match_over_at() const {
        std::lock_guard<std::mutex> l(m_msg_mutex);
        return m_matchOverAt;
    }
    int winning_team() const {
        std::lock_guard<std::mutex> l(m_msg_mutex);
        for (const auto& [pid, ss] : m_scores) {
            if (ss.matchOver) return ss.winningTeam;
        }
        return -1;
    }
    // Free-for-all winner from SCORE_STATE's match tail; UINT32_MAX for a draw,
    // a team mode, or a server that predates the tail.
    uint32_t winning_player() const {
        std::lock_guard<std::mutex> l(m_msg_mutex);
        return m_matchWinner;
    }
    // Seconds until the next match (0 = none coming). The server reports whole
    // seconds at 1 Hz; this counts down locally between reports so the HUD
    // timer ticks smoothly.
    float intermission_left() const;   // Client.cpp (uses its clock)

    // Callbacks for game integration
    void set_on_scene_received(std::function<void(const std::string&)> cb) {
        m_on_scene_received = std::move(cb);
    }
    void set_on_chat_received(std::function<void(const std::string&)> cb) {
        m_on_chat_received = std::move(cb);
    }
    void set_on_item_collected(std::function<void(int item_id, int quantity)> cb) {
        m_on_item_collected = std::move(cb);
    }
    void set_on_weapon_collected(std::function<void(const char* weapon_def_name)> cb) {
        m_on_weapon_collected = std::move(cb);
    }
    void set_on_player_hurt(std::function<void(int damage, float remaining_health)> cb) {
        m_on_player_hurt = std::move(cb);
    }

    // Authoritative health/death for THIS player (PLAYER_STATE). `teleport` is
    // true only on a server respawn, where (x,y,z) is the position the server
    // already moved us to. Called under m_msg_mutex like the other callbacks -
    // do not call back into the client.
    void set_on_player_state(std::function<void(int health, int max_health, int damage,
                                                bool dead, float respawn_seconds,
                                                bool teleport,
                                                float x, float y, float z)> cb) {
        m_on_player_state = std::move(cb);
    }

    // A projectile hit a player (PLAYER_HIT). Sent to the attacker and to clients
    // near the impact, so both draw the same blood/impact the NPC path draws.
    // Called OUTSIDE the message lock (the handler gathers the fields first).
    void set_on_player_hit(std::function<void(uint32_t victim, uint32_t attacker,
                                              float x, float y, float z,
                                              float dx, float dy, float dz,
                                              int damage)> cb) {
        m_on_player_hit = std::move(cb);
    }

    // A combat impact another player saw or the server resolved (COMBAT_FX):
    // sparks on geometry, blood on an NPC, or a spell burst. Purely presentational
    // - the receiver spawns it through CombatFX and nothing is simulated.
    void set_on_combat_fx(std::function<void(uint32_t kind, uint32_t element,
                                             float x, float y, float z,
                                             float nx, float ny, float nz)> cb) {
        m_on_combat_fx = std::move(cb);
    }

    // Another player made a sound (PLAYER_SOUND): a gunshot or a footstep, with
    // the position it came from. `def` is a def name ("" = the Player def) that
    // the receiver resolves against its own content; `kind` is a
    // net::PlayerSoundKind. Called on the game thread like the other callbacks.
    void set_on_player_sound(std::function<void(uint8_t kind, float x, float y, float z,
                                                const char* def)> cb) {
        m_on_player_sound = std::move(cb);
    }

    // The id the server assigned us (from PROFILE_STATE). Needed to attribute
    // directed messages; `has_player_id()` distinguishes "not told yet" from the
    // real id 0. -1 is never returned: read has_player_id() first.
    bool has_player_id() const;
    uint32_t player_id() const;

    // Last authoritative state the server sent for this player. Valid once
    // has_player_state() is true; a HUD can read it without waiting for the next
    // packet. Snapshot under the lock like the other accessors.
    bool has_player_state() const {
        std::lock_guard<std::mutex> l(m_msg_mutex);
        return m_hasPlayerState;
    }
    net::PlayerStateData player_state() const {
        std::lock_guard<std::mutex> l(m_msg_mutex);
        return m_playerState;
    }

    // Fired whenever the server's pickup view changed (a respawn, a collect, a
    // re-sync snapshot). The argument is a SNAPSHOT taken under m_msg_mutex and
    // released before the callback runs — calling a consumer that touched the
    // client again from inside the lock would deadlock. Consumers reconcile their
    // drawn nodes from this; see PawnSystem::ApplyPickupNetState.
    void set_on_pickups_changed(std::function<void(const std::vector<ClientPickup>&)> cb) {
        m_on_pickups_changed = std::move(cb);
    }

    // Fired when the server assigns this client to a world (on join, and as the
    // answer to request_world). `accepted` is false when the server refused the
    // request — the world index is still where we actually are, so a consumer that
    // wants to reconcile reads the index and only uses `accepted` for feedback.
    //
    // Called with m_msg_mutex HELD, unlike set_on_pickups_changed which snapshots
    // and releases first. Do not call back into the client from here.
    void set_on_world_changed(std::function<void(int world_index, bool accepted)> cb) {
        m_on_world_changed = std::move(cb);
    }

    // Worlds the server has actually issued pickups for. Preferred over parsing
    // the world list out of the SCENE_UPDATE JSON: this is stated by the server
    // in the same packet that carries the pickups, so it cannot disagree with
    // them. Empty means "no pickups known yet".
    bool has_pickup_world(int world_index) const;

    // Ask the server to re-send this player's pickup list for their own world.
    // Cheap; the server answers with a full PICKUP_RESPAWN snapshot.
    void request_pickup_resync();

    // Ask the server to move this client into `world_index` (an index into the
    // world's list, as learned from SCENE_UPDATE). The request is ADVISORY: the
    // server bounds-checks it against its own loaded worlds and answers with
    // WORLD_CHANGE either way. Never assume this took — read server_world_index().
    void request_world(int world_index);

    // The world the SERVER last told us we are in. Distinct from the client's own
    // view (which drives what it renders): the server's word is the one that gates
    // pickup collection and melee validation, so a client that switches worlds
    // locally without asking the server will have its collects rejected.
    int server_world_index() const;
    // Whether the most recent WORLD_CHANGE granted the request.
    bool world_change_accepted() const;
    // The authoritative spawn carried by the last WORLD_CHANGE (optional tail).
    bool has_world_spawn() const;
    net::NetVec3 world_spawn() const;

    // The mission the server's current world implements ("" = none, or a server
    // predating the field). Snapshot under the lock like the other accessors.
    // Not bound into GameManager: a co-op session must not write Campaign.sav
    // over a single-player campaign.
    std::string server_mission() const;

    // Worlds the server has issued pickups for (world indices only).
    std::vector<int> pickup_worlds() const;

private:
    net::NetworkClient m_client;
    std::string m_pending_scene;
    std::string m_chat_msg;
    // mutable so const accessors can take the lock (see npcs()/pickups()).
    mutable std::mutex m_msg_mutex;

    std::vector<ClientNPC> m_npcs;
    std::vector<ClientPickup> m_pickups;
    std::vector<ClientObjective> m_objectives;
    std::vector<RemotePlayer> m_remote_players;
    std::vector<ClientProjectile> m_projectiles;
    // Last PLAYER_STATE, guarded by m_msg_mutex.
    net::PlayerStateData m_playerState{};
    bool m_hasPlayerState = false;
    int m_xp = 0;
    int m_level = 1;
    int m_xp_to_next = 100;

    // Score state from SCORE_STATE packets (server-owned). Keyed by player_id.
    // The totals (name/kills/deaths) come from the optional tail; a server that
    // does not send them leaves an empty name and zero counters, which the
    // scoreboard renders as the old "P<id> <score>" row.
    std::unordered_map<uint32_t, net::ScoreStateData> m_scores;
    std::unordered_map<uint32_t, net::ScoreStateTotals> m_scoreTotals;
    bool m_matchOver = false;
    double m_matchOverAt = 0.0;
    uint32_t m_matchWinner = UINT32_MAX;
    float m_intermissionSecs = 0.0f;
    double m_intermissionAt = 0.0;

    std::function<void(const std::string&)> m_on_scene_received;
    std::function<void(const oz::rpg::WireReply&)> m_on_rpg;
    std::function<void(const std::string&)> m_on_chat_received;
    std::function<void(int item_id, int quantity)> m_on_item_collected;
    std::function<void(const char* weapon_def_name)> m_on_weapon_collected;
    std::function<void(int damage, float remaining_health)> m_on_player_hurt;
    std::function<void(uint8_t kind, float x, float y, float z, const char* def)> m_on_player_sound;
    std::function<void(uint32_t victim, uint32_t attacker, float x, float y, float z,
                       float dx, float dy, float dz, int damage)> m_on_player_hit;
    std::function<void(uint32_t kind, uint32_t element, float x, float y, float z,
                       float nx, float ny, float nz)> m_on_combat_fx;
    std::function<void(int health, int max_health, int damage,
                       bool dead, float respawn_seconds, bool teleport,
                       float x, float y, float z)> m_on_player_state;
    std::function<void(const std::vector<ClientPickup>&)> m_on_pickups_changed;
    std::function<void(int world_index, bool accepted)> m_on_world_changed;

    // The server's authoritative world assignment for this client, from
    // WORLD_CHANGE. -1 means "the server has not said yet", which is different from
    // 0 and must not be treated as world 0 — that conflation is what made the pickup
    // path silently filter everything out.
    int m_serverWorldIndex = -1;
    bool m_worldChangeAccepted = false;
    double m_lastWorldChangeAt = 0.0;
    net::NetVec3 m_worldSpawn{0, 0, 0};
    bool m_hasWorldSpawn = false;
    // Mission this world implements, from the optional WORLD_CHANGE tail.
    std::string m_serverMission;
    // Pickup collects we have requested but not yet seen acknowledged, keyed by
    // (pickup_id, world_index). A set rather than a single slot: overwriting one
    // entry with another used to drop the earlier grant on the floor even though
    // the server had already applied the effect.
    std::vector<std::pair<int, int>> m_pending_collects;

    void handle_message(const net::NetworkMessage& msg);
    void on_connected();
    void on_disconnected();
};

#endif // OMEGA_CLIENT_HPP