#pragma once
// TF.sav layout: <100 toggle flags>:<entity state>::<id,qty;...>:<coins>
// The entity state itself contains ':' ("hotbar:...|equip:..."), so it has to
// be split from the END. Splitting at the first ':' dropped the hotbar,
// equipment and backpack on every load.
#include <string>

namespace oz {

struct SaveSections {
    std::wstring entityState, backpack, coins;
};

inline SaveSections SplitSave(const std::wstring& s, size_t flagCount = 100) {
    SaveSections out;
    const size_t start = s.find(L':', flagCount);
    if (start == std::wstring::npos) return out;
    const size_t coins = s.rfind(L':');
    if (coins == std::wstring::npos || coins <= start) return out;
    const size_t slots = s.rfind(L':', coins - 1);
    if (slots == std::wstring::npos || slots <= start + 1) return out;
    out.entityState = s.substr(start + 1, slots - 1 - (start + 1));
    out.backpack = s.substr(slots + 1, coins - slots - 1);
    out.coins = s.substr(coins + 1);
    return out;
}

} // namespace oz
