// Gear stats, set bonuses, combat rolls and the TF.sav split.
// Reads the real defs under GameData, so run it from the repo root.
//   g++ -std=c++20 -ISource -I$(RAYLIB)/src -DOMEGA_TEST_ENV tests/Gear.test.cpp
//       Source/Script/LightningEntityRegistry.cpp Source/Script/LightningScriptParser.cpp
//       Source/Script/LightningScriptContext.cpp Source/Log.cpp build/miniz.o -o test_gear && ./test_gear
#include "../Source/Pawn/GearTable.hpp"
#include "../Source/Pawn/SaveFormat.hpp"
#include <cmath>
#include <cstdio>

static int failed = 0, total = 0;
#define CHECK(c) do { ++total; if (!(c)) { ++failed; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
static bool near(float a, float b) { return std::fabs(a - b) < 0.01f; }

using namespace oz::gear;

static Totals Worn(std::initializer_list<int> ids) {
    int w[8] = {};
    for (int id : ids) w[(int)Find(id)->slot] = id;
    return Compute(w);
}

int main() {
    LightningEntityRegistry::Instance().Init();
    CHECK(!Data().pieces.empty() && !Data().bonuses.empty());
    // Single pieces match the table.
    CHECK(near(Worn({622}).s.armor, 70) && near(Worn({622}).s.maxHp, 60));
    CHECK(near(Worn({641}).s.armor, 260) && near(Worn({641}).s.pierce, 12));
    CHECK(near(Worn({626}).s.mana, 15) && near(Worn({626}).s.energy, 15));

    // Ironbound 2pc / 4pc / 6pc.
    Totals t = Worn({622, 623});
    CHECK(t.setCount[2] == 2 && near(t.s.maxHp, 60 + 60) && !t.bastion);
    t = Worn({622, 623, 624, 625, 626, 627});
    CHECK(t.setCount[2] == 6 && t.bastion);

    // Full Sovereign: caps hold, the capstone is on.
    t = Worn({641, 643, 644, 645, 646, 647, 648, 649});
    CHECK(t.setCount[4] == 8 && t.overcharge);
    CHECK(t.s.pierce <= Data().rules.pierceCap && t.s.moveSpeed <= Data().rules.moveCap && t.s.loot <= Data().rules.lootCap);
    CHECK(t.s.pouch == 6);
    CHECK(!t.bastion && !t.breacher);

    // Piercing reduces effective armor.
    CHECK(Defense(Totals{}, 100, 50, 0) < Defense(Totals{}, 100, 0, 0));

    // Overcharged Core fires on every third hit only.
    int counter = 0, shocks = 0;
    for (int i = 0; i < 9; i++) shocks += Attack(t, 100, 99.0f, counter).shock ? 1 : 0;
    CHECK(shocks == 3);
    CHECK(SpeedUp(1.0f, 100) < 0.51f);

    // Unknown ids are ignored.
    int junk[8] = {9999, -5, 0, 0, 0, 0, 0, 0};
    CHECK(near(Compute(junk).s.armor, 0));

    // TF.sav: the entity state contains ':' and must come back whole.
    const std::wstring flags(100, L'0');
    const std::wstring state = L"hotbar:1,pistol_01|equip:0,Armory1|flags=|skills=|spells=|";
    const auto s = oz::SplitSave(flags + L':' + state + L':' + L':' + L"3,1;-1,0;" + L':' + L"128");
    CHECK(s.entityState.find(L"equip:0,Armory1") != std::wstring::npos);
    CHECK(s.backpack == L"3,1;-1,0;");
    CHECK(s.coins == L"128");
    CHECK(oz::SplitSave(flags).backpack.empty());

    printf("%d/%d passed\n", total - failed, total);
    return failed ? 1 : 0;
}
