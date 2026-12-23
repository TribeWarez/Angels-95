#pragma once
// ---------------------------------------------------------------------------
// The rules: dialogue, quests, trade, loot and travel.
// One code path for single player (the client is the authority) and co-op
// (AngelServ is). Raylib-free and tested by tests/Rpg.test.cpp.
//
// A client only ever SENDS a Request. Apply() checks it against the dialogue
// node and shop the authority believes are open, then edits the Ledger.
// ---------------------------------------------------------------------------
#include "RpgData.hpp"
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace oz {
namespace rpg {

// --- Player state ---------------------------------------------------------------
enum class QuestState { None = 0, Active = 1, Done = 2 };
struct QuestProgress {
    QuestState state = QuestState::None;
    std::vector<int> counts;                   // kill / talk goals
};
struct Sold { std::string item; int count = 0, price = 0; };
constexpr size_t kBuybackSlots = 8;
constexpr int kMaxMoney = 99999999;

struct Ledger {
    int money = 0;                             // copper
    std::map<std::string, int> items;          // item def name -> count
    std::map<std::string, QuestProgress> quests;
    std::map<std::string, int> rep;
    std::string faction;
    std::vector<Sold> buyback;                 // newest first

    int Item(const std::string& n) const {
        auto it = items.find(n);
        return it == items.end() ? 0 : it->second;
    }
    void Give(const std::string& n, int count) {
        const int v = Item(n) + count;
        if (v > 0) items[n] = v; else items.erase(n);
    }
    void Pay(int copper) { money = std::clamp(money + copper, 0, kMaxMoney); }
    QuestState State(const std::string& q) const {
        auto it = quests.find(q);
        return it == quests.end() ? QuestState::None : it->second.state;
    }

    std::string Serialize() const {
        std::string out = "money " + std::to_string(money) + "\n";
        if (!faction.empty()) out += "faction " + faction + "\n";
        for (const auto& [k, v] : items) out += "item " + k + " " + std::to_string(v) + "\n";
        for (const auto& [k, q] : quests) {
            out += "quest " + k + " " + std::to_string((int)q.state);
            for (int c : q.counts) out += " " + std::to_string(c);
            out += "\n";
        }
        for (const auto& [k, v] : rep) out += "rep " + k + " " + std::to_string(v) + "\n";
        for (const Sold& s : buyback)
            out += "sold " + s.item + " " + std::to_string(s.count) + " " + std::to_string(s.price) + "\n";
        return out;
    }
    void Deserialize(const std::string& text) {
        *this = Ledger{};
        std::stringstream all(text);
        std::string line;
        while (std::getline(all, line)) {
            std::istringstream ss(line);
            std::string tag, k;
            ss >> tag;
            if (tag == "money") { ss >> money; money = std::clamp(money, 0, kMaxMoney); }
            else if (tag == "faction") ss >> faction;
            else if (tag == "item") { int v = 0; if (ss >> k >> v && v > 0) items[k] = v; }
            else if (tag == "rep") { int v = 0; if (ss >> k >> v) rep[k] = v; }
            else if (tag == "sold") {
                Sold s;
                if (ss >> s.item >> s.count >> s.price && buyback.size() < kBuybackSlots) buyback.push_back(s);
            } else if (tag == "quest") {
                int st = 0, c = 0;
                if (!(ss >> k >> st)) continue;
                QuestProgress q;
                q.state = (QuestState)std::clamp(st, 0, 2);
                while (ss >> c) q.counts.push_back(c);
                quests[k] = q;
            }
        }
    }
};

// Limited stock is shared by everyone, so it belongs to the world, not a player.
struct ShopState {
    struct Slot { int left = 0; double refillAt = 0.0; };
    std::map<std::string, Slot> slots;         // "catalog/index"

    int Left(const Catalog& c, int i, double now) {
        const StockEntry& e = c.entries[(size_t)i];
        if (e.stock < 0) return -1;
        auto [it, fresh] = slots.try_emplace(c.id + "/" + std::to_string(i), Slot{e.stock, 0.0});
        Slot& s = it->second;
        if (s.refillAt > 0.0 && now >= s.refillAt) { s.left = e.stock; s.refillAt = 0.0; }
        return s.left;
    }
    void Take(const Catalog& c, int i, int qty, double now) {
        if (c.entries[(size_t)i].stock < 0) return;
        Left(c, i, now);
        Slot& s = slots[c.id + "/" + std::to_string(i)];
        s.left = std::max(0, s.left - qty);
        if (s.refillAt == 0.0) s.refillAt = now + c.entries[(size_t)i].restock;
    }
};

// Who is asking, as the authority sees them.
struct Who {
    int level = 1;
    std::string klass;                         // character roster id
    std::string world;
    float ex = 0, ey = 0, ez = 0;              // engine position
    double now = 0.0;
};

// Item facts the rules need (from the InventoryItem defs).
struct ItemInfo { bool known = false; int value = 0, sellPrice = 0, maxStack = 99; bool quest = false; std::string title; };
inline ItemInfo Item(const std::string& name) {
    ItemInfo i;
    const EntityDef* d = LightningEntityRegistry::Instance().Find(name);
    if (!d) return i;
    i.known = true;
    i.value = (int)Num(*d, "value");
    i.sellPrice = (int)Num(*d, "sell_price");
    i.maxStack = std::max(1, (int)Num(*d, "max_stack", 1));
    i.quest = Num(*d, "quest_item") != 0;
    i.title = d->title.empty() ? name : d->title;
    return i;
}
// What a merchant pays for one.
inline int SellPrice(const Catalog& c, const std::string& item) {
    const ItemInfo i = Item(item);
    if (!i.known || i.quest) return 0;
    if (i.sellPrice > 0) return i.sellPrice;   // junk: an authored, high price
    return (int)(i.value * c.sellRate);
}

// --- Quests -----------------------------------------------------------------
inline int GoalHave(const Ledger& l, const Quest& q, size_t i) {
    const Goal& g = q.goals[i];
    if (g.kind == GoalKind::Collect) return std::min(g.count, l.Item(g.target));
    auto it = l.quests.find(q.id);
    if (it == l.quests.end() || i >= it->second.counts.size()) return 0;
    return std::min(g.count, it->second.counts[i]);
}
inline bool Ready(const Ledger& l, const Quest& q) {
    if (l.State(q.id) != QuestState::Active) return false;
    for (size_t i = 0; i < q.goals.size(); i++)
        if (GoalHave(l, q, i) < q.goals[i].count) return false;
    return true;
}
inline bool Available(const Ledger& l, const Quest& q, const Who& who) {
    const QuestState s = l.State(q.id);
    if (s == QuestState::Active || (s == QuestState::Done && !q.repeatable)) return false;
    if (who.level < q.level) return false;
    if (!q.requires_.empty() && l.State(q.requires_) != QuestState::Done) return false;
    return q.faction.empty() || q.faction == l.faction;
}

// --- Conditions: "quest:q_x=ready; level>=3; !class=arcanist" ----------------
inline bool Compare(int have, const std::string& op, int want) {
    if (op == ">=") return have >= want;
    if (op == "<=") return have <= want;
    if (op == ">") return have > want;
    if (op == "<") return have < want;
    return have == want;
}
inline bool Check(const std::string& term, const Ledger& l, const Who& who, const Content& c) {
    std::string t = Trim(term);
    if (t.empty()) return true;
    if (t[0] == '!') return !Check(t.substr(1), l, who, c);

    const size_t at = t.find_first_of("<>=");
    if (at == std::string::npos) return false;              // fail closed
    size_t end = at;
    while (end < t.size() && std::strchr("<>=", t[end])) end++;
    const std::string key = Trim(t.substr(0, at)), op = t.substr(at, end - at), val = Trim(t.substr(end));

    if (key == "level") return Compare(who.level, op, ToInt(val));
    if (key == "class") return who.klass == val;
    if (key == "faction") return l.faction == val;
    if (key == "money") return Compare(l.money, op, ToInt(val));
    if (key.rfind("item:", 0) == 0) return Compare(l.Item(key.substr(5)), op, ToInt(val));
    if (key.rfind("rep:", 0) == 0) {
        auto it = l.rep.find(key.substr(4));
        return Compare(it == l.rep.end() ? 0 : it->second, op, ToInt(val));
    }
    if (key.rfind("quest:", 0) == 0) {
        const Quest* q = c.FindQuest(key.substr(6));
        if (!q) return false;
        if (val == "available") return Available(l, *q, who);
        if (val == "active") return l.State(q->id) == QuestState::Active && !Ready(l, *q);
        if (val == "ready") return Ready(l, *q);
        if (val == "done") return l.State(q->id) == QuestState::Done;
        if (val == "not_started") return l.State(q->id) == QuestState::None;
        return false;
    }
    return false;
}
inline bool CheckAll(const std::string& cond, const Ledger& l, const Who& who, const Content& c) {
    for (const std::string& t : Split(cond, ';'))
        if (!Check(t, l, who, c)) return false;
    return true;
}
// Choices the player may see on a node, as indices into Node::choices.
inline std::vector<int> Visible(const Node& n, const Ledger& l, const Who& who, const Content& c) {
    std::vector<int> out;
    for (size_t i = 0; i < n.choices.size(); i++)
        if (CheckAll(n.choices[i].cond, l, who, c)) out.push_back((int)i);
    return out;
}

// --- Overhead indicator ------------------------------------------------------
enum class Marker { None, Available, InProgress, Ready, Vendor, Flight };
inline Marker MarkerFor(const Character& n, const Ledger& l, const Who& who, const Content& c) {
    bool avail = false, running = false;
    for (const auto& [id, q] : c.quests) {
        if (q.turnin == n.id && l.State(id) == QuestState::Active) {
            if (Ready(l, q)) return Marker::Ready;
            running = true;
        }
        if (q.giver == n.id && Available(l, q, who)) avail = true;
    }
    if (avail) return Marker::Available;
    if (running) return Marker::InProgress;
    if (n.role == Role::Merchant) return Marker::Vendor;
    if (n.role == Role::Transport) return Marker::Flight;
    return Marker::None;
}

// --- Requests ----------------------------------------------------------------
enum class Op : uint8_t { Talk = 1, Choose, Close, Buy, Sell, SellJunk, Buyback, Abandon, Consume, Sync, Gather };

struct Request {
    Op op = Op::Sync;
    std::string npc;                           // character id
    std::string arg;                           // item or quest name
    int index = 0;                             // choice / catalog row / buyback row
    int qty = 1;
};

struct Travel { std::string kind, world; Pos pos; float speed = 45, altitude = 35; };

struct Result {
    bool ok = true;
    std::string message;
    Travel travel;                             // kind empty: stay
    std::vector<std::string> events;           // scripted events to spawn
    int xp = 0;
};

// Spots one player has picked: "defId#spot" -> time it grows back.
using PickedSpots = std::map<std::string, double>;
inline std::string SpotKey(const std::string& id, int spot) { return id + "#" + std::to_string(spot); }
inline int RandRoll();

// Pick one spot. `seconds` returns how long the client should hide it.
inline Result PickSpot(const Request& q, Ledger& l, PickedSpots& picked, const Who& who, const Content& c,
                       int& seconds) {
    Result r;
    seconds = 0;
    auto fail = [&](const char* why) { r.ok = false; r.message = why; return r; };
    const Gather* g = c.FindGather(q.npc);
    if (!g || g->world != who.world || q.index < 0 || q.index >= (int)g->spots.size())
        return fail("There is nothing there.");
    const Pos& at = g->spots[(size_t)q.index];
    if (std::hypot(who.ex - at.Ex(), who.ez - at.Ez()) > 4.5f || std::fabs(who.ey - at.Ey()) > 8.0f)
        return fail("Too far away.");
    const std::string key = SpotKey(g->id, q.index);
    auto it = picked.find(key);
    if (it != picked.end() && who.now < it->second) {
        seconds = (int)std::ceil(it->second - who.now);
        return fail("Nothing left here yet.");
    }
    const ItemInfo info = Item(g->item);
    if (!info.known) return fail("There is nothing there.");
    const int n = g->min + (g->max > g->min ? RandRoll() % (g->max - g->min + 1) : 0);
    if (l.Item(g->item) + n > info.maxStack * 8) return fail("You cannot carry more.");
    l.Give(g->item, n);
    picked[key] = who.now + g->respawn;
    seconds = (int)g->respawn;
    r.message = "Gathered " + info.title + (n > 1 ? " x" + std::to_string(n) : "");
    return r;
}

// What the authority remembers about one player's open windows.
struct Session {
    std::string npc, node, shop;
    void Close() { npc.clear(); node.clear(); shop.clear(); }
};

inline bool InReach(const Character& n, const Who& who, const Pos& at, float slack) {
    return n.world == who.world &&
           std::hypot(who.ex - at.Ex(), who.ez - at.Ez()) <= n.talkRadius + slack &&
           std::fabs(who.ey - at.Ey()) <= 8.0f;
}

inline void TurnIn(const Quest& q, Ledger& l, Result& r) {
    for (const Goal& g : q.goals)
        if (g.kind == GoalKind::Collect) l.Give(g.target, -g.count);
    for (const ItemCount& it : q.rewards) l.Give(it.item, it.count);
    l.Pay(q.money);
    if (q.repGain) l.rep[q.repFaction] += q.repGain;
    r.xp += q.xp;
    l.quests[q.id].state = QuestState::Done;
    r.message = "Completed: " + q.title + (q.money ? "  +" + Money(q.money) : "") +
                (q.xp ? "  +" + std::to_string(q.xp) + " XP" : "");
}

// "accept:q; turnin:q; shop:c; travel:r; teleport:r; event:name; join:f; rep:f+10"
inline bool RunActions(const std::string& list, const Character& npc, Session& s, Ledger& l,
                       const Who& who, const Content& c, Result& r) {
    // All or nothing: a refused action leaves the ledger untouched.
    Ledger next = l;
    Result out = r;
    Session ses = s;
    for (const std::string& a : Split(list, ';')) {
        const size_t colon = a.find(':');
        const std::string verb = a.substr(0, colon);
        const std::string arg = colon == std::string::npos ? "" : Trim(a.substr(colon + 1));
        if (verb == "accept") {
            const Quest* q = c.FindQuest(arg);
            if (!q || q->giver != npc.id || !Available(next, *q, who)) {
                r.ok = false; r.message = "That quest is not available."; return false;
            }
            next.quests[q->id] = {QuestState::Active, std::vector<int>(q->goals.size(), 0)};
            out.message = "Accepted: " + q->title;
        } else if (verb == "turnin") {
            const Quest* q = c.FindQuest(arg);
            if (!q || q->turnin != npc.id || !Ready(next, *q)) {
                r.ok = false; r.message = "That quest is not finished."; return false;
            }
            TurnIn(*q, next, out);
        } else if (verb == "shop") {
            const Catalog* k = c.FindCatalog(arg.empty() ? npc.catalog : arg);
            if (!k) { r.ok = false; r.message = "The shop is closed."; return false; }
            ses.shop = k->id;
        } else if (verb == "travel" || verb == "teleport") {
            const Route* t = c.FindRoute(arg);
            if (!t || std::find(npc.routes.begin(), npc.routes.end(), arg) == npc.routes.end() ||
                !CheckAll(t->cond, next, who, c)) {
                r.ok = false; r.message = "That route is not open to you."; return false;
            }
            if (next.money < t->price) {
                r.ok = false; r.message = "You need " + Money(t->price) + "."; return false;
            }
            next.Pay(-t->price);
            // A flight cannot cross worlds: it becomes a portal.
            const bool fly = verb == "travel" && t->kind == "flight" && t->world == who.world;
            out.travel = {fly ? "flight" : "portal", t->world, t->pos, t->speed, t->altitude};
        } else if (verb == "event") {
            out.events.push_back(arg);
        } else if (verb == "join") {
            next.faction = arg;
            out.message = "You joined the " + arg + ".";
        } else if (verb == "rep") {
            const size_t sign = arg.find_first_of("+-");
            if (sign != std::string::npos) next.rep[arg.substr(0, sign)] += ToInt(arg.substr(sign));
        }
    }
    l = next; r = out; s = ses;
    return true;
}

inline Result Apply(const Request& q, Session& s, Ledger& l, ShopState& shops,
                    const Who& who, const Content& c, const Pos* npcAt = nullptr) {
    Result r;
    auto fail = [&](const char* why) { r.ok = false; r.message = why; return r; };
    auto itemTitle = [](const std::string& n) { const ItemInfo i = Item(n); return i.known ? i.title : n; };

    if (q.op == Op::Sync) return r;
    if (q.op == Op::Close) { s.Close(); return r; }
    if (q.op == Op::Abandon) {
        const Quest* quest = c.FindQuest(q.arg);
        if (!quest || l.State(q.arg) != QuestState::Active) return fail("You are not on that quest.");
        l.quests.erase(q.arg);
        for (const Goal& g : quest->goals)                  // quest items go with it
            if (g.kind == GoalKind::Collect && Item(g.target).quest) l.items.erase(g.target);
        r.message = "Abandoned: " + quest->title;
        return r;
    }
    if (q.op == Op::Consume) {                              // can only ever remove
        l.Give(q.arg, -std::clamp(q.qty, 0, l.Item(q.arg)));
        return r;
    }

    const Character* npc = c.FindCharacter(q.npc);
    if (!npc) return fail("Nobody there.");
    const Pos at = npcAt ? *npcAt : npc->pos;               // patrollers move
    const float wander = npc->patrol.empty() ? 1.5f : 24.0f;
    if (!InReach(*npc, who, at, npcAt ? 2.0f : wander)) return fail("Too far away.");

    if (q.op == Op::Talk) {
        s.Close();
        s.npc = npc->id;
        s.node = npc->dialogue;
        // "Talk to X" goals.
        for (auto& [id, prog] : l.quests) {
            const Quest* quest = c.FindQuest(id);
            if (!quest || prog.state != QuestState::Active) continue;
            prog.counts.resize(quest->goals.size(), 0);
            for (size_t i = 0; i < quest->goals.size(); i++)
                if (quest->goals[i].kind == GoalKind::Talk && quest->goals[i].target == npc->id)
                    prog.counts[i] = quest->goals[i].count;
        }
        return r;
    }
    if (s.npc != npc->id) return fail("Speak to them first.");

    if (q.op == Op::Choose) {
        const Node* node = c.FindNode(s.node);
        if (!node || q.index < 0 || q.index >= (int)node->choices.size()) return fail("Nothing to say.");
        const Choice& ch = node->choices[(size_t)q.index];
        if (!CheckAll(ch.cond, l, who, c)) return fail("Not possible right now.");
        if (!RunActions(ch.actions, *npc, s, l, who, c, r)) return r;
        s.node = ch.next;
        if (!r.travel.kind.empty()) s.Close();
        return r;
    }

    const Catalog* k = c.FindCatalog(s.shop);
    if (!k) return fail("No trade window is open.");

    if (q.op == Op::Buy) {
        if (q.index < 0 || q.index >= (int)k->entries.size()) return fail("Not for sale.");
        const StockEntry& e = k->entries[(size_t)q.index];
        const ItemInfo info = Item(e.item);
        const int qty = std::clamp(q.qty, 1, 99);
        if (!info.known) return fail("Not for sale.");
        if (who.level < e.level) return fail("Your level is too low.");
        const int left = shops.Left(*k, q.index, who.now);
        if (left >= 0 && left < qty) return fail("Sold out - it restocks in a while.");
        const long long cost = (long long)e.price * qty;
        if (cost > l.money) return fail("You cannot afford that.");
        if (l.Item(e.item) + qty > info.maxStack * 8) return fail("You cannot carry more.");
        l.Pay(-(int)cost);
        l.Give(e.item, qty);
        shops.Take(*k, q.index, qty, who.now);
        r.message = "Bought " + info.title + " for " + Money((int)cost);
        return r;
    }

    auto sell = [&](const std::string& item, int qty) {
        const int price = SellPrice(*k, item);
        qty = std::min(qty, l.Item(item));
        if (price <= 0 || qty <= 0) return 0;
        l.Give(item, -qty);
        l.Pay(price * qty);
        l.buyback.insert(l.buyback.begin(), {item, qty, price});
        if (l.buyback.size() > kBuybackSlots) l.buyback.resize(kBuybackSlots);
        return price * qty;
    };
    if (q.op == Op::Sell) {
        const int got = sell(q.arg, std::max(1, q.qty));
        if (got <= 0) return fail("I will not buy that.");
        r.message = "Sold " + itemTitle(q.arg) + " for " + Money(got);
        return r;
    }
    if (q.op == Op::SellJunk) {
        std::vector<std::pair<std::string, int>> junk;
        for (const auto& [n, v] : l.items)
            if (Item(n).sellPrice > 0) junk.push_back({n, v});
        int got = 0;
        for (const auto& [n, v] : junk) got += sell(n, v);
        if (got <= 0) return fail("You carry no junk.");
        r.message = "Sold your junk for " + Money(got);
        return r;
    }
    if (q.op == Op::Buyback) {
        if (q.index < 0 || q.index >= (int)l.buyback.size()) return fail("Already gone.");
        const Sold sold = l.buyback[(size_t)q.index];
        const long long cost = (long long)sold.price * sold.count;
        if (cost > l.money) return fail("You cannot afford that.");
        l.Pay(-(int)cost);
        l.Give(sold.item, sold.count);
        l.buyback.erase(l.buyback.begin() + q.index);
        r.message = "Bought back " + itemTitle(sold.item);
        return r;
    }
    return fail("Unknown request.");
}

// --- Kills and loot ----------------------------------------------------------
// Kill credit and drops for one player. `roll` returns 0..99.
// Returns one line per thing that changed (for the message log).
inline std::vector<std::string> OnKill(const std::string& monster, Ledger& l, const Content& c,
                                       int (*roll)(), const std::string& world = std::string(),
                                       float ox = 0.0f, float oy = 0.0f) {
    std::vector<std::string> log;
    for (auto& [id, prog] : l.quests) {
        const Quest* q = c.FindQuest(id);
        if (!q || prog.state != QuestState::Active) continue;
        prog.counts.resize(q->goals.size(), 0);
        for (size_t i = 0; i < q->goals.size(); i++) {
            const Goal& g = q->goals[i];
            if (g.kind != GoalKind::Kill || g.target != monster || prog.counts[i] >= g.count) continue;
            prog.counts[i]++;
            log.push_back(g.text + ": " + std::to_string(prog.counts[i]) + "/" + std::to_string(g.count));
        }
    }
    for (const Loot& d : c.loot) {
        if (d.source != monster || !d.Here(world, ox, oy) || !Item(d.item).known) continue;
        int need = -1;                                  // -1: ordinary junk
        const Goal* goal = nullptr;
        if (!d.quest.empty()) {
            const Quest* q = c.FindQuest(d.quest);
            if (!q || l.State(d.quest) != QuestState::Active) continue;
            for (const Goal& g : q->goals)
                if (g.kind == GoalKind::Collect && g.target == d.item) goal = &g;
            if (!goal) continue;
            need = goal->count - l.Item(d.item);
            if (need <= 0) continue;                    // satisfied: drops stop
        }
        if (roll() >= (int)d.chance) continue;
        int n = d.min + (d.max > d.min ? roll() % (d.max - d.min + 1) : 0);
        if (need >= 0) n = std::min(n, need);
        l.Give(d.item, n);
        if (goal)
            log.push_back(goal->text + ": " + std::to_string(l.Item(d.item)) + "/" + std::to_string(goal->count));
        else
            log.push_back("Looted " + Item(d.item).title + (n > 1 ? " x" + std::to_string(n) : ""));
    }
    return log;
}
inline int RandRoll() { return std::rand() % 100; }

} // namespace rpg
} // namespace oz
