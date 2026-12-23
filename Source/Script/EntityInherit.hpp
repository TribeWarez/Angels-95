#pragma once
// ---------------------------------------------------------------------------
// EntityInherit - `.ozls` def inheritance (`extends`).
//
// Raylib-free. The registry keeps the defs exactly as authored and publishes
// the merged result: a child has every base field it did not author itself.
//   * text fields   - child wins when non-empty
//   * stats         - merged per key; a child key replaces the base key
//   * actions       - merged per name; variants merged per name
//   * abstract, name, type, sourcePath - always the child's own
// Base lookup prefers a def from the child's own world, then a global one; the
// last match wins. A missing base or a cycle is reported and the child is used
// as far as the chain could be followed.
// ---------------------------------------------------------------------------
#include "LightningEntityDef.hpp"
#include <cstdio>
#include <functional>
#include <set>
#include <string>
#include <vector>

namespace ozls {

inline EntityDef Merge(const EntityDef& base, const EntityDef& child) {
    EntityDef out = child;
    auto text = [&](std::string EntityDef::*m) { if ((out.*m).empty()) out.*m = base.*m; };
    for (auto m : {&EntityDef::mesh, &EntityDef::texture, &EntityDef::icon, &EntityDef::skybox,
                   &EntityDef::music, &EntityDef::meshType, &EntityDef::animIdle,
                   &EntityDef::animPatrol, &EntityDef::animChase, &EntityDef::animReturn,
                   &EntityDef::animDeath, &EntityDef::title, &EntityDef::description})
        text(m);
    if (!child.hasAnimSpeed)     { out.animSpeed = base.animSpeed;         out.hasAnimSpeed = base.hasAnimSpeed; }
    if (!child.hasMovementSpeed) { out.movementSpeed = base.movementSpeed; out.hasMovementSpeed = base.hasMovementSpeed; }

    // A key lives in exactly one of the three maps; the child's kind wins.
    auto authored = [&](const std::string& k) {
        return child.stats.floats.count(k) || child.stats.strings.count(k) || child.stats.vec3s.count(k);
    };
    for (const auto& kv : base.stats.floats)  if (!authored(kv.first)) out.stats.floats[kv.first] = kv.second;
    for (const auto& kv : base.stats.strings) if (!authored(kv.first)) out.stats.strings[kv.first] = kv.second;
    for (const auto& kv : base.stats.vec3s)
        if (!authored(kv.first))
            for (int i = 0; i < 3; i++) out.stats.vec3s[kv.first][i] = kv.second[i];

    for (const auto& a : base.actions) {
        bool have = false;
        for (const auto& c : child.actions) have = have || c.name == a.name;
        if (!have) out.actions.push_back(a);
    }
    for (const auto& v : base.variants) {
        bool have = false;
        for (const auto& c : child.variants) have = have || c.name == v.name;
        if (!have) out.variants.push_back(v);
    }
    return out;
}

// `worldOf` names the world a def belongs to ("" = global).
inline std::vector<EntityDef> ResolveAll(const std::vector<EntityDef>& raw,
        const std::function<std::string(const EntityDef&)>& worldOf) {
    auto findBase = [&](const EntityDef& child) -> const EntityDef* {
        const std::string mine = worldOf(child);
        const EntityDef *local = nullptr, *global = nullptr;
        for (const auto& d : raw) {
            if (d.name != child.parent || &d == &child) continue;
            const std::string w = worldOf(d);
            if (w.empty()) global = &d;
            else if (w == mine) local = &d;
        }
        return local ? local : global;
    };
    std::vector<EntityDef> out;
    out.reserve(raw.size());
    for (const auto& def : raw) {
        if (def.parent.empty()) { out.push_back(def); continue; }
        std::vector<const EntityDef*> chain{&def};
        std::set<const EntityDef*> seen{&def};
        for (const EntityDef* d = &def; !d->parent.empty();) {
            const EntityDef* base = findBase(*d);
            if (!base) {
                // A def that names itself as its base ends up here too.
                std::fprintf(stderr, "[ozls] %s: '%s' extends unknown def '%s'\n",
                             d->sourcePath.c_str(), d->name.c_str(), d->parent.c_str());
                break;
            }
            if (!seen.insert(base).second) {
                std::fprintf(stderr, "[ozls] %s: '%s' has an 'extends' cycle\n",
                             def.sourcePath.c_str(), def.name.c_str());
                break;
            }
            chain.push_back(base);
            d = base;
        }
        EntityDef merged = *chain.back();
        for (int i = (int)chain.size() - 2; i >= 0; i--) merged = Merge(merged, *chain[i]);
        out.push_back(std::move(merged));
    }
    return out;
}

// True when `name` is `def` itself or one of its bases.
inline bool DerivesFrom(const std::vector<EntityDef>& defs, const EntityDef& def, const std::string& name) {
    const EntityDef* d = &def;
    for (int depth = 0; depth < 32 && d; depth++) {
        if (d->name == name) return true;
        const EntityDef* base = nullptr;
        for (const auto& o : defs) if (o.name == d->parent && &o != d) base = &o;
        d = d->parent.empty() ? nullptr : base;
    }
    return false;
}

}  // namespace ozls
