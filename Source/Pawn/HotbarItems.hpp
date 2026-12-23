#pragma once
// ---------------------------------------------------------------------------
// Consumables pinned to the hotbar. A slot that holds no weapon or spell can
// point at a backpack item: its number key then uses one. The hotbar itself
// still holds entities; this is only the shortcut laid over an empty slot.
// Raylib-free, so LightningEntityManager's headless tests can include it.
// ---------------------------------------------------------------------------
#include <filesystem>
#include <fstream>
#include <functional>
#include <utility>

namespace oz {
namespace hotbar {

constexpr int kSlots = 8;
inline int ids[kSlots] = {};                          // item id per slot, 0 = none
inline const char* kFile = "GameData/Saves/HotbarItems.cfg";

// Hooks, set by the inventory code.
inline std::function<bool(int slot)> use;             // true: the key press is used up
inline std::function<void(int slot, float x, float y, float w, float h)> draw;

inline void Load() {
    std::ifstream f(kFile);
    for (int& id : ids)
        if (!(f >> id)) id = 0;
}
inline void Save() {
    std::error_code ec;
    std::filesystem::create_directories("GameData/Saves", ec);
    std::ofstream f(kFile);
    for (int id : ids) f << id << '\n';
}
// One slot per item: pinning it again moves it.
inline void Pin(int slot, int itemId) {
    if (slot < 0 || slot >= kSlots) return;
    for (int& id : ids)
        if (itemId != 0 && id == itemId) id = 0;
    ids[slot] = itemId;
    Save();
}
inline void Swap(int a, int b) {
    if (a < 0 || b < 0 || a >= kSlots || b >= kSlots || a == b) return;
    std::swap(ids[a], ids[b]);
    Save();
}

}  // namespace hotbar
}  // namespace oz
