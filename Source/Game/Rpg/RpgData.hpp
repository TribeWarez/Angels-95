#pragma once
// ---------------------------------------------------------------------------
// NPC / dialogue / quest / economy content, read from .ozls defs.
// Raylib-free: the client, AngelServ and the tests all use it.
//
// Def types: character, dialogue (one node per def), quest, catalog, loot,
// route, hub. Positions are OZONE (x, y, z-up), the same numbers World.ozone
// uses; Pos::Engine* gives the Y-up engine order. See Wiki/NPC-Quests.md.
// ---------------------------------------------------------------------------
#include "../../Script/LightningEntityRegistry.hpp"
#include <algorithm>
#include <cmath>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace oz {
namespace rpg {

// The loaded world's name, for systems that only need to know about safe hubs.
inline std::string g_currentWorld;

struct Pos {
    float x = 0, y = 0, z = 0;              // OZONE
    float Ex() const { return x; }          // engine
    float Ey() const { return z; }
    float Ez() const { return y; }
};

inline std::string Unquote(std::string s) {
    if (s.size() >= 2 && s.front() == '"' && s.back() == '"') s = s.substr(1, s.size() - 2);
    return s;
}
inline std::string Str(const EntityDef& d, const std::string& k, const std::string& def = "") {
    auto it = d.stats.strings.find(k);
    return it == d.stats.strings.end() ? def : Unquote(it->second);
}
inline float Num(const EntityDef& d, const std::string& k, float def = 0.0f) {
    auto it = d.stats.floats.find(k);
    return it == d.stats.floats.end() ? def : it->second;
}
inline bool Vec(const EntityDef& d, const std::string& k, Pos& out) {
    auto it = d.stats.vec3s.find(k);
    if (it == d.stats.vec3s.end()) return false;
    out = {it->second[0], it->second[1], it->second[2]};
    return true;
}
inline std::string Trim(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    return s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
}
inline std::vector<std::string> Split(const std::string& s, char sep) {
    std::vector<std::string> out;
    std::stringstream ss(s);
    std::string part;
    while (std::getline(ss, part, sep)) {
        part = Trim(part);
        if (!part.empty()) out.push_back(part);
    }
    return out;
}
inline int ToInt(const std::string& s, int def = 0) {
    try { return std::stoi(s); } catch (...) { return def; }
}

// --- Money: one copper integer, shown as gold / silver / copper ---------------
inline std::string Money(int copper) {
    const int g = copper / 10000, s = (copper / 100) % 100, c = copper % 100;
    std::string out;
    if (g) out += std::to_string(g) + "g ";
    if (g || s) out += std::to_string(s) + "s ";
    return out + std::to_string(c) + "c";
}

// --- Characters ----------------------------------------------------------------
enum class Role { Talk, Quest, Merchant, Transport };

struct Character {
    std::string id, name, title, world, model, texture, dialogue, greeting, greetSound, catalog;
    std::vector<std::string> routes, quests;   // quests this NPC hands out
    Role role = Role::Talk;
    Pos pos;
    float yaw = 0, height = 3.0f, headHeight = 3.0f, talkRadius = 5.0f, lookRadius = 14.0f, greetRadius = 10.0f;
    std::vector<Pos> patrol;
    float patrolSpeed = 1.4f, patrolWait = 4.0f;
    int tint[3] = {255, 255, 255};
};

struct Choice {
    std::string text, next, cond, actions;
    int index = 0;                             // authored number (choiceN)
};
struct Node {
    std::string id, text, voice, cue;
    std::vector<Choice> choices;
};

enum class GoalKind { Kill, Collect, Talk };
struct Goal {
    GoalKind kind = GoalKind::Kill;
    std::string target, text;
    int count = 1;
};
struct ItemCount { std::string item; int count = 1; };
struct Quest {
    std::string id, title, description, giver, turnin, requires_, faction, repFaction;
    int level = 1, xp = 0, money = 0, repGain = 0;
    bool repeatable = false;
    std::vector<Goal> goals;
    std::vector<ItemCount> rewards;
};

struct StockEntry {
    std::string item;
    int price = 0, stock = -1, level = 1;      // stock < 0: unlimited
    float restock = 300.0f;                    // seconds per full restock
};
struct Catalog {
    std::string id, title;
    float sellRate = 0.25f;
    std::vector<StockEntry> entries;
};

struct Loot {
    std::string source, item, quest;           // quest set: only while it is needed
    float chance = 100.0f;
    int min = 1, max = 1;
    std::string world;                         // empty: any world
    float x = 0, y = 0, radius = 0;            // radius > 0: only for kills inside this circle

    bool Here(const std::string& w, float ox, float oy) const {
        if (!world.empty() && world != w) return false;
        return radius <= 0 || std::hypot(ox - x, oy - y) <= radius;
    }
};

// A herb or essence that can be picked by hand, at one of several spots.
struct Gather {
    std::string id, item, world;
    float respawn = 180.0f;                    // seconds until a spot grows back
    int min = 1, max = 1;
    std::vector<Pos> spots;
};

struct Route {
    std::string id, title, kind, world;        // kind: flight | portal
    Pos pos;
    int price = 0;
    float speed = 45.0f, altitude = 35.0f;
    std::string cond;
};

struct Hub {
    std::string id, title, world;
    Pos pos;
    float radius = 30.0f;
};

struct Content {
    std::map<std::string, Character> characters;
    std::map<std::string, Node> nodes;
    std::map<std::string, Quest> quests;
    std::map<std::string, Catalog> catalogs;
    std::map<std::string, Route> routes;
    std::vector<Loot> loot;
    std::vector<Hub> hubs;
    std::map<std::string, Gather> gathers;

    template <class M> static const typename M::mapped_type* In(const M& m, const std::string& k) {
        auto it = m.find(k);
        return it == m.end() ? nullptr : &it->second;
    }
    const Character* FindCharacter(const std::string& k) const { return In(characters, k); }
    const Node* FindNode(const std::string& k) const { return In(nodes, k); }
    const Quest* FindQuest(const std::string& k) const { return In(quests, k); }
    const Catalog* FindCatalog(const std::string& k) const { return In(catalogs, k); }
    const Route* FindRoute(const std::string& k) const { return In(routes, k); }
    const Gather* FindGather(const std::string& k) const { return In(gathers, k); }

    const Hub* HubAt(const std::string& world, float ex, float ez) const {
        for (const Hub& h : hubs)
            if (h.world == world && std::hypot(ex - h.pos.Ex(), ez - h.pos.Ez()) <= h.radius)
                return &h;
        return nullptr;
    }
};

// "HealthVial price=25 stock=5 restock=300 level=1"
inline StockEntry ParseStock(const std::string& line) {
    StockEntry e;
    std::istringstream ss(line);
    ss >> e.item;
    std::string kv;
    while (ss >> kv) {
        const size_t eq = kv.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = kv.substr(0, eq), v = kv.substr(eq + 1);
        if (k == "price") e.price = std::max(0, ToInt(v));
        else if (k == "stock") e.stock = ToInt(v, -1);
        else if (k == "level") e.level = ToInt(v, 1);
        else if (k == "restock") e.restock = (float)std::max(1, ToInt(v, 300));
    }
    return e;
}

// "kill Walker 6"
inline Goal ParseGoal(const std::string& line) {
    Goal g;
    std::istringstream ss(line);
    std::string kind;
    ss >> kind >> g.target >> g.count;
    g.kind = kind == "collect" ? GoalKind::Collect : kind == "talk" ? GoalKind::Talk : GoalKind::Kill;
    g.count = std::max(1, g.count);
    return g;
}

inline Content LoadContent(const LightningEntityRegistry& reg) {
    Content c;
    std::vector<const EntityDef*> defs;
    auto each = [&](EntityType t) -> std::vector<const EntityDef*>& {
        defs.clear();
        reg.FindByType(t, defs);
        // Abstract bases only exist to be extended.
        defs.erase(std::remove_if(defs.begin(), defs.end(),
                                  [](const EntityDef* d) { return d->isAbstract; }),
                   defs.end());
        std::sort(defs.begin(), defs.end(),
                  [](const EntityDef* a, const EntityDef* b) { return a->name < b->name; });
        return defs;
    };

    for (const EntityDef* d : each(EntityType::CHARACTER)) {
        Character n;
        n.id = d->name;
        n.name = d->title.empty() ? d->name : d->title;
        n.title = d->description;
        const std::string role = Str(*d, "role");
        n.role = role == "quest" ? Role::Quest : role == "merchant" ? Role::Merchant
               : role == "transport" ? Role::Transport : Role::Talk;
        n.world = Str(*d, "world");
        Vec(*d, "pos", n.pos);
        n.yaw = Num(*d, "yaw");
        n.model = Str(*d, "model");
        n.texture = Str(*d, "texture");
        n.height = Num(*d, "height", 3.0f);
        n.headHeight = Num(*d, "head_height", n.height);   // below height when a prop sticks up
        n.dialogue = Str(*d, "dialogue");
        n.greeting = Str(*d, "greeting");
        n.greetSound = Str(*d, "greet_sound");
        n.catalog = Str(*d, "catalog");
        n.talkRadius = Num(*d, "talk_radius", 5.0f);
        n.lookRadius = Num(*d, "look_radius", 14.0f);
        n.greetRadius = Num(*d, "greet_radius", 10.0f);
        n.patrolSpeed = Num(*d, "patrol_speed", 1.4f);
        n.patrolWait = Num(*d, "patrol_wait", 4.0f);
        for (int i = 1; i <= 8; i++) {
            Pos p;
            if (Vec(*d, "patrol" + std::to_string(i), p)) n.patrol.push_back(p);
        }
        for (const std::string& r : Split(Str(*d, "routes"), ',')) n.routes.push_back(r);
        auto tint = d->stats.vec3s.find("tint");
        if (tint != d->stats.vec3s.end())
            for (int i = 0; i < 3; i++) n.tint[i] = (int)(tint->second[i] <= 1.0f ? tint->second[i] * 255 : tint->second[i]);
        c.characters[n.id] = std::move(n);
    }

    for (const EntityDef* d : each(EntityType::DIALOGUE)) {
        Node n;
        n.id = d->name;
        n.text = Str(*d, "text");
        n.voice = Str(*d, "voice");
        n.cue = Str(*d, "cue");
        for (int i = 1; i <= 12; i++) {
            const std::string s = std::to_string(i);
            const std::string text = Str(*d, "choice" + s);
            if (text.empty()) continue;
            n.choices.push_back({text, Str(*d, "next" + s), Str(*d, "if" + s), Str(*d, "do" + s), i});
        }
        c.nodes[n.id] = std::move(n);
    }

    for (const EntityDef* d : each(EntityType::QUEST)) {
        Quest q;
        q.id = d->name;
        q.title = d->title.empty() ? d->name : d->title;
        q.description = d->description;
        q.giver = Str(*d, "giver");
        q.turnin = Str(*d, "turnin", q.giver);
        q.requires_ = Str(*d, "requires");
        q.faction = Str(*d, "faction");
        q.level = (int)Num(*d, "level", 1);
        q.xp = (int)Num(*d, "reward_xp");
        q.money = (int)Num(*d, "reward_money");
        q.repGain = (int)Num(*d, "reward_rep");
        q.repFaction = Str(*d, "reward_faction", "rangers");
        q.repeatable = Num(*d, "repeatable") != 0;
        for (int i = 1; i <= 6; i++) {
            const std::string s = std::to_string(i);
            const std::string line = Str(*d, "goal" + s);
            if (line.empty()) continue;
            Goal g = ParseGoal(line);
            g.text = Str(*d, "goal" + s + "_text", g.target);
            q.goals.push_back(g);
        }
        for (int i = 1; i <= 4; i++) {
            std::istringstream ss(Str(*d, "reward_item" + std::to_string(i)));
            ItemCount ic;
            if (!(ss >> ic.item)) continue;
            ss >> ic.count;
            ic.count = std::max(1, ic.count);
            q.rewards.push_back(ic);
        }
        c.quests[q.id] = std::move(q);
    }
    for (auto& [id, q] : c.quests) {
        auto it = c.characters.find(q.giver);
        if (it != c.characters.end()) it->second.quests.push_back(id);
    }

    for (const EntityDef* d : each(EntityType::CATALOG)) {
        Catalog k;
        k.id = d->name;
        k.title = d->title.empty() ? d->name : d->title;
        k.sellRate = std::clamp(Num(*d, "sell_rate", 0.25f), 0.0f, 1.0f);
        for (int i = 1; i <= 24; i++) {
            const std::string line = Str(*d, "item" + std::to_string(i));
            if (!line.empty()) k.entries.push_back(ParseStock(line));
        }
        c.catalogs[k.id] = std::move(k);
    }

    for (const EntityDef* d : each(EntityType::LOOT)) {
        Loot l;
        l.source = Str(*d, "source");
        l.item = Str(*d, "item");
        l.quest = Str(*d, "quest");
        l.chance = Num(*d, "chance", 100.0f);
        l.min = std::max(1, (int)Num(*d, "min", 1));
        l.max = std::max(l.min, (int)Num(*d, "max", (float)l.min));
        l.world = Str(*d, "world");
        std::istringstream area(Str(*d, "area"));       // "x y radius", OZONE
        area >> l.x >> l.y >> l.radius;
        if (!l.source.empty() && !l.item.empty()) c.loot.push_back(l);
    }

    for (const EntityDef* d : each(EntityType::GATHER)) {
        Gather g;
        g.id = d->name;
        g.item = Str(*d, "item");
        g.world = Str(*d, "world");
        g.respawn = std::max(1.0f, Num(*d, "respawn", 180.0f));
        g.min = std::max(1, (int)Num(*d, "min", 1));
        g.max = std::max(g.min, (int)Num(*d, "max", (float)g.min));
        for (int i = 1; i <= 16; i++) {                 // spotN = "x y z", OZONE
            std::istringstream ss(Str(*d, "spot" + std::to_string(i)));
            Pos p;
            if (ss >> p.x >> p.y >> p.z) g.spots.push_back(p);
        }
        if (!g.item.empty() && !g.spots.empty()) c.gathers[g.id] = std::move(g);
    }

    for (const EntityDef* d : each(EntityType::ROUTE)) {
        Route r;
        r.id = d->name;
        r.title = d->title.empty() ? d->name : d->title;
        r.kind = Str(*d, "kind", "portal");
        r.world = Str(*d, "world");
        Vec(*d, "pos", r.pos);
        r.price = std::max(0, (int)Num(*d, "price"));
        r.speed = std::max(5.0f, Num(*d, "speed", 45.0f));
        r.altitude = Num(*d, "altitude", 35.0f);
        r.cond = Str(*d, "condition");
        c.routes[r.id] = std::move(r);
    }

    for (const EntityDef* d : each(EntityType::HUB)) {
        Hub h;
        h.id = d->name;
        h.title = d->title.empty() ? d->name : d->title;
        h.world = Str(*d, "world");
        Vec(*d, "pos", h.pos);
        h.radius = Num(*d, "radius", 30.0f);
        c.hubs.push_back(h);
    }
    return c;
}

// The live content, rebuilt whenever a def file is (re)loaded.
inline const Content& Data() {
    static Content c;
    static uint32_t revision = 0;
    const auto& reg = LightningEntityRegistry::Instance();
    if (revision != reg.Revision()) {
        revision = reg.Revision();
        c = LoadContent(reg);
    }
    return c;
}

} // namespace rpg
} // namespace oz
