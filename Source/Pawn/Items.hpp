#ifndef OMEGA_ITEMS_HPP
#define OMEGA_ITEMS_HPP

#include <algorithm>
#include <deque>
#include <string>
#include <vector>
#include <algorithm>
#include <cmath>
#include <string>
#include "raylib.h"
#include "../Script/LightningEntityManager.hpp"
#include "../Script/LightningEntityRegistry.hpp"
#include "PickupItems.hpp"
#include "EquipSlots.hpp"

enum class ItemCategory {
    WEAPON = 0,
    HEALTH_VIAL,
    MANA_VIAL,
    ENERGY_CRYSTAL,
    KEY,
    COIN,
    POWERUP,
    ARMOR,
    JEWELRY,
    HELMET,
    BOOTS,
    LEGS,
    ACCESSORY,
    BIO_VIAL,
    MATERIAL
};

// EquipSlotType / EQUIP_SLOT_COUNT now live in EquipSlots.hpp, shared with
// LightningEntityManager (which owns the m_equipment[] array).
static constexpr int BACKPACK_COLS = 6;
static constexpr int BACKPACK_ROWS = 5;                  // grid: BACKPACK_COLS x this
static constexpr int BACKPACK_BASE = 20;                 // usable without a belt
static constexpr int BACKPACK_SLOTS = BACKPACK_BASE + oz::gear::kMaxPouch;

struct BackpackSlot {
    int itemId;
    int quantity;
};

struct ItemDBEntry {
    int id;
    ItemCategory category;
    EquipSlotType equipSlot;
    const char* name;
    const char* iconPath;
    int value;
    const char* description;
    int maxStack;
    const char* sound;   // Audio/Sounds/Pickups/<sound>.wav, or a path; "" = default
};

// ---------------------------------------------------------------------------
// The item table is data: every non-abstract .ozls def that extends
// "InventoryItem" (GameData/Global/Defs). The id is gear_id when present,
// else item_id - the server builds net::PickupCollectedData::item_id from the
// same numbers (Pawn/PickupItems.hpp).
// ---------------------------------------------------------------------------
inline ItemCategory ItemCategoryFromName(const std::string& n) {
    static const char* const k[] = {"weapon", "health_vial", "mana_vial", "energy_crystal", "key",
        "coin", "powerup", "armor", "jewelry", "helmet", "boots", "legs", "accessory",
        "bio_vial", "material"};
    for (int i = 0; i < (int)(sizeof(k) / sizeof(k[0])); i++)
        if (n == k[i]) return (ItemCategory)i;
    return ItemCategory::MATERIAL;
}

struct ItemTable {
    std::vector<ItemDBEntry> entries;   // sorted by id
    std::vector<const char*> dropDefs;  // parallel: world def a dropped one becomes, or nullptr
    std::deque<std::string> text;       // stable storage for the char*; only grows
    uint32_t revision = 0;
};

// Rebuilt when the registry changes. Entry pointers are for immediate use.
inline const ItemTable& Items() {
    static ItemTable t;
    auto& reg = LightningEntityRegistry::Instance();
    if (t.revision == reg.Revision()) return t;
    t.revision = reg.Revision();
    t.entries.clear();
    t.dropDefs.clear();
    auto keep = [&](const std::string& v) {
        for (const auto& e : t.text) if (e == v) return e.c_str();
        t.text.push_back(v);
        return (const char*)t.text.back().c_str();
    };
    std::vector<const EntityDef*> defs;
    reg.FindDerived("InventoryItem", defs);
    auto idOf = [](const EntityDef* d) {
        const int gear = (int)oz::gear::Num(*d, "gear_id");
        return gear > 0 ? gear : (int)oz::gear::Num(*d, "item_id");
    };
    std::stable_sort(defs.begin(), defs.end(),
                     [&](const EntityDef* a, const EntityDef* b) { return idOf(a) < idOf(b); });
    for (const EntityDef* d : defs) {
        const int id = idOf(d);
        if (id <= 0) continue;
        std::string icon = oz::gear::Str(*d, "item_icon");
        if (icon.empty()) icon = d->icon;
        std::string drop = oz::gear::Str(*d, "drop_def");
        if (drop.empty() && d->type != EntityType::ITEM) drop = d->name;
        t.entries.push_back({id, ItemCategoryFromName(oz::gear::Str(*d, "item_category")),
                             oz::gear::SlotFromName(oz::gear::Str(*d, "equip_slot")),
                             keep(d->title.empty() ? d->name : d->title), keep(icon),
                             (int)oz::gear::Num(*d, "value"), keep(d->description),
                             std::max(1, (int)oz::gear::Num(*d, "max_stack", 1)),
                             keep(oz::gear::Str(*d, "sound"))});
        t.dropDefs.push_back(drop.empty() ? nullptr : keep(drop));
    }
    return t;
}

// Label and inventory row of an equipment slot, from the "EquipSlot" defs.
struct EquipSlotInfo { std::string label; int row; };
inline const EquipSlotInfo* EquipSlotInfos() {
    static EquipSlotInfo info[EQUIP_SLOT_COUNT];
    static uint32_t revision = 0;
    auto& reg = LightningEntityRegistry::Instance();
    if (revision == reg.Revision()) return info;
    revision = reg.Revision();
    for (int i = 0; i < EQUIP_SLOT_COUNT; i++) info[i] = {"Slot " + std::to_string(i + 1), i};
    std::vector<const EntityDef*> defs;
    reg.FindDerived("EquipSlot", defs);
    for (const EntityDef* d : defs) {
        const int i = (int)oz::gear::Num(*d, "index", -1);
        if (i >= 0 && i < EQUIP_SLOT_COUNT) info[i] = {d->title, (int)oz::gear::Num(*d, "row", (float)i)};
    }
    // Two slots on one row (or a row off the panel) would hide one of them.
    unsigned used = 0;
    for (int i = 0; i < EQUIP_SLOT_COUNT; i++)
        if (info[i].row >= 0 && info[i].row < EQUIP_SLOT_COUNT) used |= 1u << info[i].row;
    if (used != (1u << EQUIP_SLOT_COUNT) - 1)
        for (int i = 0; i < EQUIP_SLOT_COUNT; i++) info[i].row = i;
    return info;
}

// Coins picked up, plus the worn Loot Bonus (fractions carry over).
inline int LootedCoins(int base) {
    static float carry = 0.0f;
    carry += base * LightningEntityManager::Instance().GearTotals().s.loot / 100.0f;
    const int extra = (int)carry;
    carry -= (float)extra;
    return base + extra;
}

inline bool IsGearItem(const ItemDBEntry& d) { return d.equipSlot != EquipSlotType::NONE; }

inline const ItemDBEntry* GetItemDef(int id) {
    for (const ItemDBEntry& e : Items().entries)
        if (e.id == id) return &e;
    return nullptr;
}

// Backpack cells that can be filled: the base grid plus the belt's pouches.
inline int BackpackCapacity() {
    return BACKPACK_BASE + LightningEntityManager::Instance().GearTotals().s.pouch;
}

// Map a backpack item id onto the world pickup def name it drops as. The name
// must be a def that the walk-over collect path resolves back to this same item
// (or, for a stack, to its category), so a dropped item is recoverable.
//
// Returns nullptr for an item with no matching pickup def (the Armor Bundle,
// which has no `.ozls` pickup); the drop path refuses it rather than silently
// converting it into a different item.
inline const char* PickupTypeNameForItem(int itemId) {
    const ItemTable& t = Items();
    for (size_t i = 0; i < t.entries.size(); i++)
        if (t.entries[i].id == itemId) return t.dropDefs[i];
    return nullptr;
}

// ---------------------------------------------------------------------------
// Shared item-effect application.
//
// Three call sites used to switch on ItemCategory themselves: the walk-over
// pickup path, the backpack "use" path, and the networked collect reply. The
// third hardcoded item ids 13/1/2 and a flat +25 instead of reading def->value,
// so any retune of ItemDB silently disagreed between single- and multiplayer.
//
// Returns true when the item was consumed by its own effect. False means "this
// item has no instant effect" and the caller decides the fallback (stash it in
// the backpack, spawn an entity, and so on).
//
// Coins are deliberately NOT consumable: treating COIN as a usable effect let
// right-clicking a coin stack in the backpack mint a coin per click.
// ---------------------------------------------------------------------------
inline bool ApplyItemEffect(const ItemDBEntry& def, int quantity = 1) {
    auto& lem = LightningEntityManager::Instance();
    const float amount = (float)def.value * (float)(quantity > 0 ? quantity : 1);
    switch (def.category) {
        case ItemCategory::HEALTH_VIAL:
            lem.SetPlayerHealth(fminf(lem.GetPlayerMaxHealth(), lem.GetPlayerHealth() + amount));
            return true;
        case ItemCategory::MANA_VIAL:
            lem.SetPlayerMana(fminf(lem.GetPlayerMaxMana(), lem.GetPlayerMana() + amount));
            return true;
        case ItemCategory::ENERGY_CRYSTAL:
            lem.SetPlayerPsychicEnergy(fminf(lem.GetPlayerMaxPsychicEnergy(),
                                             lem.GetPlayerPsychicEnergy() + amount));
            return true;
        default:
            return false;
    }
}

// Category colour used by the on-collect screen flash and the HUD.
inline Color ItemFlashColor(const ItemDBEntry& def) {
    switch (def.category) {
        case ItemCategory::HEALTH_VIAL:    return {255, 50, 50, 255};
        case ItemCategory::MANA_VIAL:      return {50, 100, 255, 255};
        case ItemCategory::ENERGY_CRYSTAL: return {200, 50, 255, 255};
        case ItemCategory::COIN:           return {255, 215, 0, 255};
        case ItemCategory::ARMOR:          return {190, 190, 200, 255};
        default:                           return {255, 255, 255, 255};
    }
}

struct InventorySystem {
    // True when AddToBackpack(itemId, 1) would succeed.
    bool HasRoomFor(int itemId) const {
        const ItemDBEntry* def = GetItemDef(itemId);
        if (!def) return false;
        const int capacity = BackpackCapacity();
        for (int i = 0; i < BACKPACK_SLOTS; i++) {
            if (backpack[i].itemId == itemId && backpack[i].quantity < def->maxStack) return true;
            if (i < capacity && backpack[i].itemId == -1) return true;
        }
        return false;
    }

    BackpackSlot backpack[BACKPACK_SLOTS];
    int coins;

    InventorySystem() {
        for (auto& s : backpack)  { s.itemId = -1; s.quantity = 0; }
        coins = 0;
    }

    // Add item to first free backpack slot
    bool AddToBackpack(int itemId, int qty = 1) {
        const ItemDBEntry* def = GetItemDef(itemId);
        if (!def) return false;
        // Try to stack on existing
        for (auto& s : backpack) {
            if (s.itemId == itemId && s.quantity < def->maxStack) {
                int canAdd = def->maxStack - s.quantity;
                int add = (qty < canAdd) ? qty : canAdd;
                s.quantity += add;
                qty -= add;
                if (qty <= 0) return true;
            }
        }
        // Fill empty slots, up to what the worn belt allows
        const int capacity = BackpackCapacity();
        for (int i = 0; i < capacity; i++) {
            auto& s = backpack[i];
            if (s.itemId == -1) {
                int add = (qty < def->maxStack) ? qty : def->maxStack;
                s.itemId = itemId;
                s.quantity = add;
                qty -= add;
                if (qty <= 0) return true;
            }
        }
        return qty <= 0;
    }

    // Remove one item from backpack
    bool RemoveFromBackpack(int slot) {
        if (slot < 0 || slot >= BACKPACK_SLOTS) return false;
        if (backpack[slot].itemId == -1) return false;
        if (--backpack[slot].quantity <= 0) {
            backpack[slot].itemId = -1;
            backpack[slot].quantity = 0;
        }
        return true;
    }

    // What a drag from `a` onto `b` does: same item with room merges the stacks,
    // anything else swaps the two slots.
    bool MoveBackpack(int a, int b) {
        if (a < 0 || a >= BACKPACK_SLOTS || b < 0 || b >= BACKPACK_SLOTS || a == b) return false;
        const ItemDBEntry* def = GetItemDef(backpack[a].itemId);
        if (def && backpack[b].itemId == backpack[a].itemId && backpack[b].quantity < def->maxStack) {
            const int n = backpack[a].quantity < def->maxStack - backpack[b].quantity
                              ? backpack[a].quantity : def->maxStack - backpack[b].quantity;
            backpack[b].quantity += n;
            backpack[a].quantity -= n;
            if (backpack[a].quantity <= 0) backpack[a] = {-1, 0};
            return true;
        }
        return SwapBackpackSlots(a, b);
    }

    // Swap two backpack slots wholesale (drag-and-drop reorder). Both indices
    // are validated; a no-op swap (same slot, or either out of range) is
    // rejected so a stray release cannot corrupt the array. Whole-slot swap
    // (not stack-merge) so dragging never silently changes quantities.
    bool SwapBackpackSlots(int a, int b) {
        if (a < 0 || a >= BACKPACK_SLOTS) return false;
        if (b < 0 || b >= BACKPACK_SLOTS) return false;
        if (a == b) return false;
        BackpackSlot tmp = backpack[a];
        backpack[a] = backpack[b];
        backpack[b] = tmp;
        return true;
    }

    // NOTE: equipment (armor/upgrade) is handled by the .ozls-driven
    // LightningEntityManager equipment slots (EquipmentAssign etc.), not here.

    // Summon a pickup item by name (for /summon command)
    int SummonItem(const char* name) {
        for (const ItemDBEntry& entry : Items().entries) {
            const char* n = entry.name;
            // Compare lowercase
            const char* a = name;
            const char* b = n;
            bool match = true;
            while (*a && *b) {
                char ca = (*a >= 'A' && *a <= 'Z') ? *a + 32 : *a;
                char cb = (*b >= 'A' && *b <= 'Z') ? *b + 32 : *b;
                if (ca != cb) { match = false; break; }
                a++; b++;
            }
            if (match && *a == *b) return entry.id;
        }
        return -1;
    }
};

inline InventorySystem gInventory;


// ---------------------------------------------------------------------------
// Carried art pickups (gear and level items from Pawn/GearTable.hpp).
// ---------------------------------------------------------------------------
inline int CarriedItemId(const char* defName) {
    if (const auto* p = oz::gear::FindByDef(defName)) return p->id;
    if (const auto* u = oz::gear::FindUtilityByDef(defName)) return u->id;
    return 0;
}

inline bool CanReceiveCarried(const InventorySystem& inv, int itemId) {
    const ItemDBEntry* d = GetItemDef(itemId);
    if (!d) return false;
    if (IsGearItem(*d) &&
        LightningEntityManager::Instance().EquipmentAt((int)d->equipSlot) < 0) return true;
    return inv.HasRoomFor(itemId);
}

// Gear goes straight on if its slot is free, otherwise into the backpack, so a
// pickup never destroys the piece being worn. False = no room, nothing changed.
inline bool ReceiveCarried(InventorySystem& inv, int itemId) {
    const ItemDBEntry* d = GetItemDef(itemId);
    if (!d) return false;
    auto& lem = LightningEntityManager::Instance();
    if (IsGearItem(*d) && lem.EquipmentAt((int)d->equipSlot) < 0 &&
        lem.AutoEquip(LightningEntityRegistry::Instance().Find(oz::gear::DefName(itemId))))
        return true;
    return inv.AddToBackpack(itemId, 1);
}

#endif
