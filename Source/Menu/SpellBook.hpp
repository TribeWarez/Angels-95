#pragma once
// ============================================================================
// Menu/SpellBook.hpp
//
// The spell bar and its modal editor.
//
// Two pieces, both header-only (no Makefile / ci.yml entry - see AGENTS.md):
//   DrawSpellBar()  - the persistent HUD row, drawn every frame
//   DrawSpellbook() - the modal opened by the Spellbook action (Q by default): bind spells to the bar
//
// Header-only and raygui-free, matching Menu/MenuStyle.hpp, which supplies every
// primitive used here.
//
// WHY A SEPARATE BAR
// The weapon hotbar (DrawHotbar) is 8 slots bound to the 1-8 row and is
// persistent state saved in TF.sav. Reusing it for spells would mean a weapon
// and a spell compete for the same slot, and the `-1 / 0 / >0` return of
// FireSelectedWeapon (refused / melee / N projectiles) has no room for "refused
// because the pool is empty" - that is a different failure from "refused because
// it is reloading".
//
// SLOT OWNERSHIP
// Slots are independent: binding the same def to two slots gives each its own
// EntityInstance (tracked by EntityInstance::spellSlot), so one slot's cooldown
// never blocks the other. That is why ownership is recorded per instance rather
// than looked up by def name.
// ============================================================================
#include "raylib.h"
#include "MenuStyle.hpp"
#include "AbilityIcon.hpp"
#include "../Script/LightningEntityManager.hpp"
#include "../Script/LightningEntityRegistry.hpp"
#include "../Log.hpp"
#include "../Renderer/TextSystem.hpp"
#include "../Pawn/AngelPlayer/SlotBar.hpp"
#include "../UI/AngelHud.hpp"
#include <algorithm>
#include <string>
#include <vector>

namespace oz::spellbook {

// Keys bound to slots 0..4. Kept in step with
// LightningEntityManager::HandleSpellInput, which is the other place they
// appear - and there is no keymap to share them through.
inline const char* SlotKeyLabel(int slot) {
    static const char* kKeys[] = {"Z", "X", "C", "V", "B"};
    return (slot >= 0 && slot < (int)(sizeof(kKeys) / sizeof(kKeys[0]))) ? kKeys[slot] : "?";
}

// Which pool a def spends, resolved the same way CastSpell resolves it.
inline bool UsesPsychicEnergy(const EntityDef* d) {
    if (!d) return false;
    auto it = d->stats.strings.find("cost_type");
    return it != d->stats.strings.end() &&
           (it->second == "psychic_energy" || it->second == "pe");
}

// Is the spell currently castable? Drives the greyed-out HUD slots, so a player
// can see WHY a key will not fire instead of pressing it and getting silence.
inline bool CanCast(int slot) {
    auto& lem = LightningEntityManager::Instance();
    if (slot < 0 || slot >= LightningEntityManager::SPELL_BAR_SIZE) return false;
    if (lem.GetSpellInSlot(slot).empty()) return false;
    if (lem.GetSpellCooldown(slot) > 0.0f) return false;
    const EntityDef* d = LightningEntityRegistry::Instance().Find(lem.GetSpellInSlot(slot));
    const float cost = lem.GetSpellCost(slot);
    return UsesPsychicEnergy(d) ? lem.HasPsychicEnergy(cost) : lem.HasMana(cost);
}

// ---------------------------------------------------------------------------
// HUD spell bar
// ---------------------------------------------------------------------------
// Drawn just above the weapon hotbar. Every slot shows its bound spell, the key
// that casts it, and whether it is ready: a slot on cooldown is drawn with a
// wipe proportional to the remaining time, and an unaffordable spell is dimmed.
inline void DrawSpellBar(int screenW, int screenH) {
    auto& lem = LightningEntityManager::Instance();
    const int slots = LightningEntityManager::SPELL_BAR_SIZE;

    const float k = angelhud::Scale(angelhud::EL_ACTIONBAR);
    const float cellW = 50.0f * k, cellH = 46.0f * k, gap = 5.0f * k;
    const int fs = std::max(9, (int)(10 * k));
    const float barW = slots * cellW + (slots - 1) * gap;
    float x0 = (screenW - barW) * 0.5f;

    // Stack directly above the weapon hotbar. The hotbar's height scales with
    // the SCREEN WIDTH (hud_width_pct times an atlas aspect), so a fixed pixel
    // offset collides with it at high resolutions - at 2560 wide the hotbar is
    // ~122px tall. Ask SlotBarScreenRect for the real rect instead of
    // duplicating the formula, so the two cannot drift.
    //
    // Left-aligned with the hotbar; the quick backpack takes the right side.
    const float vGap = 6.0f * k;
    float hotbarTop;
    {
        SlotBarOptions opt;             // defaults == the in-world hotbar
        Rectangle hotbar{};
        if (SlotBarScreenRect(opt, hotbar)) { hotbarTop = hotbar.y; x0 = hotbar.x; }
        else hotbarTop = (float)screenH - 70.0f * k;   // plain-rect fallback's top
    }
    const float y = hotbarTop - vGap - cellH;
    angelhud::Claim({x0, y, barW, cellH});

    for (int i = 0; i < slots; i++) {
        const Rectangle cell = {x0 + i * (cellW + gap), y, cellW, cellH};
        const std::string& name = lem.GetSpellInSlot(i);

        if (name.empty()) {
            angelhud::Box("slot_normal", cell, {200, 205, 220, 210});
            DrawText(SlotKeyLabel(i), (int)(cell.x + 4), (int)(cell.y + 4), fs,
                     angelsui::kTextDim);
            continue;
        }

        const EntityDef* d = LightningEntityRegistry::Instance().Find(name);
        const float cost = lem.GetSpellCost(i);
        const float cd = lem.GetSpellCooldown(i);
        const bool pe = UsesPsychicEnergy(d);
        const bool ready = (cd <= 0.0f) &&
                           (pe ? lem.HasPsychicEnergy(cost) : lem.HasMana(cost));

        // Mana blue, PE violet - matches the HUD resource bars in
        // InventoryBehaviour so the row reads as "this spends that".
        const Color accent = pe ? (Color){176, 130, 255, 255} : (Color){96, 176, 255, 255};
        angelhud::Box("slot_normal", cell, ready ? WHITE : Color{150, 155, 170, 255});
        DrawRectangleLinesEx(cell, 1, ready ? accent : angelsui::kBorderDim);

        // Cooldown wipe: fills bottom-up as the spell comes back off cooldown.
        if (cd > 0.0f) {
            const float cdTotal = d ? d->stats.floats.count("cooldown")
                                          ? d->stats.floats.at("cooldown") : 1.0f
                                    : 1.0f;
            float t = 1.0f - (cd / (cdTotal > 0.0f ? cdTotal : 1.0f));
            if (t < 0.0f) t = 0.0f; if (t > 1.0f) t = 1.0f;
            DrawRectangleRec({cell.x + 1, cell.y + cellH - 4 - (cellH - 6) * t,
                             cellW - 2, (cellH - 6) * t},
                            (Color){40, 90, 170, 110});
        }

        // Icon fills the cell; without one, the name on up to two lines.
        const bool hasIcon = angelsui::DrawAbilityIcon(
            d, {cell.x + 2, cell.y + 2, cellW - 4, cellH - 4}, ready ? WHITE : Color{165, 165, 175, 255});
        if (hasIcon) {   // dark strips keep the key and cost readable on the art
            DrawRectangleRec({cell.x + 2, cell.y + 2, 14 * k, 13 * k}, Color{0, 0, 0, 190});
            DrawRectangleRec({cell.x + 2, cell.y + cellH - 14 * k, cellW - 4, 12 * k}, Color{0, 0, 0, 190});
        } else {
            const std::string pretty = angelsui::PrettyName(name);
            const size_t sp = pretty.find(' ');
            const Color nc = ready ? angelsui::kText : angelsui::kTextDim;
            angelsui::TextFit(pretty.substr(0, sp), cell.x + 4, cell.y + 15 * k, fs, cellW - 7, nc);
            if (sp != std::string::npos)
                angelsui::TextFit(pretty.substr(sp + 1), cell.x + 4, cell.y + 26 * k, fs, cellW - 7, nc);
        }

        // Cost, with the pool's initial so the player sees both halves of the
        // fraction at a glance.
        char costBuf[32];
        if (cd > 0.0f) snprintf(costBuf, sizeof(costBuf), "%.1fs", cd);
        else snprintf(costBuf, sizeof(costBuf), "%d %s", (int)cost, pe ? "PE" : "MP");
        const bool affordable = pe ? lem.HasPsychicEnergy(cost) : lem.HasMana(cost);
        DrawText(costBuf, (int)(cell.x + 4), (int)(cell.y + cellH - 12 * k), fs,
                 affordable ? angelsui::kTextDim : (Color){230, 120, 120, 255});

        DrawText(SlotKeyLabel(i), (int)(cell.x + 4), (int)(cell.y + 4), fs, accent);

    }
}

// ---------------------------------------------------------------------------
// Modal editor
// ---------------------------------------------------------------------------
// Left: the five bar slots (click or right-click to clear).
// Right: every registered `spell` def with cost, cooldown and effect. Click to
// put it on the first free slot, or hover it and press Z/X/C/V/B to choose the
// slot. Mouse wheel scrolls when there are more spells than fit.
inline void DrawSpellbook(bool& show) {
    if (!show) return;
    auto& lem = LightningEntityManager::Instance();
    const int sw = GetScreenWidth(), sh = GetScreenHeight();
    const int slotCount = LightningEntityManager::SPELL_BAR_SIZE;

    const float baseW = 760.0f, baseH = 480.0f;
    const float fit = std::min((sw - 32) / baseW, (sh - 32) / baseH);
    const float S = std::max(0.75f, std::min(fit, fit * 0.72f * fminf(2.0f, fmaxf(0.5f, g_hudScale)) *
                                                  angelhud::ElementScale(angelhud::EL_PANELS)));
    auto F = [S](float v) { return (float)(int)(v * S + 0.5f); };
    const Rectangle win = {(sw - F(baseW)) * 0.5f, (sh - F(baseH)) * 0.5f, F(baseW), F(baseH)};

    DrawRectangle(0, 0, sw, sh, (Color){0, 0, 0, 170});
    // Own chrome rather than angelsui::Panel, whose title bar is a fixed 30px.
    angelhud::Window(win, F(34));
    angelhud::Resizable(angelhud::EL_PANELS, win);
    DrawText("SPELLBOOK", (int)(win.x + F(16)), (int)(win.y + F(9)), (int)F(17), angelsui::kText);
    if (angelsui::WinButton({win.x + win.width - F(30), win.y + F(6), F(22), F(22)}, 2)) {
        show = false;
        return;
    }

    // Both pools are always visible: cost is per spell and per pool.
    const float poolW = F(230), poolY = win.y + F(42);
    auto pool = [&](float x, const char* tag, float v, float mx, Color fill) {
        const Rectangle r = {x, poolY, poolW, F(16)};
        angelsui::Bar(r, v, mx, fill, angelsui::kTrack);
        angelsui::TextShadow(TextFormat("%s %d / %d", tag, (int)v, (int)mx), r.x + F(6),
                             r.y + F(3), (int)F(10), WHITE);
    };
    pool(win.x + F(16), "MANA", lem.GetPlayerMana(), lem.GetPlayerMaxMana(),
         (Color){52, 104, 220, 255});
    pool(win.x + F(260), "PSYCHIC", lem.GetPlayerPsychicEnergy(), lem.GetPlayerMaxPsychicEnergy(),
         (Color){140, 70, 215, 255});

    const Color kMana{96, 176, 255, 255}, kPsy{186, 140, 255, 255};
    auto costOf = [](const EntityDef* d) {
        auto it = d->stats.floats.find(UsesPsychicEnergy(d) ? "pe_cost" : "mana_cost");
        return (it != d->stats.floats.end()) ? it->second : 0.0f;
    };
    auto slotOf = [&](const std::string& name) {
        for (int i = 0; i < slotCount; i++)
            if (lem.GetSpellInSlot(i) == name) return i;
        return -1;
    };

    // --- Left: the spell bar ---
    const float x0 = win.x + F(16), leftW = F(220);
    const float top = win.y + F(90), rowH = F(52), gap = F(6);
    DrawText("YOUR SPELL BAR", (int)x0, (int)(win.y + F(70)), (int)F(11), angelsui::kEdge);
    static int dragSlot = -1;
    for (int i = 0; i < slotCount; i++) {
        const Rectangle r = {x0, top + i * (rowH + gap), leftW, rowH};
        const std::string name = lem.GetSpellInSlot(i);
        const bool hover = angelsui::Hover(r);
        angelhud::Box(name.empty() ? "slot_normal" : "button_default", r);
        if (hover) DrawRectangleLinesEx(r, 1, angelsui::kEdge);
        const Rectangle key = {r.x + F(8), r.y + F(11), F(30), F(30)};
        DrawRectangleRec(key, angelsui::kTitleBar);
        DrawRectangleLinesEx(key, 1, angelsui::kBorder);
        angelsui::TextCentered(SlotKeyLabel(i), key.x + key.width / 2, key.y + F(8), (int)F(16),
                               angelsui::kEdge);
        float tx = r.x + F(48);
        if (!name.empty() &&
            angelsui::DrawAbilityIcon(LightningEntityRegistry::Instance().Find(name),
                                      {tx, r.y + F(6), F(40), F(40)}))
            tx += F(48);
        if (name.empty()) {
            angelsui::TextFit("Empty", tx, r.y + F(20), (int)F(12), leftW - F(56),
                              angelsui::kTextDim);
        } else {
            angelsui::TextFit(angelsui::PrettyName(name), tx, r.y + F(11), (int)F(14),
                              r.x + leftW - tx - F(8), angelsui::kText);
            angelsui::TextFit(hover ? "Click to remove" : "Bound", tx, r.y + F(31), (int)F(10),
                              r.x + leftW - tx - F(8), angelsui::kTextDim);
        }
        // Drag a bound spell onto another slot to swap them; a click without a
        // drag (or a right-click) removes it.
        if (hover && !name.empty() && IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) dragSlot = i;
        if (hover && !name.empty() && IsMouseButtonPressed(MOUSE_RIGHT_BUTTON)) lem.SetSpellInSlot(i, "");
        if (hover && dragSlot >= 0 && IsMouseButtonReleased(MOUSE_LEFT_BUTTON)) {
            if (dragSlot == i) lem.SetSpellInSlot(i, "");
            else {
                const std::string from = lem.GetSpellInSlot(dragSlot);
                lem.SetSpellInSlot(dragSlot, name);
                lem.SetSpellInSlot(i, from);
            }
            dragSlot = -1;
        }
    }

    if (IsMouseButtonReleased(MOUSE_LEFT_BUTTON)) dragSlot = -1;   // released off the bar

    // --- Right: the registry of spell defs ---
    const float rightX = x0 + leftW + F(16);
    const float rightW = win.x + win.width - F(16) - rightX;
    DrawText("KNOWN SPELLS", (int)rightX, (int)(win.y + F(70)), (int)F(11), angelsui::kEdge);

    std::vector<const EntityDef*> spells;
    LightningEntityRegistry::Instance().FindByType(EntityType::SPELL, spells);
    std::sort(spells.begin(), spells.end(),
              [](const EntityDef* a, const EntityDef* b) { return a->name < b->name; });

    const float listBottom = top + slotCount * (rowH + gap) - gap;
    const int visible = std::max(1, (int)((listBottom - top + gap) / (rowH + gap)));
    static int scroll = 0;
    const int maxScroll = std::max(0, (int)spells.size() - visible);
    scroll = std::max(0, std::min(maxScroll, scroll - (angelhud::g_state.altRaw ? 0 : (int)GetMouseWheelMove())));

    for (int n = 0; n < visible && n + scroll < (int)spells.size(); n++) {
        const EntityDef* d = spells[(size_t)(n + scroll)];
        const Rectangle r = {rightX, top + n * (rowH + gap), rightW, rowH};
        const bool hover = angelsui::Hover(r);
        const bool usesPe = UsesPsychicEnergy(d);
        const int bound = slotOf(d->name);
        angelhud::Box(hover ? "button_hover" : "button_default", r);
        DrawRectangleRec({r.x, r.y, F(4), r.height}, usesPe ? kPsy : kMana);

        const float ix = angelsui::DrawAbilityIcon(d, {r.x + F(10), r.y + F(5), F(42), F(42)})
                             ? r.x + F(62) : r.x + F(14);
        angelsui::TextFit(angelsui::PrettyName(d->name), ix, r.y + F(9), (int)F(14),
                          rightW - F(178), angelsui::kText);

        // Effect line from the def's own stats.
        std::string info;
        auto add = [&](const char* key, const char* fmt) {
            auto it = d->stats.floats.find(key);
            if (it == d->stats.floats.end() || it->second <= 0.0f) return;
            if (!info.empty()) info += "   ";
            info += TextFormat(fmt, it->second);
        };
        add("damage", "Damage %.0f");
        add("heal", "Heals %.0f");
        add("radius", "Area %.0f");
        add("cooldown", "Cooldown %.1fs");
        angelsui::TextFit(info, ix, r.y + F(31), (int)F(10), rightW - F(178),
                          angelsui::kTextSoft);

        const char* costTxt = TextFormat("%d %s", (int)costOf(d), usesPe ? "PE" : "MP");
        DrawText(costTxt, (int)(r.x + rightW - F(12)) - MeasureText(costTxt, (int)F(14)),
                 (int)(r.y + F(9)), (int)F(14), usesPe ? kPsy : kMana);
        const char* state = bound >= 0 ? TextFormat("On [%s]", SlotKeyLabel(bound))
                                       : (hover ? "Click to bind" : "");
        DrawText(state, (int)(r.x + rightW - F(12)) - MeasureText(state, (int)F(10)),
                 (int)(r.y + F(31)), (int)F(10),
                 bound >= 0 ? (Color){255, 220, 120, 255} : angelsui::kTextDim);

        if (!hover) continue;
        auto bind = [&](int slot) {
            lem.SetSpellInSlot(slot, d->name);
            AngelTechTextSystem.Write(angelsui::PrettyName(d->name) + " bound to [" +
                                      SlotKeyLabel(slot) + "]");
        };
        // An explicit key press may overwrite: the player named the slot.
        static const int kKeys[] = {KEY_Z, KEY_X, KEY_C, KEY_V, KEY_B};
        for (int i = 0; i < slotCount && i < 5; i++)
            if (IsKeyPressed(kKeys[i])) bind(i);
        // A click never overwrites and never duplicates.
        if (IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) {
            if (bound >= 0) {
                AngelTechTextSystem.Write(angelsui::PrettyName(d->name) + " is already on [" +
                                          SlotKeyLabel(bound) + "]");
            } else {
                const int target = slotOf("");
                if (target >= 0) bind(target);
                else AngelTechTextSystem.Write(
                         "Spell bar is full - hover a spell and press Z/X/C/V/B to replace one");
            }
        }
    }

    if (spells.empty())
        DrawText("No 'spell' defs found under GameData/.", (int)(rightX + 4), (int)top, (int)F(11),
                 angelsui::kTextDim);
    if (maxScroll > 0)
        DrawText("Scroll for more", (int)(rightX + rightW) - MeasureText("Scroll for more", (int)F(10)),
                 (int)(win.y + F(70)), (int)F(10), angelsui::kTextDim);

    angelsui::TextFit("Click: bind to first free slot  |  Hover + Z X C V B: bind to that key  |  Drag slots: swap  |  Click a slot: remove",
                      win.x + F(16), win.y + win.height - F(20), (int)F(11), win.width - F(32),
                      angelsui::kTextDim);
}

} // namespace oz::spellbook