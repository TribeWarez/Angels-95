#pragma once
// ---------------------------------------------------------------------------
// Menu/AbilityIcon.hpp - icons for `spell` and `skill` defs.
//
// The path is the def's `icon` key; without one it falls back to
// GameData/Global/Skills/<def name>.png, so a new ability only needs a PNG.
// Textures are loaded once and cached; a missing file is cached too.
// ---------------------------------------------------------------------------
#include "raylib.h"
#include "../Package/PackageAssetLoader.hpp"
#include "../Script/LightningEntityDef.hpp"
#include <string>
#include <unordered_map>

namespace angelsui {

inline Texture2D AbilityIcon(const EntityDef* d) {
    if (!d) return Texture2D{};
    static std::unordered_map<std::string, Texture2D> cache;
    auto it = cache.find(d->name);
    if (it != cache.end()) return it->second;

    std::string path = d->icon;
    if (path.size() >= 2 && path.front() == '"' && path.back() == '"')
        path = path.substr(1, path.size() - 2);
    if (path.empty()) path = "GameData/Global/Skills/" + d->name + ".png";

    Texture2D t = LoadTextureWithFallback(path.c_str());
    if (t.id > 0) {
        GenTextureMipmaps(&t);   // 256px art drawn at 24-90px
        SetTextureFilter(t, TEXTURE_FILTER_TRILINEAR);
    }
    cache.emplace(d->name, t);
    return t;
}

// Draw the icon into `box`. Returns false when there is none, so the caller
// can keep its text-only layout.
inline bool DrawAbilityIcon(const EntityDef* d, Rectangle box, Color tint = WHITE) {
    const Texture2D t = AbilityIcon(d);
    if (t.id == 0) return false;
    DrawTexturePro(t, {0, 0, (float)t.width, (float)t.height}, box, {0, 0}, 0.0f, tint);
    return true;
}

} // namespace angelsui
