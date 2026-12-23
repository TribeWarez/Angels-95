#include "../../Menu/CharacterPreview.hpp"
#include "../../UI/RpgUi.hpp"
#include "../../PlayerProfile.hpp"
#include "../../WindowsCompat.hpp"
#include "InventoryBehaviour.hpp"
#include "../Items.hpp"
#include "../../Package/PackageAssetLoader.hpp"
#include "../OzPawnSystem.hpp"
#include "SlotBar.hpp"
#include "../HotbarItems.hpp"
#include "../../UI/AngelHud.hpp"
#include <unordered_map>
#include "../../Menu/MenuStyle.hpp"
#include "../../Script/LightningEntityManager.hpp"
#include "../../Script/LightningEntityRegistry.hpp"
#include "../../Input/Keybinds.hpp"
#include "../../Renderer/OzAssetMapper.hpp"
#include "../../Client/Client.hpp"
#include <cmath>
#include "../../Game/GameManager.hpp"
#include "../../Events/ObjectiveSystem.hpp"
#include "../../GameplayFlags.hpp"
#include "../../Log.hpp"
#include "raymath.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include "../../Audio/PickupSounds.hpp"

void InventoryBehaviour::Emit(const std::string& msg) {
    if (m_messageSink) m_messageSink(msg);
}

namespace {
Texture2D ItemIcon(const ItemDBEntry& def);
void FitIcon(Texture2D t, Rectangle box, Color tint);
}  // namespace

// Only things a key press can consume belong on the hotbar.
static bool IsHotbarUsable(const ItemDBEntry& def) {
    return def.category == ItemCategory::HEALTH_VIAL || def.category == ItemCategory::MANA_VIAL ||
           def.category == ItemCategory::ENERGY_CRYSTAL || def.category == ItemCategory::BIO_VIAL;
}

static int BackpackSlotOf(int itemId) {
    for (int i = 0; i < BACKPACK_SLOTS; i++)
        if (gInventory.backpack[i].itemId == itemId && gInventory.backpack[i].quantity > 0) return i;
    return -1;
}

// ---------------------------------------------------------------------------
// Consume one backpack item and apply its effect
// ---------------------------------------------------------------------------
bool InventoryBehaviour::UseBackpackItem(int slot) {
    if (slot < 0 || slot >= BACKPACK_SLOTS) return false;
    int itemId = gInventory.backpack[slot].itemId;
    if (itemId < 0 || gInventory.backpack[slot].quantity <= 0) return false;
    const ItemDBEntry* def = GetItemDef(itemId);
    if (!def) return false;

    // Single shared effect path (see ApplyItemEffect). Coins are excluded on
    // purpose: they previously fell into a usable case, so using a coin stack
    // minted a coin per click instead of doing nothing.
    if (def->category == ItemCategory::COIN) return false;
    if (IsGearItem(*def)) return EquipFromBackpack(slot);
    if (def->category == ItemCategory::BIO_VIAL)
        LightningEntityManager::Instance().DrinkVial(def->value);
    else if (!ApplyItemEffect(*def, 1)) return false;

    gInventory.RemoveFromBackpack(slot);
    Emit(std::string("Used ") + def->name);
    return true;
}

// Wear the piece in this cell; whatever was worn moves into the cell.
bool InventoryBehaviour::EquipFromBackpack(int slot) {
    if (slot < 0 || slot >= BACKPACK_SLOTS) return false;
    const ItemDBEntry* def = GetItemDef(gInventory.backpack[slot].itemId);
    if (!def || !IsGearItem(*def) || gInventory.backpack[slot].quantity <= 0) return false;
    const EntityDef* piece =
        LightningEntityRegistry::Instance().Find(oz::gear::DefName(def->id));
    if (!piece) return false;
    auto& lem = LightningEntityManager::Instance();
    int worn[EQUIP_SLOT_COUNT];
    lem.WornGearIds(worn);
    const int previous = worn[(int)def->equipSlot];
    if (!lem.AutoEquip(piece)) return false;
    gInventory.backpack[slot] = previous ? BackpackSlot{previous, 1} : BackpackSlot{-1, 0};
    Emit(std::string("Equipped ") + def->name);
    if (m_feedbackSink) m_feedbackSink();
    return true;
}

// Take a piece off into the backpack. It stays on when there is no room.
bool InventoryBehaviour::UnequipToBackpack(int slot) {
    auto& lem = LightningEntityManager::Instance();
    int worn[EQUIP_SLOT_COUNT];
    lem.WornGearIds(worn);
    if (slot < 0 || slot >= EQUIP_SLOT_COUNT) return false;
    if (!worn[slot]) {                     // armor without a gear_id: as before
        lem.EquipmentUnequip(slot);
        return true;
    }
    const std::string name = oz::gear::DefName(worn[slot]);
    lem.EquipmentUnequip(slot);
    if (!gInventory.AddToBackpack(worn[slot], 1)) {
        lem.AutoEquip(LightningEntityRegistry::Instance().Find(name));
        Emit("Backpack full");
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// Drop: remove an item/weapon from the player and leave it in the world
// ---------------------------------------------------------------------------
void InventoryBehaviour::SpawnDroppedPickup(const char* typeName, const Camera3D& cam) {
    if (!typeName || !*typeName) return;
    // In front of the player, at roughly foot height, so the pickup lands on the
    // ground in view instead of inside the player's own collect box.
    Vector3 fwd = Vector3Subtract(cam.target, cam.position);
    fwd.y = 0.0f;
    float len = sqrtf(fwd.x * fwd.x + fwd.z * fwd.z);
    if (len > 1e-4f) { fwd.x /= len; fwd.z /= len; }
    else             { fwd = Vector3{0.0f, 0.0f, 1.0f}; }

    PickupNode pn;
    pn.position = {cam.position.x + fwd.x * 1.4f,
                   cam.position.y - 1.2f,
                   cam.position.z + fwd.z * 1.4f};
    pn.typeName = typeName;
    pn.respawnTime = 0.0f;   // a dropped item is gone once picked back up
    pn.active = true;
    PawnSystem::Instance().AddPickup(pn);
}

bool InventoryBehaviour::DropBackpackItem(int slot, const Camera3D& cam) {
    if (slot < 0 || slot >= BACKPACK_SLOTS) return false;
    int itemId = gInventory.backpack[slot].itemId;
    if (itemId < 0 || gInventory.backpack[slot].quantity <= 0) return false;
    const ItemDBEntry* def = GetItemDef(itemId);
    const char* typeName = PickupTypeNameForItem(itemId);
    if (!typeName) {
        Emit(std::string("Cannot drop ") + (def ? def->name : "item"));
        return false;
    }
    // Remove ONE (a stack is dropped a piece at a time; PickupNode carries no
    // quantity, so dropping the whole stack would destroy the remainder).
    gInventory.RemoveFromBackpack(slot);
    SpawnDroppedPickup(typeName, cam);
    Emit(std::string("Dropped ") + (def ? def->name : typeName));
    if (m_feedbackSink) m_feedbackSink();
    return true;
}

bool InventoryBehaviour::DropHotbarSlot(int slot, const Camera3D& cam) {
    auto& lem = LightningEntityManager::Instance();
    int inst = lem.HotbarAt(slot);
    if (inst < 0) return false;
    EntityInstance* e = lem.Get(inst);
    if (!e || !e->def) return false;
    const std::string name = e->def->name;
    lem.HotbarAssign(slot, -1);   // fires on_unequip
    lem.Despawn(inst);
    SpawnDroppedPickup(name.c_str(), cam);
    Emit(std::string("Dropped ") + name);
    if (m_feedbackSink) m_feedbackSink();
    // A freed cell is the moment a stashed overflow weapon can finally land.
    lem.FlushNextStashedWeapon();
    return true;
}

bool InventoryBehaviour::DropEquipmentSlot(int slot, const Camera3D& cam) {
    auto& lem = LightningEntityManager::Instance();
    int inst = lem.EquipmentAt(slot);
    if (inst < 0) return false;
    EntityInstance* e = lem.Get(inst);
    if (!e || !e->def) return false;
    const std::string name = e->def->name;
    lem.EquipmentUnequip(slot);   // fires on_unequip and despawns the instance
    SpawnDroppedPickup(name.c_str(), cam);
    Emit(std::string("Dropped ") + name);
    if (m_feedbackSink) m_feedbackSink();
    return true;
}

// ---------------------------------------------------------------------------
// HUD: always-visible player stat bars
// ---------------------------------------------------------------------------
namespace {

// Ammo, armor bundle, gear and level items have no AssetMapper alias, so they
// load their own ItemDB icon.
Texture2D ItemIcon(const ItemDBEntry& def) {
    if (def.id == item_id::AMMO || def.id == item_id::ARMOR || def.id >= 600) {
        static std::unordered_map<std::string, Texture2D> cache;
        auto it = cache.find(def.iconPath);
        if (it == cache.end()) {
            Texture2D t = LoadTextureWithFallback(def.iconPath);
            if (t.id > 0) { GenTextureMipmaps(&t); SetTextureFilter(t, TEXTURE_FILTER_TRILINEAR); }
            it = cache.emplace(def.iconPath, t).first;
        }
        return it->second;
    }
    const char* alias = nullptr;
    switch (def.category) {
        case ItemCategory::HEALTH_VIAL:    alias = "HealthVial"; break;
        case ItemCategory::MANA_VIAL:      alias = "ManaVial"; break;
        case ItemCategory::ENERGY_CRYSTAL: alias = "EnergyCrystal"; break;
        case ItemCategory::KEY:            alias = "Key"; break;
        case ItemCategory::COIN:           alias = "Coin"; break;
        case ItemCategory::POWERUP:        alias = "Powerup"; break;
        default: break;
    }
    return alias ? AssetMapper::Instance().GetTexture(alias) : Texture2D{};
}

void FitIcon(Texture2D t, Rectangle box, Color tint = WHITE) {
    if (t.id == 0 || t.width <= 0 || t.height <= 0) return;
    const float k = fminf(box.width / t.width, box.height / t.height);
    const float w = t.width * k, h = t.height * k;
    DrawTexturePro(t, {0, 0, (float)t.width, (float)t.height},
                   {box.x + (box.width - w) / 2, box.y + (box.height - h) / 2, w, h},
                   {0, 0}, 0.0f, tint);
}

// Where the in-world hotbar sits (authored art, else the plain fallback).
Rectangle HotbarRect() {
    Rectangle r{};
    SlotBarOptions opt;
    if (SlotBarScreenRect(opt, r)) return r;
    const float k = angelsui::BarScale();
    const float w = (float)(8 * (int)(50 * k) + 7 * (int)(4 * k));
    return {(GetScreenWidth() - w) * 0.5f, GetScreenHeight() - 70.0f * k, w, 50.0f * k};
}


}  // namespace

void InventoryBehaviour::DrawHud(const Camera3D& cam, int ticker, bool isCrouching, bool isSprinting) {
    // Respawn countdown (scoreboard-while-dead). Frame time rather than a passed
    // dt: DrawHud has no dt and every caller runs exactly once per frame.
    TickDeathState(GetFrameTime());

    static const bool hotbarHooked = [this] {
        oz::hotbar::Load();
        oz::hotbar::use = [this](int slot) {
            const int id = oz::hotbar::ids[slot];
            if (!id) return false;
            if (oz::rpg::ui::Open()) return true;         // 1-9 answer the dialogue there
            const int at = BackpackSlotOf(id);
            const ItemDBEntry* def = GetItemDef(id);
            if (at >= 0) UseBackpackItem(at);
            else if (def) Emit(std::string("No ") + def->name + " left");
            return true;
        };
        oz::hotbar::draw = [](int slot, float x, float y, float w, float h) {
            const ItemDBEntry* def = GetItemDef(oz::hotbar::ids[slot]);
            if (!def) return;
            int count = 0;
            for (const auto& b : gInventory.backpack)
                if (b.itemId == def->id) count += b.quantity;
            const float pad = w * 0.14f;
            FitIcon(ItemIcon(*def), {x + pad, y + pad, w - 2 * pad, h - 2 * pad},
                    count > 0 ? WHITE : Color{255, 255, 255, 80});
            const char* n = TextFormat("%d", count);
            const int fs = std::max(10, (int)(h * 0.24f));
            angelsui::TextShadow(n, x + w - MeasureText(n, fs) - 5, y + h - fs - 4, fs, WHITE);
        };
        return true;
    }();
    (void)hotbarHooked;
    const int sw = GetScreenWidth();
    const int sh = GetScreenHeight();
    float hudS = g_hudScale;
    if (hudS < 0.5f) hudS = 0.5f;
    if (hudS > 2.0f) hudS = 2.0f;
    // Unit frame, XP bar and weapon panel also grow with the window so they stay
    // readable above 1080p. Authored for a 900px-tall window.
    float ui = (float)sh / 900.0f;
    if (ui < 0.9f) ui = 0.9f;
    if (ui > 1.6f) ui = 1.6f;
    ui *= hudS;
    auto U = [ui](float v) { return (int)(v * ui + 0.5f); };

    if (m_xpFlashTimer > 0.0f) m_xpFlashTimer -= GetFrameTime();
    if (m_levelUpTimer > 0.0f) m_levelUpTimer -= GetFrameTime();

    // XP / level feedback detection. Both the single-player script path
    // (give_xp -> LEM::SetPlayerXP) and the networked path (Main.cpp copies
    // XP_UPDATE into the same LEM stats) land here, so one comparison covers
    // both. A level-up resets xp to 0, so the xp delta only reports gains
    // within a level; the level comparison reports the level itself.
    {
        auto& lem = LightningEntityManager::Instance();
        const int xpNow  = lem.GetPlayerXP();
        const int lvlNow = lem.GetPlayerLevel();
        if (m_lastXp < 0 || m_lastLevel < 0) {
            m_lastXp = xpNow;
            m_lastLevel = lvlNow;
        } else {
            if (xpNow > m_lastXp)  OnXpGain(xpNow - m_lastXp);
            if (lvlNow > m_lastLevel) OnLevelUp(lvlNow);
            m_lastXp = xpNow;
            m_lastLevel = lvlNow;
        }
    }

    auto& lem = LightningEntityManager::Instance();
    const bool panelFree = angelhud::PointerFree();
    const float base = angelhud::BaseScale();
    (void)base;

    // === Vitals (top left): winged HP / MP / PE bars and the XP bar ==========
    float leftY = 0.0f;
    {
        const float S = angelhud::Scale(angelhud::EL_VITALS);
        const EntityDef* vit = angelhud::ElementDef(angelhud::EL_VITALS);
        const float x = angelhud::defs::Num(vit, "left", 8) * S, W = angelhud::defs::Num(vit, "width", 370) * S;
        // One frame per "VitalBar" def, top to bottom in `order`.
        static angelhud::defs::List vitalBars{"VitalBar", {}};
        float y = vit ? angelhud::defs::Num(vit, "top", 6) * S : 6 * S, bottom = y;
        for (const EntityDef* d : angelhud::Visible(angelhud::EL_VITALS) ? vitalBars.Get()
                                                  : std::vector<const EntityDef*>{}) {
            namespace hd = angelhud::defs;
            const std::string source = hd::Str(d, "source");
            float v = 0.0f, mx = 0.0f;
            if (source == "health") { v = lem.GetPlayerHealth(); mx = lem.GetPlayerMaxHealth(); }
            else if (source == "mana") { v = lem.GetPlayerMana(); mx = lem.GetPlayerMaxMana(); }
            else if (source == "psychic") { v = lem.GetPlayerPsychicEnergy(); mx = lem.GetPlayerMaxPsychicEnergy(); }
            else if (source == "xp") { v = (float)lem.GetPlayerXP(); mx = (float)lem.GetPlayerXPToNext(); }
            const float w = W * hd::Num(d, "width", 1);
            const float aspect = hd::Num(d, "art_height", 1) / std::max(1.0f, hd::Num(d, "art_width", 1));
            const Rectangle dst = {x + hd::Num(d, "indent") * S, y, w, w * aspect};
            const Rectangle fill = hd::Window(d);
            angelhud::ArtBar(hd::Str(d, "art_empty").c_str(), hd::Str(d, "art_fill").c_str(), dst, fill,
                             mx > 0 ? v / mx : 0.0f, hd::Rgb(d, "color", {214, 172, 62, 255}));
            const int fs = std::max(9, (int)(hd::Num(d, "text_size", 13) * S));
            const std::string tag = hd::Str(d, "tag");
            const bool before = hd::Num(d, "tag_first") != 0;   // "XP 3 / 9" rather than "3 / 9 HP"
            const char* val = before ? TextFormat("%s %d / %d", tag.c_str(), (int)v, (int)mx)
                                     : TextFormat("%d / %d %s", (int)v, (int)mx, tag.c_str());
            const float tx = hd::Num(d, "text_centered") != 0
                ? dst.x + (fill.x + fill.width * 0.5f) * dst.width - MeasureText(val, fs) * 0.5f
                : dst.x + (fill.x + fill.width) * dst.width - 8 * S - MeasureText(val, fs);
            angelsui::TextShadow(val, tx, dst.y + (fill.y + fill.height * 0.5f) * dst.height - fs * 0.5f, fs, WHITE);
            // The level number sits in the orb of the bar that asks for it.
            if (hd::Num(d, "level_badge") != 0)
                angelsui::TextCentered(TextFormat("%d", lem.GetPlayerLevel()),
                                       dst.x + dst.width * hd::Num(d, "badge_x", 0.158f),
                                       dst.y + dst.height * 0.50f - 9 * S, std::max(10, (int)(18 * S)),
                                       {255, 232, 170, 255});
            const float ft = fminf(1.0f, fmaxf(0.0f, m_xpFlashTimer / 0.6f));
            if (source == "xp" && ft > 0.0f && m_xpFlashGain > 0)
                angelsui::TextShadow(TextFormat("+%d XP", m_xpFlashGain), dst.x + dst.width + 6 * S,
                                     dst.y + dst.height * 0.35f, std::max(10, (int)(13 * S)),
                                     {255, 240, 160, (unsigned char)(255 * ft)});
            bottom = dst.y + dst.height;
            y += hd::Num(d, "advance", 50) * S;
        }

        angelhud::Resizable(angelhud::EL_VITALS, {x, 6 * S, W, bottom});
        leftY = bottom + 4 * S;
        if (isCrouching || isSprinting) {
            angelsui::TextShadow(isCrouching ? "CROUCHING" : "SPRINTING", x + 30 * S, leftY, (int)(12 * S),
                                 isCrouching ? Color{120, 200, 255, 255} : Color{255, 210, 120, 255});
        }
        leftY += 20 * S;
    }

    // === Action bar extras: quick backpack above, cast bar below =============
    {
        const float S = angelhud::Scale(angelhud::EL_ACTIONBAR);
        const Rectangle hb = HotbarRect();
        angelhud::Resizable(angelhud::EL_ACTIONBAR, hb);

        namespace hd = angelhud::defs;
        const EntityDef* act = angelhud::ElementDef(angelhud::EL_ACTIONBAR);
        const float cell = hd::Num(act, "quick_cell", 44) * S, gap = hd::Num(act, "quick_gap", 4) * S;
        constexpr int kQuickMax = 12;
        const int quick = std::max(0, std::min(kQuickMax, (int)hd::Num(act, "quick_slots", 6)))
                          * (angelhud::Visible(angelhud::EL_ACTIONBAR) ? 1 : 0);
        int shown = 0;
        int slots[kQuickMax];
        for (int i = 0; i < BACKPACK_SLOTS && shown < quick; i++)
            if (gInventory.backpack[i].itemId >= 0 && gInventory.backpack[i].quantity > 0 &&
                GetItemDef(gInventory.backpack[i].itemId))
                slots[shown++] = i;
        const float stripW = quick * cell + std::max(0, quick - 1) * gap;
        const float sx = hb.x + hb.width - stripW, sy = hb.y - cell - 6 * S;
        const Rectangle tab = {sx + stripW - 150 * S, sy - 20 * S, 150 * S, 19 * S};
        if (quick > 0) angelhud::Img(hd::Str(act, "art_quick_tab", "ui_quick_backpack_tab").c_str(), tab);
        angelsui::TextCentered(quick > 0 && act ? act->title.c_str() : "", tab.x + tab.width / 2, tab.y + 5 * S,
                               std::max(8, (int)(10 * S)), angelsui::kTextSoft);
        angelhud::Claim({sx, tab.y, stripW, hb.y - tab.y});
        for (int n = 0; n < quick; n++) {
            const Rectangle r = {sx + n * (cell + gap), sy, cell, cell};
            const bool hover = panelFree && CheckCollisionPointRec(GetMousePosition(), r);
            angelhud::Box(hover ? "slot_hover" : "slot_normal", r);
            if (n >= shown) continue;
            const int i = slots[n];
            const ItemDBEntry* def = GetItemDef(gInventory.backpack[i].itemId);
            const Texture2D t = ItemIcon(*def);
            if (t.id > 0) FitIcon(t, {r.x + 5 * S, r.y + 5 * S, r.width - 10 * S, r.height - 10 * S});
            else angelsui::TextFit(def->name, r.x + 3, r.y + r.height / 2 - 5, 10, r.width - 6, angelsui::kText);
            const int q = gInventory.backpack[i].quantity;
            if (q > 1) {
                const char* qt = TextFormat("%d", q);
                const int fs = std::max(9, (int)(11 * S));
                angelsui::TextShadow(qt, r.x + r.width - MeasureText(qt, fs) - 3 * S, r.y + r.height - fs - 2 * S, fs, WHITE);
            }
            if (hover) angelsui::TextCentered(def->name, r.x + r.width / 2, sy - 34 * S,
                                              std::max(10, (int)(12 * S)), angelsui::kText);
            if (angelhud::Clicked(r)) UseBackpackItem(i);
        }

        // Cast bar, under the hotbar, while a spell winds up.
        std::string spell;
        float t = 0.0f, dur = 0.0f;
        if (lem.CurrentCast(spell, t, dur)) {
            const EntityDef* cast = hd::Find("Hud_CastBar");
            const float w = hd::Num(cast, "width", 390) * S;
            const float aspect = hd::Num(cast, "art_height", 100) / std::max(1.0f, hd::Num(cast, "art_width", 889));
            const Rectangle r = {hb.x + (hb.width - w) * 0.5f, hb.y + hb.height + 1, w, w * aspect};
            const Rectangle f = hd::Window(cast);
            angelhud::ArtBar(hd::Str(cast, "art_empty", "ui_cast_empty").c_str(),
                             hd::Str(cast, "art_fill", "ui_cast_fill").c_str(), r, f, t / dur,
                             hd::Rgb(cast, "color", {120, 200, 255, 255}));
            const int fs = std::max(9, (int)(12 * S));
            const char* label = TextFormat("CASTING: %s  (%.1fs / %.1fs)", angelsui::PrettyName(spell).c_str(), t, dur);
            angelsui::TextShadow(label, r.x + (f.x + f.width * 0.5f) * w - MeasureText(label, fs) * 0.5f,
                                 r.y + (f.y + f.height * 0.5f) * r.height - fs * 0.5f, fs, WHITE);
        }
    }

    // === Weapon / ammo widget (bottom right) =================================
    if (angelhud::Visible(angelhud::EL_WEAPON)) {
        const float S = angelhud::Scale(angelhud::EL_WEAPON);
        EntityInstance* sel = lem.SelectedEntity();
        const std::string name = (sel && sel->def) ? angelsui::PrettyName(sel->def->name)
                                                   : std::string("Empty");
        float ammo = -1.0f, mag = -1.0f;
        if (sel && sel->def && sel->def->type == EntityType::WEAPON) {
            auto ait = sel->runtimeStats.find("ammo");
            auto mit = sel->runtimeStats.find("magazine");
            if (ait != sel->runtimeStats.end() && mit != sel->runtimeStats.end()) {
                ammo = ait->second;
                mag = mit->second;
            }
        }
        const Rectangle bar = HotbarRect();
        const EntityDef* wd = angelhud::ElementDef(angelhud::EL_WEAPON);
        const float aspect = angelhud::defs::Num(wd, "art_height", 138) /
                             std::max(1.0f, angelhud::defs::Num(wd, "art_width", 357));
        const float w = fminf(angelhud::defs::Num(wd, "width", 270) * S,
                              fmaxf(150.0f, sw - (bar.x + bar.width) - 14.0f)), h = w * aspect;
        const Rectangle r = {sw - w - 10 * S, sh - h - 10 * S, w, h};
        angelhud::Resizable(angelhud::EL_WEAPON, r);
        if (!angelhud::Img(angelhud::defs::Str(wd, "art", "ui_weapon_widget").c_str(), r)) angelhud::Box("slot_normal", r);
        if (sel && sel->def && sel->iconIdx >= 0)
            if (Texture2D* icon = (Texture2D*)lem.GetIcon(sel->iconIdx))
                FitIcon(*icon, {r.x + w * 0.09f, r.y + h * 0.17f, w * 0.42f, h * 0.66f});
        angelsui::TextShadow(TextFormat("%d  %s", lem.SelectedSlot() + 1, name.c_str()), r.x + 8 * S,
                             r.y - 15 * S, std::max(10, (int)(12 * S)), angelsui::kText);
        const bool low = ammo >= 0.0f && mag > 0.0f && ammo <= mag * 0.25f;
        const float right = r.x + w * 0.91f;
        if (ammo >= 0.0f) {
            const Color col = ammo <= 0.0f ? Color{255, 80, 70, 255}
                            : low          ? Color{255, 180, 80, 255} : WHITE;
            const char* big = TextFormat("%.0f", ammo);
            const char* rest = TextFormat("/ %.0f", mag);
            const int bigFs = (int)(30 * S), restFs = (int)(13 * S);
            const float restX = right - MeasureText(rest, restFs);
            angelsui::TextShadow(rest, restX, r.y + h * 0.31f, restFs, angelsui::kTextDim);
            angelsui::TextShadow(big, restX - MeasureText(big, bigFs) - 6 * S, r.y + h * 0.20f, bigFs, col);
            // One pip per round, grouped down to at most 15.
            const int pips = std::max(1, std::min((int)angelhud::defs::Num(wd, "max_pips", 15), (int)mag));
            const float px0 = r.x + w * 0.59f, pw = (right - px0) / pips;
            const int lit = (int)std::ceil(pips * ammo / std::max(1.0f, mag));
            for (int i = 0; i < pips; i++)
                DrawRectangleRec({px0 + i * pw, r.y + h * 0.60f, fmaxf(1.0f, pw - 2 * S), h * 0.17f},
                                 i < lit ? (low ? Color{240, 150, 70, 255} : Color{196, 214, 240, 255})
                                         : Color{52, 66, 92, 255});
            if (ammo <= 0.0f || low)
                angelsui::TextShadow(ammo <= 0.0f ? "EMPTY" : "LOW AMMO", r.x + w * 0.59f, r.y + h * 0.80f,
                                     std::max(8, (int)(9 * S)), col);
        } else {
            angelsui::TextCentered(sel && sel->def ? "READY" : "-", r.x + w * 0.75f, r.y + h * 0.42f,
                                   (int)(13 * S), angelsui::kTextDim);
        }

        // Stashed overflow weapons: queued, not lost, so say how to collect them.
        const int stashed = lem.StashedWeaponCount();
        if (stashed > 0) {
            const char* msg = TextFormat("%d weapon(s) stored - free a hotbar slot", stashed);
            angelsui::TextShadow(msg, sw - MeasureText(msg, (int)(12 * S)) - 14 * S, r.y - 34 * S,
                                 (int)(12 * S), {255, 190, 90, 255});
        }
    }

    // === Bottom left: utility bar with the mini chat above it ================
    {
        const float room = fmaxf(160.0f, HotbarRect().x - 16.0f);
        const float top = angelhud::DrawUtilityBar(8, (float)sh - 8, room);
        angelhud::DrawChat(10, top - 6, room - 2);
    }

    // === Group frames (co-op) ================================================
    if (m_client && m_client->is_connected()) {
        std::vector<angelhud::Member> members;
        const auto totals = m_client->score_totals();
        for (const auto& rp : m_client->remote_players()) {
            if (!rp.active) continue;
            angelhud::Member m;
            const auto it = totals.find(rp.player_id);
            m.name = (it != totals.end() && it->second.name[0] != '\0')
                         ? std::string(it->second.name)
                         : std::string(TextFormat("Player %u", (unsigned)rp.player_id));
            m.health = rp.health;
            m.maxHealth = fmaxf(100.0f, rp.health);
            m.distance = Vector3Distance(cam.position, {rp.position.x, rp.position.y, rp.position.z});
            members.push_back(m);
        }
        std::sort(members.begin(), members.end(),
                  [](const angelhud::Member& a, const angelhud::Member& b) { return a.name < b.name; });
        angelhud::DrawGroup(10, leftY, members);
    }

    if (angelhud::g_state.freeHeld) {
        const std::string key = Keybinds::KeyName(Keybinds::Key(GameAction::FreeCursor));
        const std::string lines[2] = {
            "Mouse free while " + key + " is held  -  wheel over a HUD element resizes it",
            key + " + / - resizes all   -   " + key + " + 0 resets"};
        const int fs = std::max(10, (int)(12 * angelhud::BaseScale()));
        const int tw = std::max(MeasureText(lines[0].c_str(), fs), MeasureText(lines[1].c_str(), fs));
        DrawRectangle((sw - tw) / 2 - 10, 6, tw + 20, fs * 2 + 16, {7, 11, 23, 215});
        for (int i = 0; i < 2; i++)
            DrawText(lines[i].c_str(), (sw - MeasureText(lines[i].c_str(), fs)) / 2,
                     11 + i * (fs + 5), fs, angelsui::kTextSoft);
    }

    // Scoreboard (top-right, below position/rotation).
    //
    // Hidden while the full F1 panel is up - two copies of the same table on one
    // screen is noise, and the panel is the one the player asked for.
    // NOTE: these two blocks used to `return` when there was no client, which in
    // single-player skipped EVERYTHING after them - objectives, the match banner,
    // the level-up banner and the coordinate readout. A missing client is a
    // reason to skip the scoreboard, not to abandon the rest of the HUD.
    // Also hidden during the intermission, when the full table is forced open.
    if (m_client && !m_dead && !Keybinds::Down(GameAction::Scoreboard) && !m_client->match_over()) {
        // Sorted copy: the map's iteration order is arbitrary, so these rows used
        // to change places as players joined and never agreed with the panel.
        const auto scores = m_client->scores();
        if (!scores.empty()) {
            const auto totals = m_client->score_totals();
            const uint32_t myId = m_client->has_player_id() ? m_client->player_id() : UINT32_MAX;
            std::vector<std::pair<uint32_t, net::ScoreStateData>> rows(scores.begin(), scores.end());
            std::sort(rows.begin(), rows.end(),
                      [](const auto& a, const auto& b) {
                          if (a.second.score != b.second.score)
                              return a.second.score > b.second.score;
                          return a.first < b.first;
                      });
            int sbX = sw - (int)(200 * hudS);
            int sbY = (int)(60 * hudS);
            int rowH = (int)(18 * hudS);
            int sbH = (int)rows.size() * rowH + (int)(8 * hudS);
            DrawRectangle(sbX - (int)(4 * hudS), sbY - (int)(4 * hudS),
                          (int)(196 * hudS), sbH, (Color){0, 0, 0, 160});
            int row = 0;
            for (const auto& [pid, ss] : rows) {
                // Name when the server sends the totals tail, otherwise the old
                // P<id>. Truncated so a long name cannot run under the score.
                char label[24];
                auto it = totals.find(pid);
                if (it != totals.end() && it->second.name[0] != '\0')
                    snprintf(label, sizeof label, "%s", it->second.name);
                else
                    snprintf(label, sizeof label, "P%u", (unsigned)pid);
                label[14] = '\0';
                const Color c = (pid == myId)           ? (Color){255, 235, 180, 255}
                              : (ss.team == 1)          ? (Color){100, 200, 255, 255}
                                                        : (Color){255, 200, 100, 255};
                DrawTextEx(GetFontDefault(), label,
                           {(float)sbX, (float)(sbY + row * rowH)}, 14.0f * hudS, 1.0f, c);
                DrawTextEx(GetFontDefault(), TextFormat("%d", ss.score),
                           {(float)(sbX + (int)(124 * hudS)), (float)(sbY + row * rowH)},
                           14.0f * hudS, 1.0f, c);
                row++;
            }
        }
    }

    // Objectives. Co-op mirrors the server's OBJECTIVE_STATE; single-player
    // uses the local store GameManager seeds when a mission is bound — offline
    // there is no server to seed or advance one, and this block used to read
    // only the server mirror, so a campaign mission showed nothing at all.
    {
        const int serverWorld = m_client ? m_client->server_world_index() : -1;
        const Color kObjDone{120, 220, 120, 255};
        const Color kObjTodo{220, 220, 220, 255};
        int ox = sw - (int)(250 * hudS), oy = (int)(230 * hudS);
        bool drew = false;

        auto stripPrefix = [](const std::string& id) -> std::string {
            static const std::string kPrefix = "Objective_";
            return id.rfind(kPrefix, 0) == 0 ? id.substr(kPrefix.size()) : id;
        };

        if (angelhud::g_showObjectives && m_client && serverWorld >= 0) {
            auto objs = m_client->objectives(serverWorld);
            if (!objs.empty()) {
                DrawTextEx(GetFontDefault(), "OBJECTIVES", {(float)ox, (float)oy},
                           14.0f * hudS, 1.0f, (Color){255, 220, 140, 255});
                oy += (int)(20 * hudS);
                for (const auto& o : objs) {
                    const bool done = o.target > 0 && o.progress >= o.target;
                    DrawTextEx(GetFontDefault(), TextFormat("%s  %d/%d", stripPrefix(o.id).c_str(),
                                                            o.progress, o.target),
                               {(float)ox, (float)oy}, 13.0f * hudS, 1.0f,
                               done ? kObjDone : kObjTodo);
                    oy += (int)(16 * hudS);
                }
                drew = true;
            }
        }

        auto& gm = oz::game::GameManager::Instance();
        if (angelhud::g_showObjectives && !drew && gm.Loaded() && !gm.ActiveObjectives().empty()) {
            auto& os = oz::events::ObjectiveSystem::Instance();
            DrawTextEx(GetFontDefault(), "OBJECTIVES", {(float)ox, (float)oy},
                       14.0f * hudS, 1.0f, (Color){255, 220, 140, 255});
            oy += (int)(20 * hudS);
            for (const auto& o : gm.ActiveObjectives()) {
                const auto* st = os.Get(o.id);
                const int progress = st ? st->progress : 0;
                const bool done = st && st->complete;
                const char* verb = (o.type == "collect") ? "Collect"
                                 : (o.type == "kill")    ? "Kill"
                                                         : "Do";
                const char* label = o.target.empty() ? "targets" : o.target.c_str();
                DrawTextEx(GetFontDefault(), TextFormat("%s %s  %d/%d", verb, label, progress, o.count),
                           {(float)ox, (float)oy}, 13.0f * hudS, 1.0f, done ? kObjDone : kObjTodo);
                oy += (int)(16 * hudS);
            }
        }
        if (angelhud::g_showObjectives) oy = (int)oz::rpg::ui::DrawTracker((float)ox, (float)oy, hudS);
    }

    // Match over: no separate banner any more. The full scoreboard is forced
    // open for the whole intermission (see the end of this function) and names
    // the winner and the countdown itself. The old banner faded out after 4 s
    // and read "Team 0 wins!" in every Deathmatch.

    // Level up notification (center top)
    if (m_levelUpTimer > 0.0f) {
        float lt = m_levelUpTimer / 2.5f;
        if (lt < 0.0f) lt = 0.0f;
        int ftSize = (int)(28.0f * hudS);
        const char* lvlMsg = TextFormat("LEVEL UP! - Lv.%d", m_levelUpLevel);
        int lw = MeasureText(lvlMsg, ftSize);
        Color lc = {255, 230, 150, (unsigned char)(255 * (lt > 0.2f ? 1.0f : lt / 0.2f))};
        DrawRectangle((sw - lw - 40) / 2, (int)(18 * hudS), lw + 40, (int)(36 * hudS), (Color){15, 15, 25, (unsigned char)(160 * lt)});
        DrawRectangleLines((sw - lw - 40) / 2, (int)(18 * hudS), lw + 40, (int)(36 * hudS), lc);
        DrawText(lvlMsg, (sw - lw) / 2, (int)(26 * hudS), ftSize, lc);
    }

    // Coordinates (top-right) - keep visible for debugging
    float yaw = -atan2f(cam.target.x - cam.position.x, cam.target.z - cam.position.z) * RAD2DEG;
    float pitch = asinf((cam.target.y - cam.position.y) /
        Vector3Distance(cam.position, cam.target)) * RAD2DEG;
    int rx = sw - (int)(290 * hudS);
    DrawTextEx(GetFontDefault(), TextFormat("Pos: %.1f %.1f %.1f", cam.position.x, cam.position.y, cam.position.z),
               {(float)rx, 10.0f}, 12.0f * hudS, 1.0f, Fade(LIGHTGRAY, 0.6f));
    DrawTextEx(GetFontDefault(), TextFormat("Rot: %.0f %.0f", yaw, pitch),
               {(float)rx, 10.0f + 16.0f * hudS}, 12.0f * hudS, 1.0f, Fade(LIGHTGRAY, 0.6f));
    if (m_client && m_client->is_connected())
        DrawText(TextFormat("Ping: %dms", m_client->get_ping_ms()), rx, (int)(10 + 32 * hudS), (int)(12 * hudS), GREEN);
    if ((ticker % 60) == 0) {
        fprintf(stderr, "POS: %.1f %.1f %.1f  ROT: %.0f %.0f\n",
                cam.position.x, cam.position.y, cam.position.z, yaw, pitch);
    }

    // Arena scoreboard: held, not toggled (F1), so it can be glanced at mid-fight
    // without a second keypress to dismiss it.
    //
    // During the intermission it is up whether or not F1 is held: the result is
    // what the next ten seconds are for. While DEAD it is up too - that is the
    // one moment a player has nothing else to do, and the old build left them
    // staring at an empty screen for the whole respawn delay.
    if (Keybinds::Down(GameAction::Scoreboard) || m_dead ||
        (m_client && m_client->match_over()))
        DrawScoreboard();

    // Respawn countdown, on top of the panel it is describing.
    if (m_dead && m_deathCountdown > 0.0f) {
        const int secs = (int)std::ceil(m_deathCountdown);
        const char* line = TextFormat("Respawning in %d", secs);
        const int tw = MeasureText(line, 20);
        DrawText(line, GetScreenWidth() / 2 - tw / 2,
                 GetScreenHeight() / 2 + (int)(90 * hudS), 20, (Color){255, 230, 190, 235});
    }
}

// ---------------------------------------------------------------------------
// Full scoreboard (hold F1)
//
// Reads SCORE_STATE. The server broadcasts EVERY player's row to every player
// (it used to send each row only to the player it named, so a client's table
// could never hold a peer), and the name/kills/deaths columns come from the
// packet's optional totals tail - an older server leaves them blank and the row
// degrades to "P<id> <score>".
// ---------------------------------------------------------------------------
void InventoryBehaviour::DrawScoreboard() {
    if (!m_client) return;

    float hudS = g_hudScale;
    if (hudS < 0.5f) hudS = 0.5f;
    if (hudS > 2.0f) hudS = 2.0f;
    int sw = GetScreenWidth(), sh = GetScreenHeight();

    struct Row {
        uint32_t id;
        int score;
        int team;
        uint32_t kills;
        uint32_t deaths;
        std::string name;
    };
    std::vector<Row> rows;
    const auto scores = m_client->scores();
    const auto totals = m_client->score_totals();
    rows.reserve(scores.size());
    for (const auto& [id, ss] : scores) {
        Row r{id, ss.score, ss.team, 0, 0, std::string()};
        auto it = totals.find(id);
        if (it != totals.end()) {
            r.kills = it->second.kills;
            r.deaths = it->second.deaths;
            r.name.assign(it->second.name);
        }
        if (r.name.empty()) r.name = TextFormat("P%u", id);
        rows.push_back(std::move(r));
    }
    std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) {
        if (a.score != b.score) return a.score > b.score;
        if (a.kills != b.kills) return a.kills > b.kills;
        return a.name < b.name;
    });

    const bool matchOver = m_client->match_over();
    const uint32_t myId = m_client->has_player_id() ? m_client->player_id() : UINT32_MAX;

    const int panelW = std::min((int)(720 * hudS), sw - 40);
    const int rowH = (int)(22 * hudS);
    const int headerH = (int)(52 * hudS);
    const int footerH = matchOver ? (int)(56 * hudS) : 0;   // winner + countdown
    const int panelH = headerH + (int)(rows.size() * rowH) + (int)(16 * hudS) + footerH;
    const int x = (sw - panelW) / 2;
    const int y = (sh - panelH) / 2;

    DrawRectangle(x, y, panelW, panelH, (Color){8, 10, 16, 225});
    DrawRectangleLinesEx({(float)x, (float)y, (float)panelW, (float)panelH},
                         (float)std::max(1.0f, 2.0f * hudS), (Color){180, 140, 80, 255});

    DrawTextEx(GetFontDefault(), matchOver ? "MATCH OVER" : "SCOREBOARD",
               {(float)(x + 14 * hudS), (float)(y + 10 * hudS)},
               18.0f * hudS, 1.0f, (Color){255, 220, 150, 255});
    if (rows.empty())
        DrawTextEx(GetFontDefault(), "waiting for the server...",
                   {(float)(x + 14 * hudS), (float)(y + 32 * hudS)}, 12.0f * hudS, 1.0f,
                   (Color){160, 170, 190, 255});

    // Columns: PLAYER | SCORE | K | D | TEAM
    const int colName  = x + (int)(16 * hudS);
    const int colScore = x + panelW - (int)(230 * hudS);
    const int colKills = x + panelW - (int)(150 * hudS);
    const int colDeath = x + panelW - (int)(110 * hudS);
    const int colTeam  = x + panelW - (int)(62 * hudS);
    const int headY    = y + (int)(34 * hudS);

    if (!rows.empty()) {
        DrawTextEx(GetFontDefault(), "PLAYER", {(float)colName, (float)headY}, 11.0f * hudS, 1.0f,
                   (Color){150, 160, 175, 255});
        DrawTextEx(GetFontDefault(), "SCORE", {(float)colScore, (float)headY}, 11.0f * hudS, 1.0f,
                   (Color){150, 160, 175, 255});
        DrawTextEx(GetFontDefault(), "K", {(float)colKills, (float)headY}, 11.0f * hudS, 1.0f,
                   (Color){150, 160, 175, 255});
        DrawTextEx(GetFontDefault(), "D", {(float)colDeath, (float)headY}, 11.0f * hudS, 1.0f,
                   (Color){150, 160, 175, 255});
        DrawTextEx(GetFontDefault(), "TEAM", {(float)colTeam, (float)headY}, 11.0f * hudS, 1.0f,
                   (Color){150, 160, 175, 255});
    }

    int rowY = headY + (int)(20 * hudS);
    for (const auto& r : rows) {
        // Own row stands out: the player needs to find themselves instantly.
        const bool own = (myId == r.id);
        if (own)
            DrawRectangle(x + (int)(6 * hudS), rowY - (int)(2 * hudS),
                          panelW - (int)(12 * hudS), rowH, (Color){60, 50, 25, 200});
        // Team 0 warm, 1 cool; free-for-all rows are dimmed neutral.
        const Color c = (r.team == 0) ? (Color){255, 210, 130, 255}
                      : (r.team == 1) ? (Color){130, 200, 255, 255}
                                      : (Color){215, 220, 230, 255};
        DrawTextEx(GetFontDefault(), r.name.c_str(), {(float)colName, (float)rowY}, 14.0f * hudS, 1.0f, c);
        DrawTextEx(GetFontDefault(), TextFormat("%d", r.score), {(float)colScore, (float)rowY},
                   14.0f * hudS, 1.0f, c);
        DrawTextEx(GetFontDefault(), TextFormat("%u", (unsigned)r.kills), {(float)colKills, (float)rowY},
                   14.0f * hudS, 1.0f, c);
        DrawTextEx(GetFontDefault(), TextFormat("%u", (unsigned)r.deaths), {(float)colDeath, (float)rowY},
                   14.0f * hudS, 1.0f, c);
        DrawTextEx(GetFontDefault(), (r.team < 0) ? "-" : TextFormat("%d", r.team),
                   {(float)colTeam, (float)rowY}, 14.0f * hudS, 1.0f, c);
        rowY += rowH;
    }

    // Match over: the server's result is authoritative. A free-for-all names
    // the winning PLAYER (winning_player(), from SCORE_STATE's match tail); a
    // team mode names the team; anything else is a draw. Only a server that
    // predates the tail leaves winning_player() unset in a Deathmatch, and then
    // the old team line is the best that can be said.
    if (matchOver) {
        std::string head;
        const uint32_t wp = m_client->winning_player();
        if (wp != UINT32_MAX) {
            if (wp == myId) {
                head = "YOU WIN!";
            } else {
                std::string who = TextFormat("P%u", (unsigned)wp);
                for (const auto& r : rows)
                    if (r.id == wp) { who = r.name; break; }
                head = who + " WINS!";
            }
        } else {
            const int wt = m_client->winning_team();
            head = (wt < 0) ? "DRAW" : std::string(TextFormat("TEAM %d WINS!", wt));
        }
        DrawTextEx(GetFontDefault(), head.c_str(), {(float)colName, (float)(rowY + 6 * hudS)},
                   20.0f * hudS, 1.0f, (Color){255, 230, 160, 255});
        const float left = m_client->intermission_left();
        if (left > 0.0f)
            DrawTextEx(GetFontDefault(),
                       TextFormat("Next match in %d", (int)std::ceil(left)),
                       {(float)colName, (float)(rowY + 32 * hudS)}, 14.0f * hudS, 1.0f,
                       (Color){170, 180, 200, 255});
    }
}

// ---------------------------------------------------------------------------
// Inventory Overlay (Diablo I style)
// ---------------------------------------------------------------------------
bool InventoryBehaviour::DrawOverlay(const Camera3D& cam) {
    const int sw = GetScreenWidth();
    const int sh = GetScreenHeight();

    // --- Scaling -------------------------------------------------------------
    // One factor for the whole panel: the user's UI scale times an automatic fit,
    // never larger than the window.
    const float baseW = 780.0f, baseH = 560.0f;
    float ui = g_hudScale;
    if (ui < 0.5f) ui = 0.5f;
    if (ui > 2.0f) ui = 2.0f;
    const float fitW = (float)(sw - 32) / baseW;
    const float fitH = (float)(sh - 32) / baseH;
    const float fit  = fitW < fitH ? fitW : fitH;
    float S = fit * 0.82f * ui * angelhud::ClampScale(angelhud::EL_PANELS, angelhud::g_layout.scale[angelhud::EL_PANELS]);
    if (S < 0.75f) S = 0.75f;
    if (S > fit)  S = fit;

    auto FS = [S](float v) { int r = (int)(v * S + 0.5f); return r < 1 ? 1 : r; };

    const int panel_w = FS(baseW);
    const int panel_h = FS(baseH);
    const int px = (sw - panel_w) / 2;
    const int py = (sh - panel_h) / 2;

    // Layout shared by the draw pass and the drag hit-test, so they cannot drift.
    auto eqRowRect = [&](int row) {
        return Rectangle{(float)(px + FS(16)), (float)(py + FS(72) + row * FS(42)),
                         (float)FS(178), (float)FS(39)};
    };
    auto eqRect = [&](int slot) { return eqRowRect(EquipSlotInfos()[slot].row); };
    const int cellSize = FS(48), cellGap = FS(4);
    const int bx = px + FS(206), by = py + FS(76);
    auto bpRect = [&](int i) {
        return Rectangle{(float)(bx + (i % BACKPACK_COLS) * (cellSize + cellGap)),
                         (float)(by + (i / BACKPACK_COLS) * (cellSize + cellGap)),
                         (float)cellSize, (float)cellSize};
    };

    auto& lem = LightningEntityManager::Instance();

    auto iconFor = [](const ItemDBEntry& def) { return ItemIcon(def); };
    auto drawIcon = [](Texture2D t, Rectangle box, Color tint) { FitIcon(t, box, tint); };

    // === Drag-and-drop: resolve an in-flight drag before drawing ===
    // Press on an occupied cell starts a drag; the release is resolved here.
    // A drag only lands on the kind it started from (item ids and entity
    // instances are not interchangeable). Right-click cancels.
    // A release outside the cells is settled after the hotbar has been laid out.
    int released = -1;
    if (m_dragKind != DragKind::NONE) {
        const Vector2 mp = GetMousePosition();
        if (IsMouseButtonPressed(MOUSE_BUTTON_RIGHT)) {
            m_dragKind = DragKind::NONE;
            m_dragSlot = -1;
        } else if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) {
            if (m_dragKind == DragKind::BACKPACK) {
                // Dropping gear on its equipment row wears it.
                const ItemDBEntry* dragged = GetItemDef(gInventory.backpack[m_dragSlot].itemId);
                if (dragged && IsGearItem(*dragged) &&
                    CheckCollisionPointRec(mp, eqRect((int)dragged->equipSlot)))
                    EquipFromBackpack(m_dragSlot);
                else
                    released = m_dragSlot;
                for (int i = 0; i < BACKPACK_SLOTS; i++) {
                    if (CheckCollisionPointRec(mp, bpRect(i)) &&
                        (i < BackpackCapacity() || gInventory.backpack[i].itemId >= 0)) {
                        if (i != m_dragSlot) gInventory.MoveBackpack(m_dragSlot, i);
                        released = -1;
                        break;
                    }
                }
            } else {
                // Dragged off its row into the bag: take it off.
                for (int i = 0; i < BACKPACK_SLOTS; i++)
                    if (CheckCollisionPointRec(mp, bpRect(i))) {
                        UnequipToBackpack(m_dragSlot);
                        break;
                    }
                for (int i = 0; i < EQUIP_SLOT_COUNT; i++) {
                    if (CheckCollisionPointRec(mp, eqRect(i))) {
                        // Every piece has one slot, so rows cannot be swapped
                        // for tiered gear.
                        int worn[EQUIP_SLOT_COUNT];
                        lem.WornGearIds(worn);
                        if (i != m_dragSlot && !worn[m_dragSlot] && !worn[i])
                            lem.EquipmentSwap(m_dragSlot, i);
                        break;
                    }
                }
            }
            m_dragKind = DragKind::NONE;
            m_dragSlot = -1;
        }
        if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT) &&
            !IsMouseButtonPressed(MOUSE_BUTTON_LEFT) &&
            !IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) {
            m_dragKind = DragKind::NONE;
            m_dragSlot = -1;
        }
    }

    // === Panel chrome ===
    DrawRectangle(0, 0, sw, sh, (Color){0, 0, 0, 150});
    const Rectangle win = {(float)px, (float)py, (float)panel_w, (float)panel_h};
    angelhud::Window(win, (float)FS(42));
    angelhud::Resizable(angelhud::EL_PANELS, win);
    DrawText("INVENTORY", px + FS(20), py + FS(11), FS(20), angelsui::kText);
    const bool close = angelsui::WinButton(
        {(float)(px + panel_w - FS(34)), (float)(py + FS(9)), (float)FS(24), (float)FS(24)}, 2);
    {
        const char* coinTxt = TextFormat("Coins: %d", gInventory.coins);
        DrawText(coinTxt, px + panel_w - FS(48) - MeasureText(coinTxt, FS(16)), py + FS(13),
                 FS(16), GOLD);
    }

    auto header = [&](const char* t, int x) {
        DrawText(t, x, py + FS(56), FS(12), angelsui::kEdge);
    };
    header("EQUIPMENT", px + FS(20));
    header("BACKPACK", bx);

    int hoveredEq = -1;
    int hoveredBp = -1;
    int hoveredHotbar = -1;
    const Vector2 mouse = GetMousePosition();

    // === Equipment ===
    for (int i = 0; i < EQUIP_SLOT_COUNT; i++) {
        const int idx = lem.EquipmentAt(i);
        const bool owned = (idx >= 0 && lem.Get(idx) && lem.Get(idx)->owned);
        const Rectangle r = eqRect(i);
        const bool hover = CheckCollisionPointRec(mouse, r);
        if (hover && owned) hoveredEq = i;
        if (hover && owned && IsMouseButtonPressed(MOUSE_BUTTON_LEFT) &&
            m_dragKind == DragKind::NONE) {
            m_dragKind = DragKind::EQUIPMENT;
            m_dragSlot = i;
        }
        if (hover && owned && IsMouseButtonPressed(MOUSE_BUTTON_RIGHT)) {
            UnequipToBackpack(i);
            m_dragKind = DragKind::NONE;
            m_dragSlot = -1;
        }
        const bool target = (m_dragKind == DragKind::EQUIPMENT && m_dragSlot != i && hover);
        const Rectangle iconBox = {r.x + FS(2), r.y + FS(2), r.height - FS(4), r.height - FS(4)};
        angelhud::Box("button_default", r, owned ? WHITE : Color{180, 185, 200, 255});
        angelhud::Box(owned ? "slot_equipped" : "slot_normal", iconBox);
        if (target) DrawRectangleLinesEx(r, 2, GREEN);
        else if (hover) DrawRectangleLinesEx(r, 1, angelsui::kEdge);
        const float textX = iconBox.x + iconBox.width + FS(7);
        DrawText(EquipSlotInfos()[i].label.c_str(), (int)textX, (int)r.y + FS(6), FS(10), angelsui::kTextDim);
        const EntityInstance* e = (idx >= 0) ? lem.Get(idx) : nullptr;
        angelsui::TextFit((owned && e && e->def) ? angelsui::PrettyName(e->def->name) : "-",
                          textX, r.y + FS(21), FS(12), r.x + r.width - textX - FS(6),
                          owned ? angelsui::kText : angelsui::kTextDim);
        if (owned && e && e->iconIdx >= 0) {
            if (Texture2D* t = (Texture2D*)lem.GetIcon(e->iconIdx))
                drawIcon(*t, {iconBox.x + FS(3), iconBox.y + FS(3), iconBox.width - FS(6), iconBox.height - FS(6)},
                         WHITE);
        }
    }
    // Weapon row: what the selected hotbar slot holds (change it on the hotbar).
    {
        const Rectangle r = eqRowRect(8);
        const Rectangle iconBox = {r.x + FS(2), r.y + FS(2), r.height - FS(4), r.height - FS(4)};
        EntityInstance* sel = lem.SelectedEntity();
        const bool weapon = sel && sel->def && sel->def->type == EntityType::WEAPON;
        angelhud::Box("button_default", r, weapon ? WHITE : Color{180, 185, 200, 255});
        angelhud::Box(weapon ? "slot_equipped" : "slot_normal", iconBox);
        const float textX = iconBox.x + iconBox.width + FS(7);
        DrawText("Weapon", (int)textX, (int)r.y + FS(6), FS(10), angelsui::kTextDim);
        angelsui::TextFit(weapon ? angelsui::PrettyName(sel->def->name) : "-", textX, r.y + FS(21), FS(12),
                          r.x + r.width - textX - FS(6), weapon ? angelsui::kText : angelsui::kTextDim);
        if (weapon && sel->iconIdx >= 0)
            if (Texture2D* t = (Texture2D*)lem.GetIcon(sel->iconIdx))
                drawIcon(*t, {iconBox.x + FS(3), iconBox.y + FS(3), iconBox.width - FS(6), iconBox.height - FS(6)}, WHITE);
    }

    // === Backpack ===
    const int capacity = BackpackCapacity();
    for (int idx = 0; idx < BACKPACK_SLOTS; idx++) {
        if (idx >= capacity && gInventory.backpack[idx].itemId < 0) continue;
        int itemId = gInventory.backpack[idx].itemId;
        int qty = gInventory.backpack[idx].quantity;
        bool hasItem = itemId >= 0 && qty > 0;
        const Rectangle r = bpRect(idx);
        const bool hover = CheckCollisionPointRec(mouse, r);
        if (hover && hasItem) hoveredBp = idx;

        if (hover && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
            if (hasItem && m_dragKind == DragKind::NONE) {
                m_dragKind = DragKind::BACKPACK;
                m_dragSlot = idx;
                m_selectedBpSlot = idx;
            } else if (!hasItem) {
                m_selectedBpSlot = -1;
            }
        }
        if (hover && IsMouseButtonPressed(MOUSE_BUTTON_RIGHT) && hasItem) {
            if (UseBackpackItem(idx)) {
                hasItem = gInventory.backpack[idx].itemId >= 0 &&
                          gInventory.backpack[idx].quantity > 0;
                qty = gInventory.backpack[idx].quantity;
            }
        }

        Color border = hasItem ? angelsui::kBorder : angelsui::kBorderDim;
        if (hover) border = angelsui::kEdge;
        if (m_selectedBpSlot == idx) border = (Color){255, 220, 90, 255};
        if (m_dragKind == DragKind::BACKPACK && hover && m_dragSlot != idx)
            border = (Color){80, 255, 120, 255};

        angelhud::Box(m_selectedBpSlot == idx ? "slot_selected" : hover ? "slot_hover" : "slot_normal",
                      r, hasItem ? WHITE : Color{190, 195, 210, 255});
        if (hover || m_selectedBpSlot == idx) DrawRectangleLinesEx(r, 1.5f, border);

        const ItemDBEntry* def = hasItem ? GetItemDef(itemId) : nullptr;
        if (def) {
            const bool dragged = (m_dragKind == DragKind::BACKPACK && m_dragSlot == idx);
            const Color tint = dragged ? Fade(WHITE, 0.3f) : WHITE;
            const Texture2D t = iconFor(*def);
            if (t.id > 0)
                drawIcon(t, {r.x + FS(8), r.y + FS(8), r.width - FS(16), r.height - FS(16)}, tint);
            else
                angelsui::TextFit(def->name, r.x + FS(4), r.y + r.height / 2 - FS(5), FS(10),
                                  r.width - FS(8), angelsui::kText);
            if (qty > 1) {
                const char* q = TextFormat("%d", qty);
                angelsui::TextShadow(q, r.x + r.width - MeasureText(q, FS(12)) - FS(4),
                                     r.y + r.height - FS(15), FS(12), WHITE);
            }
        }
    }

    // Keyboard navigation over the backpack (arrows move, Enter uses)
    {
        const int sel = m_selectedBpSlot;
        int row = (sel >= 0) ? (sel / BACKPACK_COLS) : 0;
        int col = (sel >= 0) ? (sel % BACKPACK_COLS) : 0;
        bool moved = false;
        if (IsKeyPressed(KEY_RIGHT)) { col = (col + 1) % BACKPACK_COLS; moved = true; }
        if (IsKeyPressed(KEY_LEFT))  { col = (col + BACKPACK_COLS - 1) % BACKPACK_COLS; moved = true; }
        if (IsKeyPressed(KEY_DOWN))  { row = (row + 1) % BACKPACK_ROWS; moved = true; }
        if (IsKeyPressed(KEY_UP))    { row = (row + BACKPACK_ROWS - 1) % BACKPACK_ROWS; moved = true; }
        if (moved) m_selectedBpSlot = row * BACKPACK_COLS + col;
        if (IsKeyPressed(KEY_ENTER) && m_selectedBpSlot >= 0)
            UseBackpackItem(m_selectedBpSlot);
    }

    const std::string dropKey = Keybinds::KeyName(Keybinds::Key(GameAction::DropItem));

    // === Item details: hovered item, else the selected one. A fixed box, so it
    // never covers the cells the player is aiming at. ===
    {
        const Rectangle box = {(float)bx, (float)(py + FS(338)), (float)FS(316), (float)FS(84)};
        angelhud::Box("text_box", box);
        const float tx = box.x + FS(10), maxW = box.width - FS(20);

        const int bp = hoveredBp >= 0 ? hoveredBp : (hoveredEq >= 0 ? -1 : m_selectedBpSlot);
        const ItemDBEntry* def =
            (bp >= 0 && gInventory.backpack[bp].itemId >= 0 && gInventory.backpack[bp].quantity > 0)
                ? GetItemDef(gInventory.backpack[bp].itemId) : nullptr;
        if (def) {
            const char* title = gInventory.backpack[bp].quantity > 1
                ? TextFormat("%s  x%d", def->name, gInventory.backpack[bp].quantity) : def->name;
            angelsui::TextFit(title, tx, box.y + FS(10), FS(16), maxW, (Color){255, 230, 160, 255});
            angelsui::TextFit(def->description, tx, box.y + FS(34), FS(12), maxW, angelsui::kText);
            const bool usable = IsGearItem(*def) || def->category == ItemCategory::BIO_VIAL ||
                                def->category == ItemCategory::HEALTH_VIAL ||
                                def->category == ItemCategory::MANA_VIAL ||
                                def->category == ItemCategory::ENERGY_CRYSTAL;
            angelsui::TextFit(usable ? TextFormat("Right-click or ENTER: use    %s: drop", dropKey.c_str())
                                     : TextFormat("%s: drop", dropKey.c_str()),
                              tx, box.y + FS(60), FS(10), maxW, angelsui::kTextDim);
        } else if (hoveredEq >= 0) {
            const EntityInstance* e = lem.Get(lem.EquipmentAt(hoveredEq));
            angelsui::TextFit((e && e->def) ? angelsui::PrettyName(e->def->name) : "", tx,
                              box.y + FS(10), FS(16), maxW, (Color){255, 230, 160, 255});
            angelsui::TextFit(TextFormat("Right-click: unequip    %s: drop", dropKey.c_str()), tx,
                              box.y + FS(60), FS(10), maxW, angelsui::kTextDim);
        } else {
            angelsui::TextFit("Hover an item to see what it does.", tx, box.y + FS(36), FS(12),
                              maxW, angelsui::kTextDim);
        }
    }

    // === Character stats ===
    {
        const int sx = px + FS(540), w = FS(220);
        header("CHARACTER", sx);
        int y = py + FS(76);
        DrawText(TextFormat("Level %d", lem.GetPlayerLevel()), sx, y, FS(20),
                 (Color){255, 230, 160, 255});
        y += FS(30);
        auto row = [&](const char* label, float v, float mx, Color fill) {
            DrawText(label, sx, y, FS(12), angelsui::kTextSoft);
            const char* val = TextFormat("%.0f / %.0f", v, mx);
            DrawText(val, sx + w - MeasureText(val, FS(12)), y, FS(12), angelsui::kText);
            angelsui::Bar({(float)sx, (float)(y + FS(16)), (float)w, (float)FS(10)}, v, mx, fill,
                          angelsui::kTrack);
            y += FS(40);
        };
        row("Experience", (float)lem.GetPlayerXP(), (float)lem.GetPlayerXPToNext(),
            (Color){214, 172, 62, 255});
        row("Health", lem.GetPlayerHealth(), lem.GetPlayerMaxHealth(), (Color){200, 36, 44, 255});
        row("Mana", lem.GetPlayerMana(), lem.GetPlayerMaxMana(), (Color){52, 104, 220, 255});
        row("Psychic Energy", lem.GetPlayerPsychicEnergy(), lem.GetPlayerMaxPsychicEnergy(),
            (Color){140, 70, 215, 255});

        // Figure wearing the current gear, with the gear bonuses beside it.
        int worn[EQUIP_SLOT_COUNT];
        lem.WornGearIds(worn);
        {
            // Leaked on purpose: a static destructor would free its render texture
            // after the window (and GL context) has gone.
            static auto& figure = *new angelsmenu::CharacterPreview();
            auto& roster = angelsmenu::CharacterRoster::Instance();
            std::string id = roster.ResolveSelection(
                PlayerProfileManager::Instance().Active().modelPath);
            if (id.empty()) id = "arcanist";
            if (const angelsmenu::CharacterDef* who = roster.Find(id)) {
                figure.SetGear(worn);
                const Rectangle dst{(float)sx, (float)(py + FS(268)), (float)FS(106), (float)FS(186)};
                const Texture2D t = figure.LivePreview(*who, {0, 0, 240, 420},
                                                       sinf((float)GetTime() * 0.7f) * 35.0f, 0.0f);
                DrawTexturePro(t, {0, 0, (float)t.width, -(float)t.height}, dst, {0, 0}, 0.0f, WHITE);
                DrawRectangleLinesEx(dst, 1.0f, angelsui::kBorderDim);
            }
        }
        const oz::gear::Totals g = lem.GearTotals();
        const int bx2 = sx + FS(112);
        int ty = py + FS(268);
        auto line = [&](const char* text, Color c) {
            angelsui::TextFit(text, bx2, ty, FS(10), FS(116), c);
            ty += FS(13);
        };
        line(TextFormat("Armor %.0f", lem.GetPlayerDefense()), angelsui::kText);
        if (g.s.pierce > 0)      line(TextFormat("Piercing %.0f%%", g.s.pierce), angelsui::kTextSoft);
        if (g.s.critChance > 0)  line(TextFormat("Crit chance %.0f%%", g.s.critChance), angelsui::kTextSoft);
        if (g.s.critDmg > 0)     line(TextFormat("Crit damage +%.0f%%", g.s.critDmg), angelsui::kTextSoft);
        if (g.s.attackSpeed > 0) line(TextFormat("Attack speed +%.0f%%", g.s.attackSpeed), angelsui::kTextSoft);
        if (g.s.moveSpeed > 0)   line(TextFormat("Move speed +%.0f%%", g.s.moveSpeed), angelsui::kTextSoft);
        if (g.s.dodge > 0)       line(TextFormat("Dodge %.0f%%", g.s.dodge), angelsui::kTextSoft);
        if (g.s.cooldown > 0)    line(TextFormat("Cooldowns -%.0f%%", g.s.cooldown), angelsui::kTextSoft);
        if (g.s.xp > 0)          line(TextFormat("XP +%.0f%%", g.s.xp), angelsui::kTextSoft);
        if (g.s.loot > 0)        line(TextFormat("Loot +%.0f%%", g.s.loot), angelsui::kTextSoft);
        if (g.s.pouch > 0)       line(TextFormat("Pouch slots +%d", g.s.pouch), angelsui::kTextSoft);
        for (int tier = 2; tier <= 4; tier++)
            if (g.setCount[tier] > 0)
                line(TextFormat("%s set %d/8", tier == 2 ? "Ironbound" : tier == 3 ? "Tactical"
                                                             : "Sovereign", g.setCount[tier]),
                     g.setCount[tier] >= 2 ? (Color){120, 220, 140, 255} : angelsui::kTextDim);
        for (const auto& sb : oz::gear::Data().bonuses)
            if (!sb.effect.empty() && sb.tier >= 0 && sb.tier < oz::gear::kTiers && g.setCount[sb.tier] >= sb.pieces)
                line(sb.label.empty() ? sb.effect.c_str() : sb.label.c_str(), (Color){250, 205, 95, 255});
        if (lem.VialSecondsLeft() > 0)
            line(TextFormat("Vial %.0fs", lem.VialSecondsLeft()), (Color){120, 220, 200, 255});
    }

    // === Hotbar (same authored bar art as the in-world HUD) ===
    {
        const int nSlots = LightningEntityManager::HOTBAR_SIZE;
        DrawText("HOTBAR", bx, py + FS(434), FS(12), angelsui::kEdge);

        SlotBarOptions opt;
        opt.firstSlot       = 0;
        opt.slotCount       = nSlots;
        opt.forcedWidth     = (float)FS(450);
        opt.centerX         = (float)bx + opt.forcedWidth * 0.5f;
        opt.bottomY         = (float)(py + FS(514));
        opt.drawSlotNumbers = true;
        opt.drawSlotName    = false;
        opt.clickToSelect   = true;
        opt.dragToReorder   = true;

        int hover = -1;
        if (!DrawSlotBar(opt, hover)) {
            // No authored bar: plain cells.
            const int c = FS(48), gap = FS(6);
            const int hx0 = bx;
            const int hy = py + FS(452);
            for (int i = 0; i < nSlots; i++) {
                const Rectangle cell{(float)(hx0 + i * (c + gap)), (float)hy, (float)c, (float)c};
                const bool over = CheckCollisionPointRec(mouse, cell);
                if (over) {
                    hover = i;
                    if (IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) {
                        lem.SelectSlot(i);
                        lem.HotbarBeginDrag(i);
                    }
                }
                const int idx = lem.HotbarAt(i);
                const EntityInstance* e = (idx >= 0) ? lem.Get(idx) : nullptr;
                const bool selected = (i == lem.SelectedSlot());
                DrawRectangleRec(cell, (e && e->def) ? angelsui::kBtnNormal : angelsui::kTrack);
                DrawRectangleLinesEx(cell, selected ? 2.0f : 1.0f,
                                     selected ? (Color){250, 205, 95, 255}
                                              : over ? angelsui::kEdge : angelsui::kBorderDim);
                if (e && e->def) {
                    Texture2D* t = e->iconIdx >= 0 ? (Texture2D*)lem.GetIcon(e->iconIdx) : nullptr;
                    if (t && t->id > 0)
                        drawIcon(*t, {cell.x + 4, cell.y + 4, cell.width - 8, cell.height - 8}, WHITE);
                    else
                        angelsui::TextFit(angelsui::PrettyName(e->def->name), cell.x + 3,
                                          cell.y + cell.height - FS(14), FS(10), cell.width - 6,
                                          angelsui::kText);
                }
                DrawText(TextFormat("%d", i + 1), (int)cell.x + 3, (int)cell.y + 3, FS(10),
                         angelsui::kTextDim);
            }
            if (lem.IsHotbarDragging()) lem.HotbarEndDragOnRelease(hover);
        }
        hoveredHotbar = hover;
    }

    if (hoveredHotbar >= 0 && lem.HotbarAt(hoveredHotbar) < 0 && oz::hotbar::ids[hoveredHotbar] &&
        IsMouseButtonPressed(MOUSE_BUTTON_RIGHT))
        oz::hotbar::Pin(hoveredHotbar, 0);

    // Backpack item let go over the hotbar (pin it) or outside the window (drop).
    if (released >= 0) {
        const ItemDBEntry* def = GetItemDef(gInventory.backpack[released].itemId);
        if (def && hoveredHotbar >= 0) {
            if (!IsHotbarUsable(*def))
                Emit(std::string(def->name) + " cannot go on the hotbar");
            else if (lem.HotbarAt(hoveredHotbar) >= 0)
                Emit("That slot holds a weapon or spell - use an empty one");
            else
                oz::hotbar::Pin(hoveredHotbar, def->id);
        } else if (def && !CheckCollisionPointRec(mouse, win)) {
            DropBackpackItem(released, cam);
        }
    }

    // === Drop (rebindable; default G) ===
    // Drops whatever the cursor is over: a backpack item, an equipment piece, or
    // a hotbar cell. Suppressed while a drag is in flight so a drop cannot race
    // the drag resolution.
    //
    // This used to be Q, the SAME key as the spellbook toggle. Pressing it with
    // the inventory open dropped the item AND switched to the spellbook, which
    // closed the overlay - so "drop" looked like it dismissed the inventory.
    if ((Keybinds::Pressed(GameAction::DropItem) || IsKeyPressed(KEY_DELETE)) && m_dragKind == DragKind::NONE) {
        if (hoveredBp >= 0)             DropBackpackItem(hoveredBp, cam);
        else if (hoveredEq >= 0)        DropEquipmentSlot(hoveredEq, cam);
        else if (hoveredHotbar >= 0)    DropHotbarSlot(hoveredHotbar, cam);
    }

    // === Drag ghost: the dragged piece follows the cursor ===
    if (m_dragKind != DragKind::NONE && m_dragSlot >= 0) {
        const Vector2 mp = GetMousePosition();
        const Rectangle g = {mp.x - cellSize / 2.0f, mp.y - cellSize / 2.0f,
                             (float)cellSize, (float)cellSize};
        DrawRectangleRec(g, Fade(angelsui::kBtnActive, 0.45f));
        DrawRectangleLinesEx(g, 1, angelsui::kEdge);
        if (m_dragKind == DragKind::BACKPACK) {
            if (const ItemDBEntry* def = GetItemDef(gInventory.backpack[m_dragSlot].itemId))
                drawIcon(iconFor(*def), {g.x + 6, g.y + 6, g.width - 12, g.height - 12},
                         Fade(WHITE, 0.85f));
        } else {
            const int inst = lem.EquipmentAt(m_dragSlot);
            if (inst >= 0 && lem.Get(inst) && lem.Get(inst)->def)
                angelsui::TextFit(angelsui::PrettyName(lem.Get(inst)->def->name), g.x + 4,
                                  g.y + g.height / 2 - 5, FS(10), g.width - 8, WHITE);
        }
    }

    // Controls hint, keys taken from the live bindings.
    {
        const std::string invKey = Keybinds::KeyName(Keybinds::Key(GameAction::Inventory));
        const std::string skillKey = Keybinds::KeyName(Keybinds::Key(GameAction::Skills));
        const std::string bookKey = Keybinds::KeyName(Keybinds::Key(GameAction::Spellbook));
        DrawLine(px, py + FS(526), px + panel_w, py + FS(526), angelsui::kBorderDim);
        const char* hint = TextFormat(
            "Drag: move / hotbar / drop   |   Right-click: use / unequip   |   %s: drop   |   %s: skills   |   %s: spellbook   |   %s: close",
            dropKey.c_str(), skillKey.c_str(), bookKey.c_str(), invKey.c_str());
        angelsui::TextFit(hint, px + FS(20), py + FS(537), FS(12), panel_w - FS(40),
                          angelsui::kTextDim);
    }
    return close;
}

// ---------------------------------------------------------------------------
// Network pickup hooks
// ---------------------------------------------------------------------------
void InventoryBehaviour::OnItemCollected(int item_id, int quantity) {
    const char* name = "unknown";
    const ItemDBEntry* def = GetItemDef(item_id);
    if (def) name = def->name;
    Emit(std::string(TextFormat("Collected: %s x%d", name, quantity)));

    if (!def) {
        if (item_id > 0) gInventory.AddToBackpack(item_id, quantity);
    } else if (def->category == ItemCategory::COIN) {
        gInventory.coins += LootedCoins(def->value * quantity);
    } else if (!ApplyItemEffect(*def, quantity)) {
        // No instant effect (armor/ammo/powerup/keys): fall back to storage so
        // the grant is not silently dropped. Previously this branch also
        // swallowed psychic crystals, sending the energy to the backpack.
        if (!gInventory.AddToBackpack(item_id, quantity))
            OZ_WARN("Collect: backpack full, '%s' x%d lost", def->name, quantity);
    }

    // Mirror the single-player path so a networked collect flashes too: the
    // SP walk-over set this, the networked path never did.
    auto& fb = PawnSystem::Instance().m_pickupFeedback;
    fb.collected = false;   // the console line comes from Emit() above
    fb.typeName = def ? def->name : name;
    fb.itemId = item_id;
    fb.flashTimer = 0.5f;
    oz::PlayPickupSound(item_id);

    if (m_feedbackSink) m_feedbackSink();
}

void InventoryBehaviour::OnXpGain(int gained) {
    if (gained <= 0) return;
    m_xpFlashGain = gained;
    m_xpFlashTimer = 0.6f;
}

void InventoryBehaviour::ResetHudTracking() {
    m_lastXp = -1;
    m_lastLevel = -1;
    m_xpFlashTimer = 0.0f;
    m_xpFlashGain = 0;
    m_levelUpTimer = 0.0f;
    m_levelUpLevel = 0;
    // A world change/disconnect ends any death state; leaving it set would open
    // the scoreboard over the loading screen and count down a respawn the new
    // world knows nothing about.
    m_dead = false;
    m_deathCountdown = 0.0f;
}

void InventoryBehaviour::OnLevelUp(int newLevel) {    m_levelUpLevel = newLevel;
    m_levelUpTimer = 2.5f;
    if (m_messageSink) {
        m_messageSink(TextFormat("LEVEL UP! You are now level %d", newLevel));
    } else {
        Emit(TextFormat("LEVEL UP! You are now level %d", newLevel));
    }
    if (m_feedbackSink) m_feedbackSink();
}

void InventoryBehaviour::OnWeaponCollected(const char* weapon_def_name) {
    auto& registry = LightningEntityRegistry::Instance();
    auto& lem = LightningEntityManager::Instance();
    const EntityDef* def = registry.Find(weapon_def_name);
    if (!def) {
        OZ_WARN("Weapon collect: unknown def '%s' — falling back to automag", weapon_def_name);
        def = registry.Find("automag");
        if (!def) return;
    }
    if (const int carried = CarriedItemId(def->name.c_str())) {
        // Gear and level items arrive through the same network grant.
        if (ReceiveCarried(gInventory, carried))
            Emit(std::string("Picked up ") + GetItemDef(carried)->name);
        else
            Emit("Backpack full");
        return;
    }
    // Already carrying it: do not spawn a second instance. The server refuses
    // this collect (PickupReject::ALREADY_OWNED), so this only catches the
    // window where the client's hotbar is ahead of the server's weapon_def[]
    // (or a script granted the same gun twice).
    if (lem.HasHotbarDef(def->name)) {
        Emit(std::string("Already carrying ") + def->name);
        return;
    }
    int instIdx = lem.Spawn(def->name);
    if (instIdx < 0) return;
    if (lem.HotbarPlaceFirstFree(instIdx)) {
        Emit(std::string("Picked up weapon: ") + def->name);
    } else {
        // Hotbar full: queue the def so it lands in the first free cell instead
        // of being despawned and lost. This is the same overflow the single-
        // player walk-over path uses (PawnSystem::UpdatePickups); the network
        // grant path was missing it, so a weapon collected over the wire with
        // every slot occupied vanished with only a warning.
        lem.Despawn(instIdx);
        lem.StashWeapon(def->name);
        Emit(std::string("Hotbar full — ") + def->name + " stored");
        OZ_WARN("Hotbar full — weapon %s stashed", def->name.c_str());
    }

    if (m_feedbackSink) m_feedbackSink();
}
