#pragma once
// ---------------------------------------------------------------------------
// Armor and gear: pieces, stats, set bonuses and balance caps.
//
// Raylib-free so the client, the dedicated server and the tests use the same
// numbers. The numbers themselves live in .ozls (GameData/Global/Defs and
// the piece defs): pieces extend "GearPiece", level items "CarriedItem", set
// thresholds "SetBonus", caps "GearRules". This header only reads them.
// All percentages are whole percent (18 = 18%).
// ---------------------------------------------------------------------------
#include "EquipSlots.hpp"
#include <algorithm>
#include <cstring>
#include <deque>
#include <string>
#include <vector>
#include "../Script/LightningEntityRegistry.hpp"

namespace oz { namespace gear {

struct Stats {
    float armor = 0, armorPct = 0, maxHp = 0, mana = 0, energy = 0;
    float xp = 0, loot = 0, pierce = 0, critChance = 0, critDmg = 0;
    float attackSpeed = 0, moveSpeed = 0, dodge = 0, cooldown = 0, knockback = 0;
    int pouch = 0;
};

inline void Add(Stats& a, const Stats& b) {
    a.armor += b.armor; a.armorPct += b.armorPct; a.maxHp += b.maxHp; a.mana += b.mana;
    a.energy += b.energy; a.xp += b.xp; a.loot += b.loot; a.pierce += b.pierce;
    a.critChance += b.critChance; a.critDmg += b.critDmg; a.attackSpeed += b.attackSpeed;
    a.moveSpeed += b.moveSpeed; a.dodge += b.dodge; a.cooldown += b.cooldown;
    a.knockback += b.knockback; a.pouch += b.pouch;
}

// Balance caps. Defaults apply only until a "GearRules" def is found.
struct Rules {
    float pierceCap = 100, moveCap = 1000, lootCap = 1000, dodgeCap = 100;
    float critMultiplier = 1.5f, vialSeconds = 300.0f;
    int maxPouch = 6;
};
// Backpack cells are a fixed array, so this is the engine's own ceiling.
constexpr int kMaxPouch = 6;

struct Piece {
    int id;              // gear_id
    int tier;
    EquipSlotType slot;
    const char* def;     // entity def name
    Stats s;
};

// Non-wearable level items. `tier` is the level.
struct Utility {
    int id; int tier; const char* def; const char* name; const char* desc; bool usable;
    float vialXp, vialMove, vialAttack;
};

// `value` / `seconds` / `cooldown` / `every` tune the named effect; `label` names it.
struct SetBonus {
    int tier; int pieces; Stats s; std::string effect; std::string title;
    float value, seconds, cooldown; int every; std::string label;
};

struct Tables {
    Rules rules;
    std::vector<Piece> pieces;
    std::vector<Utility> utility;
    std::vector<SetBonus> bonuses;
    std::deque<std::string> text;   // stable storage for the char* above; only grows
    uint32_t revision = 0;
};

// The engine slot named by an `equip_slot` string, or NONE.
inline EquipSlotType SlotFromName(const std::string& n) {
    static const char* const k[EQUIP_SLOT_COUNT] = {
        "armor", "jewelry1", "jewelry2", "helmet", "boots", "legs", "accessory1", "accessory2"};
    for (int i = 0; i < EQUIP_SLOT_COUNT; i++) if (n == k[i]) return (EquipSlotType)i;
    return EquipSlotType::NONE;
}

inline float Num(const EntityDef& d, const char* key, float def = 0.0f) {
    auto it = d.stats.floats.find(key);
    return it == d.stats.floats.end() ? def : it->second;
}
inline std::string Str(const EntityDef& d, const char* key) {
    auto it = d.stats.strings.find(key);
    if (it == d.stats.strings.end()) return std::string();
    // The stats parser keeps the quotes of `key = "value"`.
    std::string v = it->second;
    if (v.size() >= 2 && v.front() == '"' && v.back() == '"') v = v.substr(1, v.size() - 2);
    return v;
}
inline Stats BonusStats(const EntityDef& d) {
    Stats s;
    s.armor = Num(d, "bonus_armor");             s.armorPct = Num(d, "bonus_armor_pct");
    s.maxHp = Num(d, "bonus_max_hp");            s.mana = Num(d, "bonus_mana");
    s.energy = Num(d, "bonus_energy");           s.xp = Num(d, "bonus_xp");
    s.loot = Num(d, "bonus_loot");               s.pierce = Num(d, "bonus_pierce");
    s.critChance = Num(d, "bonus_crit_chance");  s.critDmg = Num(d, "bonus_crit_dmg");
    s.attackSpeed = Num(d, "bonus_attack_speed"); s.moveSpeed = Num(d, "bonus_move_speed");
    s.dodge = Num(d, "bonus_dodge");             s.cooldown = Num(d, "bonus_cooldown");
    s.knockback = Num(d, "bonus_knockback");     s.pouch = (int)Num(d, "bonus_pouch");
    return s;
}

// Rebuilt whenever the registry changes (startup, world load, editor reload).
// Pointers returned by the Find functions are for immediate use.
inline const Tables& Data() {
    static Tables t;
    auto& reg = LightningEntityRegistry::Instance();
    if (t.revision == reg.Revision()) return t;
    t.revision = reg.Revision();
    t.pieces.clear(); t.utility.clear(); t.bonuses.clear(); t.rules = Rules{};
    auto keep = [&](const std::string& v) {
        for (const auto& e : t.text) if (e == v) return e.c_str();
        t.text.push_back(v);
        return (const char*)t.text.back().c_str();
    };
    if (const EntityDef* r = reg.Find("GearRules")) {
        t.rules.pierceCap = Num(*r, "pierce_cap", t.rules.pierceCap);
        t.rules.moveCap = Num(*r, "move_cap", t.rules.moveCap);
        t.rules.lootCap = Num(*r, "loot_cap", t.rules.lootCap);
        t.rules.dodgeCap = Num(*r, "dodge_cap", t.rules.dodgeCap);
        t.rules.critMultiplier = Num(*r, "crit_multiplier", t.rules.critMultiplier);
        t.rules.vialSeconds = Num(*r, "vial_seconds", t.rules.vialSeconds);
        t.rules.maxPouch = std::min(kMaxPouch, (int)Num(*r, "max_pouch", (float)kMaxPouch));
    }
    std::vector<const EntityDef*> defs;
    reg.FindDerived("GearPiece", defs);
    for (const EntityDef* d : defs) {
        const int id = (int)Num(*d, "gear_id");
        const EquipSlotType slot = SlotFromName(Str(*d, "equip_slot"));
        if (id <= 0 || slot == EquipSlotType::NONE) continue;
        t.pieces.push_back({id, (int)Num(*d, "tier", 1), slot, keep(d->name), BonusStats(*d)});
    }
    reg.FindDerived("CarriedItem", defs);
    for (const EntityDef* d : defs) {
        const int id = (int)Num(*d, "item_id");
        if (id <= 0) continue;
        t.utility.push_back({id, (int)Num(*d, "tier"), keep(d->name),
                             keep(d->title.empty() ? d->name : d->title), keep(d->description),
                             Num(*d, "usable") != 0, Num(*d, "vial_xp"), Num(*d, "vial_move"),
                             Num(*d, "vial_attack")});
    }
    reg.FindDerived("SetBonus", defs);
    for (const EntityDef* d : defs)
        t.bonuses.push_back({(int)Num(*d, "tier"), (int)Num(*d, "pieces"), BonusStats(*d),
                             Str(*d, "effect"), d->title,
                             Num(*d, "effect_value"), Num(*d, "effect_seconds"), Num(*d, "effect_cooldown"),
                             (int)Num(*d, "effect_every"), Str(*d, "effect_title")});
    return t;
}

inline const Piece* Find(int id) {
    for (const Piece& p : Data().pieces) if (p.id == id) return &p;
    return nullptr;
}
inline const Piece* FindByDef(const char* def) {
    if (def) for (const Piece& p : Data().pieces) if (std::strcmp(p.def, def) == 0) return &p;
    return nullptr;
}

inline const char* SetName(int tier) {
    for (const SetBonus& b : Data().bonuses) if (b.tier == tier) return b.title.c_str();
    return "";
}

inline const Utility* FindUtility(int id) {
    for (const Utility& u : Data().utility) if (u.id == id) return &u;
    return nullptr;
}
inline const Utility* FindUtilityByDef(const char* def) {
    if (def) for (const Utility& u : Data().utility) if (std::strcmp(u.def, def) == 0) return &u;
    return nullptr;
}
// Def name of any item from this table ("" for unknown ids).
inline const char* DefName(int id) {
    if (const Piece* p = Find(id)) return p->def;
    if (const Utility* u = FindUtility(id)) return u->def;
    return "";
}

struct VialBuff { float xp, move, attack; };
inline VialBuff Vial(int tier) {
    for (const Utility& u : Data().utility)
        if (u.usable && u.tier == tier) return {u.vialXp, u.vialMove, u.vialAttack};
    return {0, 0, 0};
}

constexpr int kTiers = 8;                // tiers 1..7

struct Totals {
    Stats s;                        // pieces + set bonuses, capped
    int setCount[kTiers] = {};           // by tier
    // Set effects, tuned by the SetBonus def that grants them.
    bool bastion = false;           // attack speed for a while when hit
    bool breacher = false;          // crits shred armor
    bool overcharge = false;        // every Nth hit adds true damage
    float bastionSpeed = 0, bastionSeconds = 0, bastionCooldown = 0;
    float shredPct = 0, shredSeconds = 0;
    float shockPct = 0; int shockEvery = 3;
};

// `ids` = the worn item id per equipment slot (anything unknown is ignored).
inline Totals Compute(const int* ids, int n = EQUIP_SLOT_COUNT) {
    const Tables& data = Data();
    const Rules& r = data.rules;
    Totals t;
    for (int i = 0; i < n; i++)
        if (const Piece* p = Find(ids[i])) {
            Add(t.s, p->s);
            if (p->tier >= 0 && p->tier < kTiers) t.setCount[p->tier]++;
        }
    Stats& s = t.s;
    for (const SetBonus& b : data.bonuses) {
        if (b.tier < 0 || b.tier >= kTiers || b.pieces <= 0 || t.setCount[b.tier] < b.pieces) continue;
        Add(s, b.s);
        if (b.effect == "bastion") {
            t.bastion = true;
            t.bastionSpeed = b.value; t.bastionSeconds = b.seconds; t.bastionCooldown = b.cooldown;
        } else if (b.effect == "breacher") {
            t.breacher = true;
            t.shredPct = b.value; t.shredSeconds = b.seconds;
        } else if (b.effect == "overcharge") {
            t.overcharge = true;
            t.shockPct = b.value; t.shockEvery = std::max(1, b.every);
        }
    }
    s.pierce = std::min(s.pierce, r.pierceCap);
    s.moveSpeed = std::min(s.moveSpeed, r.moveCap);
    s.loot = std::min(s.loot, r.lootCap);
    s.dodge = std::min(s.dodge, r.dodgeCap);
    s.pouch = std::min(s.pouch, r.maxPouch);
    return t;
}

// Defense score for oz::MitigateDamage. `legacy` is the flat `defense` stat of
// non-tiered armor; `piercePct` and `shredPct` belong to the attacker.
inline float Defense(const Totals& t, float legacy, float piercePct = 0, float shredPct = 0) {
    const float d = (legacy + t.s.armor) * (1.0f + t.s.armorPct / 100.0f);
    return d * (1.0f - std::min(piercePct, Data().rules.pierceCap) / 100.0f) * (1.0f - shredPct / 100.0f);
}

// Outgoing damage with crit and the Overcharged Core. `roll` is 0..99;
// `hitCounter` persists per attacker. Flags report what happened.
struct Hit { float damage; bool crit; bool shock; };
inline Hit Attack(const Totals& t, float damage, float roll, int& hitCounter) {
    Hit h{damage, false, false};
    if (roll < t.s.critChance) {
        h.crit = true;
        h.damage *= Data().rules.critMultiplier + t.s.critDmg / 100.0f;
    }
    if (t.overcharge && ++hitCounter >= t.shockEvery) {
        hitCounter = 0;
        h.shock = true;
        h.damage += damage * t.shockPct / 100.0f;
    }
    return h;
}

inline float SpeedUp(float seconds, float percent) { return seconds / (1.0f + percent / 100.0f); }

}} // namespace oz::gear
