#pragma once
// ---------------------------------------------------------------------------
// SkillTree — "Ethereal Skills" overlay (angelic skill tree).
//
// Displays every `skill` entity discovered by the registry as a tiered
// node graph, styled with the Gold menu frames. Left-click an available node to
// unlock it, spending mana or psychic energy. Unlocked nodes persist through
// LightningEntityManager (TF.sav) and apply their one-time stat bonuses
// (UnlockSkill / RespecSkills). This was labelled "STUB" long after it became a
// working, wired overlay (drawn from Main.cpp's DrawHomeScreen path).
//
// Client-only, header-only (included by Main.cpp).
// ---------------------------------------------------------------------------
#include "raylib.h"
#include "raymath.h"
#include <string>
#include <vector>
#include <algorithm>
#include "../Script/LightningEntityRegistry.hpp"
#include "../Script/LightningEntityManager.hpp"
#include "../Script/LightningEntityDef.hpp"
#include "../Package/PackageAssetLoader.hpp"
#include "../Renderer/TextSystem.hpp"
#include "../Log.hpp"
#include "MenuStyle.hpp"
#include "../UI/AngelHud.hpp"
#include "AbilityIcon.hpp"

namespace oz {

namespace skilltree {

inline float StatF(const EntityDef* d, const char* k, float def) {
    if (!d) return def;
    auto it = d->stats.floats.find(k);
    return (it != d->stats.floats.end()) ? it->second : def;
}

inline std::string StatS(const EntityDef* d, const char* k, const std::string& def = "") {
    if (!d) return def;
    auto it = d->stats.strings.find(k);
    if (it == d->stats.strings.end()) return def;
    std::string s = it->second;
    if (s.size() >= 2 && s.front() == '"' && s.back() == '"')
        s = s.substr(1, s.size() - 2);
    return s;
}

struct Node {
    const EntityDef* def = nullptr;
    int tier = 1;
    int col = 0;
    float cost = 0.0f;
    std::string costType = "mana";
    std::string requiresSkill;
    Rectangle rect{};
};

inline void DrawOverlay(bool& show) {
    if (!show) return;

    auto& lem = LightningEntityManager::Instance();
    const int sw = GetScreenWidth();
    const int sh = GetScreenHeight();

    DrawRectangle(0, 0, sw, sh, (Color){0, 0, 0, 185});

    // Authored at 900x580, scaled to the window.
    const float baseW = 900.0f, baseH = 580.0f;
    const float fit = std::min((sw - 32) / baseW, (sh - 32) / baseH);
    const float S = std::max(0.7f, std::min(fit, fit * 0.8f * fminf(2.0f, fmaxf(0.5f, g_hudScale)) *
                                                 angelhud::ElementScale(angelhud::EL_PANELS)));
    auto F = [S](float v) { return (float)(int)(v * S + 0.5f); };
    const Rectangle win = {(sw - F(baseW)) * 0.5f, (sh - F(baseH)) * 0.5f, F(baseW), F(baseH)};
    const float px = win.x, py = win.y;

    const Color kGold{232, 200, 110, 255}, kDim{146, 162, 188, 255};

    // Dark blue / silver frame; gold stays for titles and learned nodes.
    angelhud::Window(win, F(62));
    angelhud::Resizable(angelhud::EL_PANELS, win);

    DrawText("ETHEREAL SKILLS", (int)(px + F(22)), (int)(py + F(16)), (int)F(26),
             (Color){245, 225, 150, 255});
    DrawText("Angel's Descent", (int)(px + F(24)), (int)(py + F(46)), (int)F(12), kDim);

    if (angelsui::WinButton({px + win.width - F(38), py + F(12), F(24), F(24)}, 2)) {
        show = false;
        return;
    }

    // Resource pools.
    auto pool = [&](float x, const char* tag, float v, float mx, Color fill) {
        const Rectangle r = {x, py + F(24), F(200), F(18)};
        angelsui::Bar(r, v, mx, fill, angelsui::kTrack);
        angelsui::TextShadow(TextFormat("%s %d / %d", tag, (int)v, (int)mx), r.x + F(6),
                             r.y + F(4), (int)F(10), WHITE);
    };
    pool(px + F(406), "MANA", lem.GetPlayerMana(), lem.GetPlayerMaxMana(),
         (Color){52, 104, 220, 255});
    pool(px + F(618), "PSYCHIC", lem.GetPlayerPsychicEnergy(), lem.GetPlayerMaxPsychicEnergy(),
         (Color){140, 70, 215, 255});

    // Collect skill nodes.
    std::vector<const EntityDef*> defs;
    LightningEntityRegistry::Instance().FindByType(EntityType::SKILL, defs);

    std::vector<Node> nodes;
    nodes.reserve(defs.size());
    int maxTier = 1, maxCol = 0;
    for (const EntityDef* d : defs) {
        if (!d) continue;
        Node n;
        n.def = d;
        n.tier = std::max(1, (int)StatF(d, "tier", 1.0f));
        n.col = std::max(0, (int)StatF(d, "col", 0.0f));
        n.cost = StatF(d, "cost", 0.0f);
        n.costType = StatS(d, "cost_type", "mana");
        n.requiresSkill = StatS(d, "requires");
        maxTier = std::max(maxTier, n.tier);
        maxCol = std::max(maxCol, n.col);
        nodes.push_back(n);
    }

    // Tree area on the left, details column on the right. Card spacing shrinks
    // when a tree has more columns or tiers than fit.
    const Rectangle area = {px + F(22), py + F(76), F(600), F(456)};
    const float colSpacing = std::min(F(220), area.width / (maxCol + 1));
    const float tierSpacing = std::min(F(130), area.height / maxTier);
    const float nodeW = std::min(F(206), colSpacing - F(12));
    const float nodeH = std::min(F(72), tierSpacing - F(16));
    const float gridX = area.x + (area.width - colSpacing * (maxCol + 1)) / 2;
    for (auto& n : nodes) {
        n.rect = {gridX + n.col * colSpacing + (colSpacing - nodeW) / 2,
                  area.y + (n.tier - 1) * tierSpacing + F(12), nodeW, nodeH};
    }

    auto findNode = [&](const std::string& name) -> Node* {
        for (auto& n : nodes)
            if (n.def && n.def->name == name) return &n;
        return nullptr;
    };
    auto pretty = [](const std::string& s) { return angelsui::PrettyName(s); };

    // Elbow connectors: parent bottom -> child top.
    for (auto& n : nodes) {
        if (n.requiresSkill.empty()) continue;
        Node* req = findNode(n.requiresSkill);
        if (!req) continue;
        const Vector2 a = {req->rect.x + req->rect.width / 2, req->rect.y + req->rect.height};
        const Vector2 b = {n.rect.x + n.rect.width / 2, n.rect.y};
        const float midY = b.y - F(14);
        const Color c = lem.IsSkillUnlocked(n.def->name) ? kGold
                      : lem.IsSkillUnlocked(n.requiresSkill) ? (Color){120, 200, 255, 220}
                      : (Color){92, 110, 142, 190};
        // Rectangles, not DrawLineEx: its triangle strip came out black here.
        DrawRectangleRec({a.x - 1, a.y, 2, midY - a.y}, c);
        DrawRectangleRec({fminf(a.x, b.x) - 1, midY - 1, fabsf(b.x - a.x) + 2, 2}, c);
        DrawRectangleRec({b.x - 1, midY, 2, b.y - midY}, c);
    }

    const Vector2 mouse = GetMousePosition();
    const bool clicked = IsMouseButtonPressed(MOUSE_LEFT_BUTTON);
    static std::string s_focus;   // last hovered node, so the details stay put

    for (auto& n : nodes) {
        const bool unlocked = lem.IsSkillUnlocked(n.def->name);
        const bool reqMet = n.requiresSkill.empty() || lem.IsSkillUnlocked(n.requiresSkill);
        const bool available = !unlocked && reqMet;
        const bool isPe = n.costType == "psychic_energy";
        const float cur = isPe ? lem.GetPlayerPsychicEnergy() : lem.GetPlayerMana();
        const bool afford = cur >= n.cost;

        const bool hover = CheckCollisionPointRec(mouse, n.rect);
        if (hover) s_focus = n.def->name;

        Color fill, border;
        const char* state;
        if (unlocked) {
            fill = (Color){86, 66, 20, 255}; border = (Color){245, 215, 120, 255};
            state = "LEARNED";
        } else if (available && afford) {
            fill = (Color){26, 42, 72, 255}; border = (Color){120, 200, 255, 255};
            state = TextFormat("LEARN: %d %s", (int)n.cost, isPe ? "PE" : "MP");
        } else if (available) {
            fill = (Color){46, 24, 32, 255}; border = (Color){220, 110, 110, 255};
            state = TextFormat("NEEDS %d %s", (int)n.cost, isPe ? "PE" : "MP");
        } else {
            fill = (Color){20, 26, 40, 255}; border = (Color){76, 90, 116, 255};
            state = TextFormat("LOCKED  -  %d %s", (int)n.cost, isPe ? "PE" : "MP");
        }

        angelhud::Box("button_default", n.rect);
        DrawRectangleRec({n.rect.x + 2, n.rect.y + 2, n.rect.width - 4, n.rect.height - 4}, Fade(fill, 0.65f));
        DrawRectangleLinesEx(n.rect, hover ? 3.0f : 2.0f, hover ? WHITE : border);
        const float side = n.rect.height - F(12);
        const bool hasIcon = angelsui::DrawAbilityIcon(
            n.def, {n.rect.x + F(6), n.rect.y + F(6), side, side},
            unlocked ? WHITE : available ? WHITE : Color{160, 160, 172, 255});
        const float textX = n.rect.x + (hasIcon ? side + F(14) : F(10));
        const float textW = n.rect.x + n.rect.width - textX - F(6);
        angelsui::TextFit(pretty(n.def->name), textX, n.rect.y + F(14), (int)F(16),
                          textW,
                          (unlocked || available) ? WHITE : (Color){160, 158, 180, 255});
        angelsui::TextFit(state, textX, n.rect.y + n.rect.height - F(24), (int)F(11),
                          textW, border.a && !unlocked && !available ? kDim : border);

        if (clicked && hover && available) {
            if (afford) {
                if (isPe) lem.SetPlayerPsychicEnergy(cur - n.cost);
                else      lem.SetPlayerMana(cur - n.cost);
                lem.UnlockSkill(n.def->name);
                OZ_INFO("SkillTree: unlocked '%s'", n.def->name.c_str());
                AngelTechTextSystem.Write("Ethereal skill awakened: " + pretty(n.def->name));
            } else {
                AngelTechTextSystem.Write("Not enough " +
                    std::string(isPe ? "psychic energy" : "mana") + " for " + pretty(n.def->name));
            }
        }
    }

    // === Details column ===
    const Rectangle info = {px + F(638), py + F(88), F(240), F(390)};
    angelhud::Box("text_box", info);
    const float ix = info.x + F(14), iw = info.width - F(28);
    Node* focus = findNode(s_focus);
    if (!focus && !nodes.empty()) focus = &nodes.front();
    if (focus) {
        const EntityDef* d = focus->def;
        const bool unlocked = lem.IsSkillUnlocked(d->name);
        const bool isPe = focus->costType == "psychic_energy";
        float y = info.y + F(16);
        angelsui::TextFit(pretty(d->name), ix, y, (int)F(20), iw, (Color){245, 225, 150, 255});
        y += F(30);
        angelsui::TextFit(TextFormat("Tier %d", focus->tier), ix, y, (int)F(11), iw, kDim);
        y += F(20);
        if (angelsui::DrawAbilityIcon(d, {ix, y, F(88), F(88)})) y += F(100);
        DrawText("GRANTS", (int)ix, (int)y, (int)F(11), angelsui::kEdge);
        y += F(20);
        auto line = [&](const char* text, Color c) {
            angelsui::TextFit(text, ix, y, (int)F(13), iw, c);
            y += F(20);
        };
        auto flat = [&](const char* key, const char* label) {
            auto it = d->stats.floats.find(key);
            if (it != d->stats.floats.end()) line(TextFormat("+%.0f %s", it->second, label), WHITE);
        };
        flat("max_health_bonus", "max health");
        flat("max_mana_bonus", "max mana");
        flat("max_psychic_energy_bonus", "max psychic energy");
        // Authored as a fraction (0.15), shown as a percentage.
        auto ms = d->stats.floats.find("move_speed_bonus");
        if (ms != d->stats.floats.end())
            line(TextFormat("+%.0f%% movement speed", ms->second * 100.0f), WHITE);

        y += F(14);
        DrawText("COST", (int)ix, (int)y, (int)F(11), angelsui::kEdge);
        y += F(20);
        line(TextFormat("%d %s", (int)focus->cost, isPe ? "psychic energy" : "mana"),
             isPe ? (Color){186, 140, 255, 255} : (Color){120, 170, 255, 255});
        if (!focus->requiresSkill.empty()) {
            y += F(14);
            DrawText("REQUIRES", (int)ix, (int)y, (int)F(11), angelsui::kEdge);
            y += F(20);
            const bool met = lem.IsSkillUnlocked(focus->requiresSkill);
            line(TextFormat("%s%s", pretty(focus->requiresSkill).c_str(), met ? "  (learned)" : ""),
                 met ? (Color){140, 220, 140, 255} : (Color){230, 130, 130, 255});
        }
        angelsui::TextFit(unlocked ? "Learned"
                          : (focus->requiresSkill.empty() || lem.IsSkillUnlocked(focus->requiresSkill))
                                ? "Click the card to learn" : "Learn the required skill first",
                          ix, info.y + info.height - F(24), (int)F(11), iw, kDim);
    }

    // Respec needs a second click within 3 s, so one stray click cannot wipe the tree.
    {
        static double s_armedUntil = 0.0;
        const Rectangle btn = {info.x, info.y + info.height + F(12), info.width, F(32)};
        const bool hover = CheckCollisionPointRec(mouse, btn);
        const bool canRespec = !lem.UnlockedSkills().empty();
        const bool armed = canRespec && GetTime() < s_armedUntil;
        DrawRectangleRec(btn, !canRespec ? (Color){40, 40, 48, 255}
                              : armed    ? (Color){150, 50, 40, 255}
                              : hover    ? (Color){120, 60, 40, 255}
                                         : (Color){80, 40, 30, 255});
        DrawRectangleLinesEx(btn, 2.0f, canRespec ? (Color){245, 160, 90, 255}
                                                  : (Color){80, 80, 90, 255});
        angelsui::TextCentered(armed ? "Click again to confirm" : "Respec (refund all)",
                               btn.x + btn.width / 2, btn.y + (btn.height - F(12)) / 2, (int)F(12),
                               canRespec ? WHITE : LIGHTGRAY);
        if (canRespec && hover && clicked) {
            if (armed) {
                lem.RespecSkills();
                s_armedUntil = 0.0;
                AngelTechTextSystem.Write("Ethereal skills reset - resources refunded.");
            } else {
                s_armedUntil = GetTime() + 3.0;
            }
        }
    }

    angelsui::TextFit("Blue: ready to learn     Red: not enough resources     Grey: locked     Gold: learned     |     K: close",
                      px + F(22), py + win.height - F(30), (int)F(11), win.width - F(44), kDim);
}

} // namespace skilltree
} // namespace oz
