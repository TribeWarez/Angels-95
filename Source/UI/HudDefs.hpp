#pragma once
// ============================================================================
// UI/HudDefs.hpp - the HUD's data: defs extending "HudElement"
// (GameData/Tex/Engine/UI/defs). Positions, sizes, art, colours, size limits,
// the vital bars and the utility buttons are read from them; the C++ only draws.
// The numbers passed as `def` below apply when a def omits a key.
// ============================================================================
#include "raylib.h"
#include "../Script/LightningEntityRegistry.hpp"
#include <algorithm>
#include <string>
#include <vector>

namespace angelhud { namespace defs {

inline const EntityDef* Find(const char* name) { return LightningEntityRegistry::Instance().Find(name); }

inline float Num(const EntityDef* d, const char* key, float def = 0.0f) {
    if (!d) return def;
    auto it = d->stats.floats.find(key);
    return it == d->stats.floats.end() ? def : it->second;
}
inline std::string Str(const EntityDef* d, const char* key, const char* def = "") {
    if (!d) return def;
    auto it = d->stats.strings.find(key);
    if (it == d->stats.strings.end()) return def;
    std::string v = it->second;   // the stats parser keeps the quotes of `key = "value"`
    if (v.size() >= 2 && v.front() == '"' && v.back() == '"') v = v.substr(1, v.size() - 2);
    return v;
}
inline Color Rgb(const EntityDef* d, const char* key, Color def) {
    if (!d) return def;
    auto it = d->stats.vec3s.find(key);
    if (it == d->stats.vec3s.end()) return def;
    auto c = [&](int i) { return (unsigned char)std::clamp(it->second[i], 0.0f, 255.0f); };
    return {c(0), c(1), c(2), def.a};
}
// A fill window authored in the frame art's own pixels, returned normalised.
inline Rectangle Window(const EntityDef* d) {
    const float w = std::max(1.0f, Num(d, "art_width", 1)), h = std::max(1.0f, Num(d, "art_height", 1));
    return {Num(d, "fill_x") / w, Num(d, "fill_y") / h, Num(d, "fill_width", w) / w, Num(d, "fill_height", h) / h};
}

// Visible children of `base`, ordered by their `order` stat.
inline std::vector<const EntityDef*> Children(const char* base) {
    std::vector<const EntityDef*> out;
    LightningEntityRegistry::Instance().FindDerived(base, out);
    out.erase(std::remove_if(out.begin(), out.end(),
                             [](const EntityDef* d) { return Num(d, "visible", 1) == 0; }),
              out.end());
    std::stable_sort(out.begin(), out.end(), [](const EntityDef* a, const EntityDef* b) {
        return Num(a, "order") < Num(b, "order");
    });
    return out;
}
// Children() cached until the registry changes (it walks every def).
struct List {
    const char* base;
    std::vector<const EntityDef*> items;
    uint32_t revision = 0;
    const std::vector<const EntityDef*>& Get() {
        const uint32_t now = LightningEntityRegistry::Instance().Revision();
        if (now != revision) { revision = now; items = Children(base); }
        return items;
    }
};

}}  // namespace angelhud::defs
