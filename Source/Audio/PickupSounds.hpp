#pragma once
// Which sound a collected pickup makes.
#include "../Pawn/Items.hpp"
#include "SoundManager.hpp"

namespace oz {

inline void PlayPickupSound(int itemId, bool armorDef = false, bool weaponDef = false) {
    // The item def's `sound` decides; the rest covers pickups that are not items.
    const ItemDBEntry* def = itemId > 0 ? GetItemDef(itemId) : nullptr;
    std::string name = def ? def->sound : "";
    if (name.empty()) name = itemId == item_id::AMMO || (!armorDef && weaponDef) ? "ammo"
                           : armorDef ? "armor" : "energy";
    SoundManager::Instance().PlayStatSound(
        name.find('/') != std::string::npos ? name : "GameData/Audio/Sounds/Pickups/" + name + ".wav",
        0.85f);
}

} // namespace oz
