#pragma once
// ---------------------------------------------------------------------------
// The client's side of the NPC game: what the player may ask, how the answer
// reaches the backpack, and the NPCs on screen.
//
// Single player: this object is the authority (it calls Serve itself).
// Co-op: it only sends requests and mirrors what AngelServ returns.
// ---------------------------------------------------------------------------
#include "RpgWire.hpp"
#include "../../Pawn/NpcPawn.hpp"
#include "../../Pawn/GatherNodes.hpp"
#include "../../Pawn/Items.hpp"
#include <fstream>
#include <functional>

namespace oz {
namespace rpg {

// Item def name <-> backpack id.
inline int ItemId(const std::string& name) {
    const EntityDef* d = LightningEntityRegistry::Instance().Find(name);
    if (!d) return 0;
    const int gear = (int)Num(*d, "gear_id");
    return gear > 0 ? gear : (int)Num(*d, "item_id");
}
inline const std::map<int, std::string>& ItemNames() {
    static std::map<int, std::string> names;
    static uint32_t revision = 0;
    auto& reg = LightningEntityRegistry::Instance();
    if (revision != reg.Revision()) {
        revision = reg.Revision();
        names.clear();
        std::vector<const EntityDef*> defs;
        reg.FindDerived("InventoryItem", defs);
        for (const EntityDef* d : defs)
            if (const int id = ItemId(d->name); id > 0) names.emplace(id, d->name);
    }
    return names;
}

// A flight master's ride: an arc from here to there.
struct Taxi {
    bool active = false;
    Vector3 from{}, to{};
    float t = 0.0f, duration = 1.0f, arc = 10.0f;

    void Start(Vector3 a, Vector3 b, float speed, float altitude) {
        from = a;
        to = b;
        arc = altitude;
        t = 0.0f;
        duration = std::clamp(Vector3Distance(a, b) / std::max(1.0f, speed), 2.0f, 30.0f);
        active = true;
    }
    Vector3 Step(float dt) {
        t = std::min(1.0f, t + dt / duration);
        const float k = t * t * (3.0f - 2.0f * t);
        Vector3 p = Vector3Lerp(from, to, k);
        p.y += std::sin(k * PI) * arc;
        if (t >= 1.0f) active = false;
        return p;
    }
};

struct Game {
    Ledger ledger;                             // SP: the truth. Co-op: last snapshot.
    Session session;
    ShopState shops;
    NpcSystem npcs;
    GatherField herbs;
    Taxi taxi;
    PickedSpots picked;                             // herb spots currently empty

    // What the open windows show.
    std::string node, shop, stock;

    // Frame facts, filled by Main.
    Who who;
    bool online = false;

    // Hooks into the rest of the game.
    std::function<void(const WireRequest&)> send;
    std::function<void(const std::string&)> say;           // message log
    std::function<void(const std::string&)> sound;
    std::function<void(int)> addXp;                        // offline only
    std::function<void(const Travel&)> travel;
    std::function<void(const std::string&)> spawnEvent;

    Assembler assembler;
    uint32_t seq = 0;
    bool haveSnapshot = false;
    std::map<std::string, int> mirrored;       // co-op: backpack counts we last saw

    static std::map<std::string, int> Backpack() {
        std::map<std::string, int> out;
        const auto& names = ItemNames();
        for (const auto& s : gInventory.backpack)
            if (s.itemId > 0 && s.quantity > 0) {
                auto it = names.find(s.itemId);
                if (it != names.end()) out[it->second] += s.quantity;
            }
        return out;
    }

    // Change the backpack by the difference between two counts. All or nothing
    // when `strict` (a purchase must never vanish into a full backpack).
    static bool ApplyDelta(const std::map<std::string, int>& from, const std::map<std::string, int>& to,
                           bool strict) {
        InventorySystem inv = gInventory;
        bool fits = true;
        auto count = [](const std::map<std::string, int>& m, const std::string& k) {
            auto it = m.find(k);
            return it == m.end() ? 0 : it->second;
        };
        std::map<std::string, int> keys = from;
        keys.insert(to.begin(), to.end());
        for (const auto& [name, unused] : keys) {                  // removals first: they free cells
            int drop = count(from, name) - count(to, name);
            const int id = ItemId(name);
            for (int i = 0; i < BACKPACK_SLOTS && drop > 0; i++)
                while (drop > 0 && inv.backpack[i].itemId == id) { inv.RemoveFromBackpack(i); drop--; }
        }
        for (const auto& [name, unused] : keys) {
            const int add = count(to, name) - count(from, name);
            const int id = ItemId(name);
            if (add > 0 && id > 0 && !inv.AddToBackpack(id, add)) fits = false;
        }
        if (!fits && strict) return false;
        gInventory = inv;
        return fits;
    }

    void PullInventory() {                     // offline: the backpack is the record
        ledger.items = Backpack();
        ledger.money = gInventory.coins;
    }

    void Show(const Update& u) {
        node = u.node;
        shop = u.shop;
        stock = u.stock;
        if (!u.message.empty() && say) say(u.message);
        for (const auto& line : u.log)
            if (say) say(line);
        for (const auto& e : u.events)
            if (spawnEvent) spawnEvent(e);
        if (!u.travel.kind.empty() && travel) travel(u.travel);
    }

    void Ask(const Request& r) {
        if (r.op == Op::Gather && !online) {
            PullInventory();
            const std::map<std::string, int> before = ledger.items;
            const Ledger keepLedger = ledger;
            const PickedSpots keepPicked = picked;
            int seconds = 0;
            const Result res = PickSpot(r, ledger, picked, who, Data(), seconds);
            if (!ApplyDelta(before, ledger.items, true)) {
                ledger = keepLedger;
                picked = keepPicked;
                if (say) say("Your backpack is full.");
                return;
            }
            if (res.ok && sound) sound("GameData/Audio/Sounds/coin.wav");
            if (say) say(res.message);
            return;
        }
        if (online) {
            if (r.op == Op::Talk) session.npc = r.npc;   // whose window the reply opens
            if (send) send(Pack(r, ++seq));
            return;
        }
        PullInventory();
        const std::map<std::string, int> before = ledger.items;
        const Ledger keepLedger = ledger;
        const Session keepSession = session;
        const ShopState keepShops = shops;
        const NpcPawn* n = npcs.Find(r.npc);
        const Pos at = n ? n->At() : Pos{};
        Update u = Serve(r, ++seq, session, ledger, shops, who, n ? &at : nullptr);
        if (!ApplyDelta(before, ledger.items, true)) {
            ledger = keepLedger;
            session = keepSession;
            shops = keepShops;
            if (say) say("Your backpack is full.");
            return;
        }
        gInventory.coins = ledger.money;
        if (u.xp && addXp) addXp(u.xp);
        if (u.ok && r.op == Op::Buy && sound) sound("GameData/Audio/Sounds/coin.wav");
        Show(u);
    }

    // Offline kill credit and drops.
    void Killed(const std::string& monster, float ox = 0.0f, float oy = 0.0f) {
        if (online) return;
        PullInventory();
        const std::map<std::string, int> before = ledger.items;
        const auto log = OnKill(monster, ledger, Data(), RandRoll, who.world, ox, oy);
        if (!ApplyDelta(before, ledger.items, false) && say) say("Your backpack is full - some loot was left.");
        for (const auto& line : log)
            if (say) say(line);
    }

    void Receive(const WireReply& w) {
        std::string text;
        if (!assembler.Add(w, text)) return;
        const Update u = Update::Parse(text);
        // Apply only what CHANGED, so things picked up locally are left alone.
        const std::map<std::string, int> before = haveSnapshot ? ledger.items : std::map<std::string, int>{};
        ledger = u.ledger;
        haveSnapshot = true;
        ApplyDelta(before, ledger.items, false);
        gInventory.coins = ledger.money;
        mirrored = Backpack();
        if (u.regrow > 0) picked[u.picked] = who.now + u.regrow;
        if (u.seq != 0 || !u.node.empty() || !u.shop.empty()) Show(u);
        else {
            for (const auto& line : u.log)
                if (say) say(line);
        }
    }

    // Co-op: report what was used up, so the server's bag does not regrow it.
    void ReportUse() {
        if (!online || !haveSnapshot) return;
        const auto now = Backpack();
        for (const auto& [name, had] : mirrored) {
            auto it = now.find(name);
            const int left = it == now.end() ? 0 : it->second;
            if (left < had && ledger.Item(name) > 0) {
                Ask({Op::Consume, "", name, 0, had - left});
                ledger.Give(name, -std::min(had - left, ledger.Item(name)));
            }
        }
        mirrored = now;
    }

    // Co-op: the server records a collect too, so mirror it without a delta.
    void Picked(int itemId, int quantity) {
        if (!online) return;
        const auto& names = ItemNames();
        auto it = names.find(itemId);
        const EntityDef* d = it == names.end() ? nullptr : LightningEntityRegistry::Instance().Find(it->second);
        if (!d || Str(*d, "item_category") == "coin") return;   // money arrives with the next reply
        if (haveSnapshot) ledger.Give(it->second, quantity);
    }

    void CloseWindows() {
        if (node.empty() && shop.empty()) return;
        Ask({Op::Close});
        node.clear();
        shop.clear();
    }

    void NewSession() {
        ledger = Ledger{};
        session.Close();
        shops = ShopState{};
        picked.clear();
        node.clear(); shop.clear(); stock.clear();
        assembler.Reset();
        haveSnapshot = false;
        mirrored.clear();
        online = false;
        taxi.active = false;
    }

    // Offline save, written together with TF.sav so bag and quests agree.
    void Save(const char* path, int level, int xp, int xpToNext) const {
        std::ofstream f(path);
        if (!f) return;
        Ledger l = ledger;
        l.items.clear();                       // the backpack save owns these
        l.money = 0;
        f << "level " << level << " " << xp << " " << xpToNext << "\n" << l.Serialize();
    }
    bool Load(const char* path, int& level, int& xp, int& xpToNext) {
        std::ifstream f(path);
        if (!f) return false;
        std::string first;
        std::getline(f, first);
        std::istringstream head(first);
        std::string tag;
        head >> tag >> level >> xp >> xpToNext;
        std::stringstream rest;
        rest << f.rdbuf();
        ledger.Deserialize(rest.str());
        return tag == "level";
    }
};

inline Game& Client() {
    static Game g;
    return g;
}

} // namespace rpg
} // namespace oz
