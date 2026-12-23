#pragma once
// ---------------------------------------------------------------------------
// Co-op authority for NPC dialogue, quests, trade and loot.
//
// The server owns one Ledger per player NAME (saved to GameData/Saves/
// Ledgers.sav), decides every request and answers with the result plus the
// whole ledger. Nothing a client sends changes money or items directly.
//
// Kill credit: the killer, everyone else who hit the mob, and the party members
// of all of those - as long as they are in the same world and near the kill.
// Parties are made in chat: "/party <name>" and "/leave".
// ---------------------------------------------------------------------------
#include "GameState.hpp"
#include "../Physics/HitVolume.hpp"
#include "../Game/Rpg/RpgWire.hpp"
#include <ctime>
#include <fstream>
#include <functional>
#include <map>
#include <set>

namespace oz {
namespace rpg {

class Server {
public:
    static constexpr float kShareRange = 40.0f;

    std::string savePath = "GameData/Saves/Ledgers.sav";

    struct Peer {
        Session session;
        ShopState shops;
        uint32_t lastSeq = 0;
        std::string party;
    };

    static std::string Class(const ServerPlayer& p) { return p.character.empty() ? "arcanist" : p.character; }

    static Who WhoIs(const ServerPlayer& p, const std::string& world, double now) {
        Who w;
        w.world = world;
        w.level = p.level;
        w.klass = Class(p);
        w.ex = p.position.x;
        w.ey = p.position.y - oz::hit::kEyeHeight;
        w.ez = p.position.z;
        w.now = now;
        return w;
    }

    Ledger& LedgerOf(const std::string& name) { return m_ledgers[name]; }
    Peer& PeerOf(uint32_t id) { return m_peers[id]; }
    void Join(uint32_t id) { m_peers[id] = Peer{}; }
    void Leave(uint32_t id) { m_peers.erase(id); }

    // One request. False when it is a duplicate and needs no answer.
    bool Handle(ServerPlayer& p, const std::string& world, const WireRequest& wire, double now, Update& out) {
        Peer& peer = m_peers[p.id];
        const Request req = Unpack(wire);
        if (req.op != Op::Sync) {
            if (wire.seq <= peer.lastSeq) return false;
            peer.lastSeq = wire.seq;
        }
        Ledger& l = m_ledgers[p.name];
        if (req.op == Op::Gather) {
            out = Update{};
            const Result r = PickSpot(req, l, m_picked[p.name], WhoIs(p, world, now), Data(), out.regrow);
            out.seq = wire.seq;
            out.ok = r.ok;
            out.message = r.message;
            out.picked = SpotKey(req.npc, req.index);
            out.node = peer.session.node;
            out.shop = peer.session.shop;
            out.ledger = l;
            if (r.ok) m_dirty = true;
            return true;
        }
        out = Serve(req, wire.seq, peer.session, l, peer.shops, WhoIs(p, world, now));
        if (req.op != Op::Sync && req.op != Op::Close && req.op != Op::Talk) m_dirty = true;
        if (req.op == Op::Talk && out.ok) m_dirty = true;       // "talk to" goals
        return true;
    }

    // A pickup the collector also puts in their own bag: record it here too.
    void Collected(const ServerPlayer& p, int itemId, int quantity) {
        const EntityDef* d = ItemDef(itemId);
        if (!d || quantity <= 0) return;
        Ledger& l = m_ledgers[p.name];
        if (Str(*d, "item_category") == "coin") {
            const float base = Num(*d, "value") * quantity;
            l.Pay((int)(base * (1.0f + p.gear.s.loot / 100.0f) + 0.5f));
        } else {
            l.Give(d->name, quantity);
        }
        m_dirty = true;
    }

    // "/party name" or "/leave". `text` is the raw chat line. Returns a reply
    // for the sender, empty when the line is ordinary chat.
    std::string ChatCommand(uint32_t id, const std::string& text) {
        const size_t at = text.find('/');
        if (at == std::string::npos || (at != 0 && (at < 2 || text.compare(at - 2, 2, ": ") != 0))) return "";
        std::istringstream ss(text.substr(at + 1));
        std::string verb, name;
        ss >> verb >> name;
        if (verb == "leave") {
            m_peers[id].party.clear();
            return "[server] You left your party.";
        }
        if (verb != "party") return "";
        if (name.empty())
            return m_peers[id].party.empty() ? "[server] /party <name> to join one."
                                             : "[server] Your party: " + m_peers[id].party;
        m_peers[id].party = name.substr(0, 24);
        return "[server] You are in party '" + m_peers[id].party + "'. Kills nearby are shared.";
    }

    // Everyone who gets credit for this kill. `players` are the connected ones.
    std::vector<uint32_t> Credit(const std::vector<ServerPlayer*>& players, uint32_t killer,
                                 const std::vector<uint32_t>& taggers, int world, float x, float z) {
        std::set<uint32_t> hit(taggers.begin(), taggers.end());
        hit.insert(killer);
        std::set<std::string> parties;
        for (uint32_t id : hit) {
            auto it = m_peers.find(id);
            if (it != m_peers.end() && !it->second.party.empty()) parties.insert(it->second.party);
        }
        std::vector<uint32_t> out;
        for (const ServerPlayer* p : players) {
            auto it = m_peers.find(p->id);
            const bool partner = it != m_peers.end() && !it->second.party.empty() && parties.count(it->second.party);
            // `inShare`, not `near`: windef.h (MinGW) defines `near` as an empty macro.
            const bool inShare = p->world_index == world && std::hypot(p->position.x - x, p->position.z - z) <= kShareRange;
            // The killer is credited even from long range.
            if (p->id == killer || (inShare && (hit.count(p->id) || partner))) out.push_back(p->id);
        }
        return out;
    }

    // Quest progress and drops for one credited player.
    Update Kill(const ServerPlayer& p, const std::string& monster, const std::string& world = std::string(),
                float ox = 0.0f, float oy = 0.0f) {
        Update u;
        Ledger& l = m_ledgers[p.name];
        u.log = OnKill(monster, l, Data(), RandRoll, world, ox, oy);
        u.ledger = l;
        if (!u.log.empty()) m_dirty = true;
        return u;
    }

    std::vector<WireReply> Wire(Update& u, uint32_t playerId) {
        const Peer& peer = m_peers[playerId];
        // Unprompted updates must not close the window the player has open.
        if (u.seq == 0) {
            u.node = peer.session.node;
            u.shop = peer.session.shop;
        }
        return Cut(u.Serialize(), ++m_revision, u.seq);
    }

    void Load() {
        std::ifstream f(savePath);
        if (!f) return;
        std::string line, name, block;
        auto flush = [&] {
            if (!name.empty()) m_ledgers[name].Deserialize(block);
            block.clear();
        };
        while (std::getline(f, line)) {
            if (line.rfind("=== ", 0) == 0) { flush(); name = line.substr(4); }
            else block += line + "\n";
        }
        flush();
    }
    bool Save(bool force = false) {
        if (!m_dirty && !force) return true;
        std::ofstream f(savePath);
        if (!f) return false;
        for (const auto& [name, l] : m_ledgers) f << "=== " << name << "\n" << l.Serialize();
        m_dirty = false;
        return true;
    }

private:
    static const EntityDef* ItemDef(int id) {
        std::vector<const EntityDef*> defs;
        LightningEntityRegistry::Instance().FindDerived("InventoryItem", defs);
        for (const EntityDef* d : defs) {
            const int gear = (int)Num(*d, "gear_id");
            if ((gear > 0 ? gear : (int)Num(*d, "item_id")) == id) return d;
        }
        return nullptr;
    }

    std::map<std::string, Ledger> m_ledgers;
    std::map<std::string, PickedSpots> m_picked;     // by player name, this run only
    std::map<uint32_t, Peer> m_peers;
    uint32_t m_revision = 0;
    bool m_dirty = false;
};

} // namespace rpg
} // namespace oz
