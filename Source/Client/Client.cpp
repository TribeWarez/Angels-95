#include "Client.hpp"
#include "../Log.hpp"
#include "../Pawn/PickupItems.hpp"
#include "../PlayerProfile.hpp"
#include <cstring>
#include <cstdio>
#include <mutex>
#include <cstdlib>
#include <cmath>
#include <chrono>
#include <algorithm>

static double now_seconds() {
    using namespace std::chrono;
    return duration_cast<duration<double>>(steady_clock::now().time_since_epoch()).count();
}

float OmegaClient::intermission_left() const {
    std::lock_guard<std::mutex> l(m_msg_mutex);
    if (!m_matchOver || m_intermissionSecs <= 0.0f) return 0.0f;
    const float left = m_intermissionSecs - (float)(now_seconds() - m_intermissionAt);
    return left > 0.0f ? left : 0.0f;
}

static uint32_t id_to_color_packed(uint32_t id) {
    // Deterministic and well spread. This used to be `id * 1234567` with the
    // channels shifted out of range: `(c >> 16) & 0xFF0000` keeps bits 32..39 of
    // a 32-bit c, i.e. always 0, so EVERY player colour had a dead blue channel
    // - and player 0 (whose c is 0) was pure black, which made the first player's
    // facing indicator invisible on the dark hall floor.
    // The bytes are AABBGGRR, matching unpack_color in Main.cpp.
    const float hue = fmodf((float)id * 0.61803398875f, 1.0f);   // golden-ratio step
    const float s = 0.68f, v = 1.0f;
    const float h6 = hue * 6.0f;
    const int   i  = (int)h6 % 6;
    const float f  = h6 - floorf(h6);
    const float p  = v * (1 - s), q = v * (1 - s * f), t = v * (1 - s * (1 - f));
    float r = v, g = p, b = p;
    switch (i) {
        case 0: r = v; g = t; b = p; break;
        case 1: r = q; g = v; b = p; break;
        case 2: r = p; g = v; b = t; break;
        case 3: r = p; g = q; b = v; break;
        case 4: r = t; g = p; b = v; break;
        default: r = v; g = p; b = q; break;
    }
    auto u8 = [](float x) { return (uint32_t)(x * 255.0f + 0.5f) & 0xFFu; };
    return 0xFF000000u | (u8(b) << 16) | (u8(g) << 8) | u8(r);
}

// Cosmetic palette matching TEAM_COLORS in Menu/TitleMenu.hpp. Kept local so
// the client networking TU does not depend on the menu; index 0 falls back to
// the deterministic id colour.
static uint32_t profile_color_packed(uint8_t index) {
    static const uint32_t colors[8] = {
        0xFF645A5Au, // unassigned grey (RGBA byte order: AABBGGRR)
        0xFF2828C8u, 0xFFDC6428u, 0xFF3CB428u,
        0xFF1EAAC8u, 0xFFC8B43Cu, 0xFFC832A0u, 0xFF1E82DCu,
    };
    if (index == 0 || index >= 8) return 0;
    return colors[index];
}

bool OmegaClient::connect(const char* ip, uint16_t port) {
    // Present the active player profile to the server (protocol v2). Read here
    // rather than from the caller so the profile always reflects whatever the
    // title menu last committed.
    {
        const PlayerProfile& p = PlayerProfileManager::Instance().Active();
        m_client.set_profile(p.displayName, p.modelPath, p.voiceSet, p.team);
    }

    net::ClientCallbacks cbs;
    cbs.on_connected = [this]() { this->on_connected(); };
    cbs.on_disconnected = [this]() { this->on_disconnected(); };
    cbs.on_message_received = [this](const net::NetworkMessage& msg) {
        this->handle_message(msg);
    };
    m_client.set_callbacks(std::move(cbs));

    bool ok = m_client.connect(ip, port);
    if (!ok) {
        OZ_ERROR("OmegaClient: failed to connect to %s:%u", ip, port);
    }
    return ok;
}

void OmegaClient::disconnect() {
    // The accepted profile belongs to the session that just ended.
    m_client.clear_server_profile();
    m_client.disconnect();
}

// The identity the server actually assigned. Differs from the local profile
// whenever the server sanitised or de-duplicated the name.
const net::ServerProfile& OmegaClient::server_profile() const {
    return m_client.server_profile();
}
bool OmegaClient::has_server_profile() const {
    return m_client.has_server_profile();
}

bool OmegaClient::has_player_id() const { return m_client.has_profile_player_id(); }
uint32_t OmegaClient::player_id() const { return m_client.profile_player_id(); }

double OmegaClient::now() const { return now_seconds(); }

void OmegaClient::update(float cam_x, float cam_y, float cam_z,
                         float cam_yaw, float cam_pitch, uint8_t stance,
                         float mana, float psychic_energy) {
    m_client.update();

    if (!m_client.is_connected()) return;

    // Send player position update (with full state data for server sync)
    net::PlayerUpdateData pud;
    pud.player_id = 0;
    pud.position = {cam_x, cam_y, cam_z};
    pud.yaw = cam_yaw;
    pud.pitch = cam_pitch;
    pud.health = 100.0f;
    // The server owns health, but it SPENDS mana/PE for server-authoritative
    // spells, so it needs a value to spend from. Clamped server-side to its own
    // max, so this cannot be inflated past the bar. (It used to send a hardcoded
    // 0, which is why the server's pools never matched the HUD.)
    pud.mana = mana;
    pud.psychic_energy = psychic_energy;
    pud.level = m_level;
    pud.xp = m_xp;
    memset(pud.inventory, 0, sizeof(pud.inventory));
    pud.stance = stance;

    net::NetworkMessage msg;
    msg.magic = net::MAGIC;
    msg.type = static_cast<uint32_t>(net::MessageType::PLAYER_UPDATE);
    msg.size = sizeof(pud);
    msg.sequence = 0;
    msg.timestamp = static_cast<uint32_t>(time(nullptr));
    std::memcpy(msg.payload, &pud, sizeof(pud));

    m_client.send_message(msg);

    // Interpolate NPC render transforms between server snapshots (2.5 Hz).
    static constexpr double kNpcInterpInterval = 0.4; // 1 / 2.5 Hz
    double now = now_seconds();
    for (auto& n : m_npcs) {
        if (!n.has_snapshot || !n.active) continue;
        double t = (now - n.snapshot_time) / kNpcInterpInterval;
        if (t < 0.0) t = 0.0;
        else if (t > 1.0) t = 1.0;
        float f = static_cast<float>(t);
        n.position.x = n.prev.x + (n.target.x - n.prev.x) * f;
        n.position.y = n.prev.y + (n.target.y - n.prev.y) * f;
        n.position.z = n.prev.z + (n.target.z - n.prev.z) * f;
        float dyaw = n.yaw_target - n.yaw_prev;
        while (dyaw > 3.14159265f) dyaw -= 2.0f * 3.14159265f;
        while (dyaw < -3.14159265f) dyaw += 2.0f * 3.14159265f;
        n.yaw = n.yaw_prev + dyaw * f;
    }
}

void OmegaClient::send_chat(const char* text) {
    if (!m_client.is_connected()) return;

    net::ChatData cd;
    std::strncpy(cd.text, text, sizeof(cd.text) - 1);
    cd.text[sizeof(cd.text) - 1] = '\0';

    net::NetworkMessage msg;
    msg.magic = net::MAGIC;
    msg.type = static_cast<uint32_t>(net::MessageType::CHAT);
    msg.size = static_cast<uint32_t>(std::strlen(cd.text) + 1);
    msg.sequence = 0;
    msg.timestamp = static_cast<uint32_t>(time(nullptr));
    std::memcpy(msg.payload, cd.text, msg.size);

    m_client.send_message(msg);
}

void OmegaClient::send_pickup_collect(int pickup_id, int world_index, const char* weapon_def_name) {
    if (!m_client.is_connected()) return;

    net::PickupCollectData pcd;
    pcd.player_id = 0; // server knows player id
    pcd.pickup_id = pickup_id;
    pcd.world_index = world_index;
    memset(pcd.weapon_def_name, 0, sizeof(pcd.weapon_def_name));
    if (weapon_def_name) {
        strncpy(pcd.weapon_def_name, weapon_def_name, sizeof(pcd.weapon_def_name) - 1);
    }
    {
        const std::lock_guard<std::mutex> lock(m_msg_mutex);
        // Track this request so the PICKUP_COLLECTED reply is applied. Bounded
        // so a server that never replies cannot grow this without limit.
        if (m_pending_collects.size() >= 32) m_pending_collects.erase(m_pending_collects.begin());
        m_pending_collects.emplace_back(pickup_id, world_index);
    }

    net::NetworkMessage msg;
    msg.magic = net::MAGIC;
    msg.type = static_cast<uint32_t>(net::MessageType::PICKUP_COLLECT);
    msg.size = sizeof(pcd);
    msg.sequence = 0;
    msg.timestamp = static_cast<uint32_t>(time(nullptr));
    std::memcpy(msg.payload, &pcd, sizeof(pcd));

    m_client.send_message(msg);
}

void OmegaClient::send_weapon_fire(float ox, float oy, float oz,
                                   float dx, float dy, float dz,
                                   int weapon_type, int power,
                                   const char* def, int kind, int element, int count,
                                   float speed, float lifetime, float spread) {
    if (!m_client.is_connected()) return;

    net::WeaponFireData wfd{};
    wfd.player_id = 0;
    wfd.origin_x = ox; wfd.origin_y = oy; wfd.origin_z = oz;
    wfd.dir_x = dx; wfd.dir_y = dy; wfd.dir_z = dz;
    wfd.weapon_type = weapon_type;
    wfd.power = power;
    // Tail: an empty def keeps the legacy size so a pre-tail server reads only
    // the fields it knows.
    if (def && def[0]) {
        std::snprintf(wfd.def, sizeof(wfd.def), "%s", def);
        wfd.kind = (uint8_t)(kind != 0 ? 1 : 0);
        wfd.element = (uint8_t)element;
        wfd.count = (uint8_t)(count <= 0 ? 1 : (count > 32 ? 32 : count));
        wfd.speed = speed;
        wfd.lifetime = lifetime;
        wfd.spread = spread;
    }

    net::NetworkMessage msg;
    msg.magic = net::MAGIC;
    msg.type = static_cast<uint32_t>(net::MessageType::PLAYER_ACTION);
    msg.size = wfd.def[0] ? sizeof(wfd) : net::kWeaponFireSizeBase;
    msg.sequence = 0;
    msg.timestamp = static_cast<uint32_t>(time(nullptr));
    std::memcpy(msg.payload, &wfd, sizeof(wfd));

    m_client.send_message(msg);
}

void OmegaClient::send_combat_fx(int kind, int element,
                                 float x, float y, float z,
                                 float nx, float ny, float nz) {
    if (!m_client.is_connected()) return;
    net::CombatFxData fx{};
    fx.kind = (uint32_t)kind;
    fx.element = (uint32_t)element;
    fx.x = x; fx.y = y; fx.z = z;
    fx.dir_x = nx; fx.dir_y = ny; fx.dir_z = nz;

    net::NetworkMessage msg{};
    msg.magic = net::MAGIC;
    msg.type = static_cast<uint32_t>(net::MessageType::COMBAT_FX);
    msg.size = sizeof(fx);
    msg.sequence = 0;
    msg.timestamp = static_cast<uint32_t>(time(nullptr));
    std::memcpy(msg.payload, &fx, sizeof(fx));
    m_client.send_message(msg);
}

void OmegaClient::send_player_sound(uint8_t kind, float x, float y, float z,
                                    const char* def) {
    if (!m_client.is_connected()) return;
    if (kind >= net::kPlayerSoundKindCount) return;

    net::PlayerSoundData psd{};
    psd.player_id = 0;                 // the server stamps the real id
    psd.kind = kind;
    psd.x = x; psd.y = y; psd.z = z;
    if (def && def[0]) {
        // A def NAME, never a path: bounded and truncated rather than rejected,
        // because an over-long def is a content bug, not a reason to go silent.
        std::strncpy(psd.def, def, sizeof(psd.def) - 1);
    }

    net::NetworkMessage msg{};
    msg.magic = net::MAGIC;
    msg.type = static_cast<uint32_t>(net::MessageType::PLAYER_SOUND);
    msg.size = sizeof(psd);
    msg.sequence = 0;
    msg.timestamp = static_cast<uint32_t>(time(nullptr));
    std::memcpy(msg.payload, &psd, sizeof(psd));

    m_client.send_message(msg);
}

void OmegaClient::send_melee_hit(int world_index, int npc_index, int partition_index,
                                 int damage, float reach, float stamina_cost,
                                 float ox, float oy, float oz,
                                 float dx, float dy, float dz) {
    if (!m_client.is_connected()) return;
    net::MeleeHitData mhd;
    mhd.player_id = 0;  // server stamps the real sender
    mhd.world_index = world_index;
    mhd.npc_index = npc_index;
    mhd.partition_index = partition_index;
    mhd.damage = damage;
    mhd.reach = reach;
    mhd.stamina_cost = stamina_cost;
    mhd.origin_x = ox; mhd.origin_y = oy; mhd.origin_z = oz;
    mhd.dir_x = dx;    mhd.dir_y = dy;    mhd.dir_z = dz;
    net::NetworkMessage msg;
    msg.magic = net::MAGIC;
    msg.type = static_cast<uint32_t>(net::MessageType::MELEE_HIT);
    msg.size = sizeof(mhd);
    msg.sequence = 0;
    msg.timestamp = static_cast<uint32_t>(time(nullptr));
    std::memcpy(msg.payload, &mhd, sizeof(mhd));
    m_client.send_message(msg);
}

void OmegaClient::send_npc_damage(int world_index, int npc_index, int partition_index, int damage) {
    if (!m_client.is_connected()) return;
    net::NpcDamageData ndd;
    ndd.player_id = 0;
    ndd.world_index = world_index;
    ndd.npc_index = npc_index;
    ndd.partition_index = partition_index;
    ndd.damage = damage;
    net::NetworkMessage msg;
    msg.magic = net::MAGIC;
    msg.type = static_cast<uint32_t>(net::MessageType::NPC_DAMAGE);
    msg.size = sizeof(ndd);
    msg.sequence = 0;
    msg.timestamp = static_cast<uint32_t>(time(nullptr));
    std::memcpy(msg.payload, &ndd, sizeof(ndd));
    m_client.send_message(msg);
}

void OmegaClient::send_weapon_ammo(int slot, int ammo, int magazine, int action) {
    if (!m_client.is_connected()) return;

    net::WeaponAmmoData wad;
    wad.player_id = 0;
    wad.slot = slot;
    wad.ammo = ammo;
    wad.magazine = magazine;
    wad.action = action; // 0=fire, 1=reload, 2=sync

    net::NetworkMessage msg;
    msg.magic = net::MAGIC;
    msg.type = static_cast<uint32_t>(net::MessageType::WEAPON_AMMO);
    msg.size = sizeof(wad);
    msg.sequence = 0;
    msg.timestamp = static_cast<uint32_t>(time(nullptr));
    std::memcpy(msg.payload, &wad, sizeof(wad));

    m_client.send_message(msg);
}

void OmegaClient::handle_message(const net::NetworkMessage& msg) {
    auto type = static_cast<net::MessageType>(msg.type);
    // Set by the pickup handlers, acted on AFTER the switch. Each case scopes
    // its own lock_guard, so by the time we get here the mutex is free and the
    // callback can safely call back into the client (it takes the lock again to
    // build its snapshot).
    bool pickups_changed = false;

    switch (type) {
        case net::MessageType::CHAT: {
            if (msg.size == 0) break;
            const std::lock_guard<std::mutex> lock(m_msg_mutex);
            // Bound the read to the declared size and clamp to the chat buffer;
            // stop at the first NUL so an unterminated payload can't over-read.
            const char* p = reinterpret_cast<const char*>(msg.payload);
            size_t n = std::min<size_t>(msg.size, sizeof(net::ChatData) - 1);
            size_t len = 0;
            while (len < n && p[len] != '\0') ++len;
            m_chat_msg.assign(p, len);
            if (m_on_chat_received) m_on_chat_received(m_chat_msg);
            break;
        }
        case net::MessageType::SCENE_UPDATE: {
            if (msg.size == 0) break;
            const std::lock_guard<std::mutex> lock(m_msg_mutex);
            // msg.size is attacker-controlled; never read past the payload buf.
            size_t n = std::min<size_t>(msg.size, net::MAX_MESSAGE_SIZE);
            m_pending_scene.assign(reinterpret_cast<const char*>(msg.payload), n);
            OZ_INFO("Client: SCENE_UPDATE received (%zu bytes)", n);
            if (m_on_scene_received) m_on_scene_received(m_pending_scene);
            break;
        }
        case net::MessageType::NPC_STATE_UPDATE: {
            if (msg.size < sizeof(net::NpcStateUpdateData)) return;
            const std::lock_guard<std::mutex> lock(m_msg_mutex);
            net::NpcStateUpdateData nsud;
            memcpy(&nsud, msg.payload, sizeof(nsud));
            double snaptime = now_seconds();
            bool found = false;
            for (auto& n : m_npcs) {
                if (n.npc_index == nsud.npc_index &&
                    n.world_index == nsud.world_index &&
                    n.partition_index == nsud.partition_index) {
                    n.prev = n.position;      // last interpolated point -> continuity
                    n.yaw_prev = n.yaw;
                    n.target = nsud.position;
                    n.yaw_target = nsud.yaw;
                    n.snapshot_time = snaptime;
                    n.has_snapshot = true;
                    n.state = nsud.state;
                    n.health = nsud.health;
                    n.active = nsud.active;
                    if (nsud.npc_type[0]) strncpy(n.npc_type, nsud.npc_type, sizeof(n.npc_type) - 1);
                    n.npc_type[sizeof(n.npc_type) - 1] = '\0';
                    found = true;
                    break;
                }
            }
            if (!found) {
                ClientNPC cn;
                cn.world_index = nsud.world_index;
                cn.npc_index = nsud.npc_index;
                cn.partition_index = nsud.partition_index;
                cn.prev = nsud.position;
                cn.target = nsud.position;
                cn.position = nsud.position;
                cn.yaw = nsud.yaw;
                cn.yaw_prev = nsud.yaw;
                cn.yaw_target = nsud.yaw;
                cn.snapshot_time = snaptime;
                cn.has_snapshot = true;
                cn.state = nsud.state;
                cn.health = nsud.health;
                cn.active = nsud.active;
                strncpy(cn.npc_type, nsud.npc_type, sizeof(cn.npc_type) - 1);
                cn.npc_type[sizeof(cn.npc_type) - 1] = '\0';
                m_npcs.push_back(cn);
            }
            break;
        }
        case net::MessageType::PLAYER_HIT: {
            if (msg.size < sizeof(net::PlayerHitData)) break;
            net::PlayerHitData phd{};
            memcpy(&phd, msg.payload, sizeof(phd));
            // Fire OUTSIDE the lock: the callback calls CombatFX (no client
            // re-entry today, but the other callbacks here are locked for the
            // same reason and a future accessor would deadlock on this mutex).
            if (m_on_player_hit)
                m_on_player_hit(phd.victim_id, phd.attacker_id,
                                phd.x, phd.y, phd.z,
                                phd.dir_x, phd.dir_y, phd.dir_z,
                                (int)phd.damage);
            break;
        }
        case net::MessageType::PLAYER_SOUND: {
            if (msg.size < sizeof(net::PlayerSoundData)) break;
            net::PlayerSoundData psd{};
            memcpy(&psd, msg.payload, sizeof(psd));
            // The field is not guaranteed NUL-terminated by a foreign sender.
            psd.def[sizeof(psd.def) - 1] = '\0';
            // Outside the lock: the callback resolves a def and plays audio.
            if (m_on_player_sound)
                m_on_player_sound(psd.kind, psd.x, psd.y, psd.z, psd.def);
            break;
        }
        case net::MessageType::COMBAT_FX: {
            if (msg.size < sizeof(net::CombatFxData)) break;
            net::CombatFxData fx{};
            memcpy(&fx, msg.payload, sizeof(fx));
            // Outside the lock: the callback spawns particles through CombatFX.
            if (m_on_combat_fx)
                m_on_combat_fx(fx.kind, fx.element, fx.x, fx.y, fx.z,
                               fx.dir_x, fx.dir_y, fx.dir_z);
            break;
        }
        case net::MessageType::PICKUP_RESPAWN: {
            // Accept the base layout and treat a missing typeName as empty: the
            // tail is optional (see kPickupRespawnSizeBase), so requiring
            // sizeof() here would silently drop every message from a server that
            // predates the field.
            if (msg.size < net::kPickupRespawnSizeBase) return;
            const std::lock_guard<std::mutex> lock(m_msg_mutex);
            net::PickupRespawnData prd;
            memset(&prd, 0, sizeof(prd));
            memcpy(&prd, msg.payload, std::min<size_t>(msg.size, sizeof(prd)));
            // Stop at the first NUL so a truncated/unterminated tail cannot run
            // off the struct (same rule as the CHAT payload read).
            prd.typeName[sizeof(prd.typeName) - 1] = '\0';
            // Optional tail #2. A message that stops before it is from a server
            // that predates the field, and such a server only ever sent ACTIVE
            // pickups — so absent means active, never inactive.
            const bool hasActiveTail = msg.size >= net::kPickupRespawnSizeWithActive;
            const bool isActive = hasActiveTail ? (prd.active != 0) : true;
            bool found = false;
            for (auto& p : m_pickups) {
                if (p.id == prd.pickup_id && p.world_index == prd.world_index) {
                    p.active = isActive;
                    p.position = prd.position;
                    p.type = prd.type;
                    p.value = prd.value;
                    strncpy(p.weapon_def_name, prd.weapon_def_name, sizeof(p.weapon_def_name) - 1);
                    p.weapon_def_name[sizeof(p.weapon_def_name) - 1] = '\0';
                    strncpy(p.typeName, prd.typeName, sizeof(p.typeName) - 1);
                    p.typeName[sizeof(p.typeName) - 1] = '\0';
                    found = true;
                    break;
                }
            }
            if (!found) {
                ClientPickup cp;
                cp.id = prd.pickup_id;
                cp.world_index = prd.world_index;
                cp.position = prd.position;
                cp.type = prd.type;
                cp.value = prd.value;
                cp.active = isActive;
                strncpy(cp.weapon_def_name, prd.weapon_def_name, sizeof(cp.weapon_def_name) - 1);
                cp.weapon_def_name[sizeof(cp.weapon_def_name) - 1] = '\0';
                strncpy(cp.typeName, prd.typeName, sizeof(cp.typeName) - 1);
                cp.typeName[sizeof(cp.typeName) - 1] = '\0';
                m_pickups.push_back(cp);
            }
            pickups_changed = true;
            break;
        }
        case net::MessageType::PICKUP_COLLECTED: {
            if (msg.size < sizeof(net::PickupCollectedData)) return;
            const std::lock_guard<std::mutex> lock(m_msg_mutex);
            net::PickupCollectedData pcd;
            memset(&pcd, 0, sizeof(pcd));
            memcpy(&pcd, msg.payload, std::min<size_t>(msg.size, sizeof(pcd)));
            pcd.weapon_def_name[sizeof(pcd.weapon_def_name) - 1] = '\0';
            for (auto& p : m_pickups) {
                if (p.id == pcd.pickup_id && p.world_index == pcd.world_index) {
                    p.active = false;
                    break;
                }
            }
            // Grant item only if we requested this collect. Pending ids are a
            // set, not a single slot: two rapid collects (E then walk-over) used
            // to overwrite each other and silently drop the first grant even
            // though the server had already applied the effect.
            bool granted = false;
            for (auto it = m_pending_collects.begin(); it != m_pending_collects.end(); ++it) {
                if (it->first == pcd.pickup_id && it->second == pcd.world_index) {
                    granted = true;
                    m_pending_collects.erase(it);
                    break;
                }
            }
            if (pcd.item_id > 0 && granted) {
                if (pcd.item_id == item_id::WEAPON && pcd.weapon_def_name[0] != '\0') {
                    // Weapon pickup - notify with weapon def name
                    if (m_on_weapon_collected) m_on_weapon_collected(pcd.weapon_def_name);
                } else if (m_on_item_collected) {
                    m_on_item_collected(pcd.item_id, pcd.quantity);
                }
            }
            pickups_changed = true;
            break;
        }
        case net::MessageType::XP_UPDATE: {
            if (msg.size < sizeof(net::XpUpdateData)) return;
            const std::lock_guard<std::mutex> lock(m_msg_mutex);
            net::XpUpdateData xud;
            memcpy(&xud, msg.payload, sizeof(xud));
            m_xp = xud.xp;
            m_level = xud.level;
            m_xp_to_next = xud.xp_to_next;
            break;
        }
        case net::MessageType::PLAYER_LEAVE: {
            if (msg.size < sizeof(uint32_t)) return;
            const std::lock_guard<std::mutex> lock(m_msg_mutex);
            uint32_t leave_id;
            memcpy(&leave_id, msg.payload, sizeof(leave_id));
            m_remote_players.erase(
                std::remove_if(m_remote_players.begin(), m_remote_players.end(),
                    [leave_id](const RemotePlayer& rp) { return rp.player_id == leave_id; }),
                m_remote_players.end());
            // Also drop their scoreboard row. Only disconnect cleared it before,
            // so a player who left mid-match stayed on the table (with a frozen
            // score) until the local client dropped the whole session.
            m_scores.erase(leave_id);
            m_scoreTotals.erase(leave_id);
            break;
        }
        case net::MessageType::PLAYER_HURT: {
            if (msg.size < sizeof(net::PlayerHurtData)) return;
            net::PlayerHurtData pud;
            memcpy(&pud, msg.payload, sizeof(pud));
            // This used to be broadcast to EVERY player and applied as "you were
            // hit", so one player's damage overwrote everyone's health and played
            // the hurt/death sound on all of them. The server now addresses it to
            // the victim only, but an older server still broadcasts - so filter on
            // the victim id. Ids are slot indices (0 is real), hence the validity
            // flag rather than a sentinel.
            if (!net::DirectedIsForSelf(m_client.has_profile_player_id(),
                                        m_client.profile_player_id(), pud.player_id))
                break;
            const std::lock_guard<std::mutex> lock(m_msg_mutex);
            if (m_on_player_hurt)
                m_on_player_hurt(pud.damage, pud.remaining_health);
            break;
        }
        case net::MessageType::PLAYER_STATE: {
            // Server-side damage/death/respawn for THIS player. Only sent to the
            // player it names; the id filter is defensive against a future
            // broadcast and costs nothing.
            if (msg.size < sizeof(net::PlayerStateData)) return;
            net::PlayerStateData ps;
            memcpy(&ps, msg.payload, sizeof(ps));
            if (!net::DirectedIsForSelf(m_client.has_profile_player_id(),
                                        m_client.profile_player_id(), ps.player_id))
                break;
            const std::lock_guard<std::mutex> lock(m_msg_mutex);
            m_playerState = ps;
            m_hasPlayerState = true;
            if (m_on_player_state)
                m_on_player_state(ps.health, ps.max_health, ps.damage, ps.dead != 0,
                                  ps.respawn_seconds, ps.teleport != 0,
                                  ps.x, ps.y, ps.z);
            break;
        }
        case net::MessageType::SCORE_STATE: {
            if (msg.size < net::kScoreStateSizeBase) break;
            const std::lock_guard<std::mutex> lock(m_msg_mutex);
            net::ScoreStateData ss{};
            memcpy(&ss, msg.payload, sizeof(ss));
            m_scores[ss.player_id] = ss;
            // Optional scoreboard tail: name/kills/deaths. Absent from an older
            // server (base-only message), which leaves the previous totals alone
            // rather than zeroing a live table.
            if (msg.size >= net::kScoreStateSizeWithTotals) {
                net::ScoreStateTotals totals{};
                memcpy(&totals, msg.payload + sizeof(ss), sizeof(totals));
                totals.name[sizeof(totals.name) - 1] = '\0';
                m_scoreTotals[ss.player_id] = totals;
            }
            // Match / intermission tail (second optional tail).
            if (msg.size >= net::kScoreStateSizeWithMatch) {
                net::ScoreStateMatch match{};
                memcpy(&match, msg.payload + net::kScoreStateSizeWithTotals, sizeof(match));
                m_matchWinner = ss.matchOver ? match.winningPlayer : UINT32_MAX;
                m_intermissionSecs = ss.matchOver ? (float)match.intermissionSeconds : 0.0f;
                m_intermissionAt = now_seconds();
            }
            if (ss.matchOver) {
                // Stamp the TRANSITION only. Every row of every 1 Hz broadcast
                // carries matchOver, and re-stamping on each one restarted the
                // banner's fade-in forever.
                if (!m_matchOver) m_matchOverAt = now_seconds();
                m_matchOver = true;
            } else if (m_matchOver) {
                // The server restarted the match: it was never cleared before,
                // so a second match would have looked finished from the start.
                m_matchOver = false;
                m_matchWinner = UINT32_MAX;
                m_intermissionSecs = 0.0f;
            }
            break;
        }
        case net::MessageType::WORLD_CHANGE: {
            // Gate on kWorldChangeSizeBase, never sizeof(): a server predating the
            // spawn tail sends a shorter message, and requiring the full size made a
            // client drop every one of them — the same trap as
            // PickupRespawnData::typeName. The world assignment is the part that
            // matters, so it is the part that must survive.
            if (msg.size < net::kWorldChangeSizeBase) return;
            int changedWorld = -1;
            bool changedAccepted = false;
            {
                const std::lock_guard<std::mutex> lock(m_msg_mutex);
                // Zero-initialise before the memcpy: the payload holds the received
                // bytes, but reading the full struct would otherwise take the
                // trailing mission bytes from whatever the fixed-size buffer held
                // when the message was short.
                net::WorldChangeData wcd{};
                memcpy(&wcd, msg.payload, sizeof(wcd));

                // The server is authoritative: `world_index` is where we ARE, whether or
                // not our request was granted. A refusal still carries the real world so
                // the client can reconcile instead of waiting for a reply that already
                // arrived saying no.
                m_serverWorldIndex = wcd.world_index;
                m_worldChangeAccepted = (wcd.accepted != 0);
                m_lastWorldChangeAt = now_seconds();
                // The spawn tail is optional; only trust it if it actually arrived.
                if (msg.size >= net::kWorldChangeSizeWithSpawn) {
                    m_worldSpawn = net::NetVec3{ wcd.spawnX, wcd.spawnY, wcd.spawnZ };
                    m_hasWorldSpawn = true;
                }
                // The mission tail is optional too, and sits after the spawn one, so
                // a server that has the spawn but not the mission must not be read as
                // carrying an empty mission from stale buffer bytes.
                if (msg.size >= net::kWorldChangeSizeWithMission) {
                    wcd.mission[sizeof(wcd.mission) - 1] = '\0';
                    m_serverMission = wcd.mission;
                }
                changedWorld = wcd.world_index;
                changedAccepted = (wcd.accepted != 0);

                // Drop remote bodies from the world we are leaving. The server
                // relays PLAYER_UPDATE only to same-world peers now, but a body
                // stored before the switch would otherwise linger and be drawn in
                // the new world - the "I can see the player who is in another
                // world" report.
                m_remote_players.clear();
            }
            // Fire AFTER the lock is released. The hook is user code and calls
            // back into this client (has_world_spawn/world_spawn/server_mission),
            // whose accessors take the same non-recursive mutex — invoking it
            // under the lock deadlocked the network thread on every world change.
            if (m_on_world_changed) m_on_world_changed(changedWorld, changedAccepted);
            break;
        }
        case net::MessageType::PLAYER_PROFILE: {
            if (msg.size < net::kPlayerProfileSizeBase) break;
            net::PlayerProfileData pd{};
            memcpy(&pd, msg.payload, sizeof(pd));
            pd.character[sizeof(pd.character) - 1] = '\0';
            const std::string character =
                net::SanitizeCharacterId(std::string(pd.character));
            const uint32_t packed = profile_color_packed(pd.color);

            const std::lock_guard<std::mutex> lock(m_msg_mutex);
            bool found = false;
            for (auto& rp : m_remote_players) {
                if (rp.player_id == pd.player_id) {
                    rp.characterId = character;
                    rp.color_packed = (packed != 0) ? packed : id_to_color_packed(rp.player_id);
                    found = true;
                    break;
                }
            }
            if (!found) {
                // The profile can arrive before the first PLAYER_UPDATE. Create
                // an inactive placeholder; the update activates it later.
                RemotePlayer rp;
                rp.player_id = pd.player_id;
                rp.characterId = character;
                rp.color_packed = (packed != 0) ? packed : id_to_color_packed(pd.player_id);
                rp.active = false;
                m_remote_players.push_back(std::move(rp));
            }
            break;
        }
        case net::MessageType::NPC_REPLY: {
            if (msg.size < sizeof(oz::rpg::WireReply) || !m_on_rpg) break;
            oz::rpg::WireReply reply;
            memcpy(&reply, msg.payload, sizeof(reply));
            m_on_rpg(reply);
            break;
        }
        case net::MessageType::GEAR_STATE: {
            if (msg.size < sizeof(net::GearStateData)) break;
            net::GearStateData gsd;
            memcpy(&gsd, msg.payload, sizeof(gsd));
            const std::lock_guard<std::mutex> lock(m_msg_mutex);
            // Unknown players are skipped: the sender repeats this.
            for (auto& rp : m_remote_players) {
                if (rp.player_id != gsd.player_id) continue;
                for (int i = 0; i < 8; i++) rp.gear[i] = gsd.ids[i];
                break;
            }
            break;
        }
        case net::MessageType::OBJECTIVE_STATE: {
            if (msg.size < sizeof(net::ObjectiveStateData)) break;
            const std::lock_guard<std::mutex> lock(m_msg_mutex);
            net::ObjectiveStateData os;
            memcpy(&os, msg.payload, sizeof(os));
            os.id[sizeof(os.id) - 1] = '\0';
            // Upsert by (world_index, id): the server re-sends periodically.
            bool found = false;
            for (auto& o : m_objectives) {
                if (o.world_index == os.world_index && o.id == os.id) {
                    o.progress = os.progress;
                    o.target = os.target;
                    found = true;
                    break;
                }
            }
            if (!found) {
                ClientObjective o;
                o.world_index = os.world_index;
                o.id = os.id;
                o.progress = os.progress;
                o.target = os.target;
                m_objectives.push_back(o);
            }
            break;
        }
        case net::MessageType::PLAYER_UPDATE: {
            // Relayed player update from another player
            if (msg.size < sizeof(net::PlayerUpdateData)) return;
            const std::lock_guard<std::mutex> lock(m_msg_mutex);
            net::PlayerUpdateData pud;
            memcpy(&pud, msg.payload, sizeof(pud));
            // NOTE: no player_id==0 self-filter here — the server never relays a
            // client's own update back to it, and server ids start at 0, so that
            // check only made the first player invisible to everyone else.

            bool found = false;
            for (auto& rp : m_remote_players) {
                if (rp.player_id == pud.player_id) {
                    rp.position = pud.position;
                    rp.yaw = pud.yaw;
                    rp.pitch = pud.pitch;
                    rp.health = pud.health;
                    rp.stance = pud.stance;
                    rp.active = true;
                    found = true;
                    break;
                }
            }
            if (!found) {
                RemotePlayer rp;
                rp.player_id = pud.player_id;
                rp.position = pud.position;
                rp.yaw = pud.yaw;
                rp.pitch = pud.pitch;
                rp.health = pud.health;
                rp.stance = pud.stance;
                rp.active = true;
                    rp.color_packed = id_to_color_packed(pud.player_id);
                m_remote_players.push_back(rp);
            }
            break;
        }
        case net::MessageType::PLAYER_ACTION: {
            // Base layout is enough; the tail (def/kind/stats) is optional and
            // zero-filled when a legacy server/packet omits it.
            if (msg.size < net::kWeaponFireSizeBase) return;
            const std::lock_guard<std::mutex> lock(m_msg_mutex);
            net::WeaponFireData wfd{};
            memcpy(&wfd, msg.payload, std::min<size_t>(msg.size, sizeof(wfd)));
            // No player_id==0 self-filter: the server never relays a client's own
            // action back to it (`p.id != sender.id` in the server), and ids start
            // at 0, so the check only made the FIRST player's shots invisible to
            // everyone else. Same bug the PLAYER_UPDATE handler documents above.

            ClientProjectile proj;
            proj.origin = {wfd.origin_x, wfd.origin_y, wfd.origin_z};
            proj.direction = {wfd.dir_x, wfd.dir_y, wfd.dir_z};
            proj.spawn_time = static_cast<float>(now_seconds());
            proj.weapon_type = wfd.weapon_type;
            proj.owner_id = wfd.player_id;
            proj.color_packed = id_to_color_packed(wfd.player_id);
            if (msg.size >= net::kWeaponFireSizeWithTail) {
                proj.speed = (wfd.speed > 0.01f) ? wfd.speed : 20.0f;
                proj.lifetime = (wfd.lifetime > 0.01f) ? wfd.lifetime : 2.0f;
                proj.spell = wfd.kind == 1;
                proj.element = (int)wfd.element;
            }
            m_projectiles.push_back(proj);

            // Keep last 64 projectiles
            while (m_projectiles.size() > 64) {
                m_projectiles.erase(m_projectiles.begin());
            }
            break;
        }
        case net::MessageType::WEAPON_AMMO: {
            if (msg.size < sizeof(net::WeaponAmmoData)) return;
            const std::lock_guard<std::mutex> lock(m_msg_mutex);
            net::WeaponAmmoData wad;
            memcpy(&wad, msg.payload, sizeof(wad));
            // Update remote player ammo (for HUD / animation sync)
            for (auto& rp : m_remote_players) {
                if (rp.player_id == wad.player_id) {
                    rp.ammo = wad.ammo;
                    rp.magazine = wad.magazine;
                    break;
                }
            }
            break;
        }
        default:
            break;
    }

    // Notify OUTSIDE the switch so no lock_guard from a case is still held. The
    // snapshot is a copy: handing a consumer a reference into m_pickups is the
    // same iterator-invalidation race npcs()/pickups() already had to be fixed
    // for.
    if (pickups_changed && m_on_pickups_changed) {
        std::vector<ClientPickup> snapshot;
        {
            const std::lock_guard<std::mutex> lock(m_msg_mutex);
            snapshot = m_pickups;
        }
        m_on_pickups_changed(snapshot);
    }
}

void OmegaClient::request_pickup_resync() {
    if (!m_client.is_connected()) return;

    net::NetworkMessage msg{};
    msg.magic = net::MAGIC;
    msg.type = static_cast<uint32_t>(net::MessageType::PICKUP_RESYNC);
    msg.size = 0;
    msg.sequence = 0;
    msg.timestamp = static_cast<uint32_t>(time(nullptr));
    m_client.send_message(msg);
}

void OmegaClient::request_world(int world_index) {
    if (!m_client.is_connected()) return;
    if (world_index < 0) return;   // the server validates too; do not send nonsense

    net::RequestWorldData rwd{};
    rwd.world_index = world_index;

    net::NetworkMessage msg{};
    msg.magic = net::MAGIC;
    msg.type = static_cast<uint32_t>(net::MessageType::REQUEST_WORLD);
    msg.size = sizeof(rwd);
    msg.sequence = 0;
    msg.timestamp = static_cast<uint32_t>(time(nullptr));
    memcpy(msg.payload, &rwd, sizeof(rwd));
    m_client.send_message(msg);
}

int OmegaClient::server_world_index() const {
    const std::lock_guard<std::mutex> l(m_msg_mutex);
    return m_serverWorldIndex;
}

bool OmegaClient::world_change_accepted() const {
    const std::lock_guard<std::mutex> l(m_msg_mutex);
    return m_worldChangeAccepted;
}

bool OmegaClient::has_world_spawn() const {
    const std::lock_guard<std::mutex> l(m_msg_mutex);
    return m_hasWorldSpawn;
}

net::NetVec3 OmegaClient::world_spawn() const {
    const std::lock_guard<std::mutex> l(m_msg_mutex);
    return m_worldSpawn;
}

std::string OmegaClient::server_mission() const {
    const std::lock_guard<std::mutex> l(m_msg_mutex);
    return m_serverMission;
}

std::vector<int> OmegaClient::pickup_worlds() const {
    const std::lock_guard<std::mutex> l(m_msg_mutex);
    std::vector<int> out;
    for (const auto& p : m_pickups) {
        if (std::find(out.begin(), out.end(), p.world_index) == out.end())
            out.push_back(p.world_index);
    }
    return out;
}

bool OmegaClient::has_pickup_world(int world_index) const {
    const std::lock_guard<std::mutex> l(m_msg_mutex);
    for (const auto& p : m_pickups)
        if (p.world_index == world_index) return true;
    return false;
}

void OmegaClient::on_connected() {
    OZ_INFO("OmegaClient: connected to server");
}

void OmegaClient::on_disconnected() {
    OZ_INFO("OmegaClient: disconnected from server");
    const std::lock_guard<std::mutex> lock(m_msg_mutex);
    m_remote_players.clear();
    m_projectiles.clear();
    // Pickups and in-flight collects are per-session server state. They used to
    // survive a disconnect, so rejoining (or switching worlds) started from the
    // previous server's list and any collect that had not been answered was
    // still queued — granting an item for a pickup the new server never issued.
    m_pickups.clear();
    m_pending_collects.clear();
    m_scores.clear();
    m_objectives.clear();   // per-session server state
    // The world assignment is per-session server state too: -1 is "the new server has
    // not told us yet", which is exactly the state a stale 0 would masquerade as.
    m_serverWorldIndex = -1;
    m_worldChangeAccepted = false;
    m_lastWorldChangeAt = 0.0;
    m_hasWorldSpawn = false;
    m_serverMission.clear();   // per-session server state (co-op beats)
    // Health is per-session server state as well: carrying the last PLAYER_STATE
    // into the next session would show a dead/hurt HUD from a server we left.
    m_playerState = net::PlayerStateData{};
    m_hasPlayerState = false;
}

std::string OmegaClient::consume_pending_scene_data() {
    const std::lock_guard<std::mutex> lock(m_msg_mutex);
    std::string data = std::move(m_pending_scene);
    m_pending_scene.clear();
    return data;
}

std::string OmegaClient::consume_pending_chat_message() {
    const std::lock_guard<std::mutex> lock(m_msg_mutex);
    std::string msg = std::move(m_chat_msg);
    m_chat_msg.clear();
    return msg;
}
void OmegaClient::send_rpg(const oz::rpg::WireRequest& request) {
    if (!m_client.is_connected()) return;
    net::NetworkMessage msg;
    msg.magic = net::MAGIC;
    msg.type = static_cast<uint32_t>(net::MessageType::NPC_REQUEST);
    msg.size = sizeof(request);
    msg.sequence = 0;
    msg.timestamp = static_cast<uint32_t>(time(nullptr));
    std::memcpy(msg.payload, &request, sizeof(request));
    m_client.send_message(msg);
}

void OmegaClient::send_gear(const int (&ids)[8], int vial_tier) {
    if (!m_client.is_connected()) return;
    net::GearStateData gsd{};
    for (int i = 0; i < 8; i++) gsd.ids[i] = ids[i];
    gsd.vial_tier = vial_tier;
    net::NetworkMessage msg;
    msg.magic = net::MAGIC;
    msg.type = static_cast<uint32_t>(net::MessageType::GEAR_STATE);
    msg.size = sizeof(gsd);
    msg.sequence = 0;
    msg.timestamp = static_cast<uint32_t>(time(nullptr));
    std::memcpy(msg.payload, &gsd, sizeof(gsd));
    m_client.send_message(msg);
}
