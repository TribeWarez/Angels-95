# Data defs: what the editor can change without C++

Items, gear, set bonuses, the HUD and gear fit are `.ozls` defs. A def can
inherit another, and states only what differs:

    entity "Utility_Map" : hudelement extends "UtilityButton" {
        title = "MAP"
        icon  = "GameData/Tex/Engine/UI/ui_utility_quests.png"
        stats { order = 7  action = "quests" }
    }

In AngelEd: Script Manager, select a def, **New Child**; or **Properties** to
change its values. After changing GameData run `build-data.ps1`.

| Base def | Child adds | Folder |
|---|---|---|
| `InventoryItem` | an item: `item_id`, category, icon, `value`, `max_stack`, `sound` | Global/Items/<kind> |
| `GearPiece` / `Gear_<set>` | a wearable: `gear_id`, `tier`, `equip_slot`, bonus_* | Global/Gear/<kind> |
| `CarriedItem`, `VialItem` | level items and vials | Global/Gear/<kind> |
| `SetBonus` | `tier`, `pieces`, bonus_*, `effect` and its effect_* numbers | Global/Defs/... |
| `GearRules` (single) | caps, crit multiplier, vial duration | Global/Defs/... |
| `EquipSlot` | label and row of each slot | Global/Defs/... |
| `VitalBar` | a top-left bar: `source` = health, mana, psychic or xp | Global/Defs/... |
| `UtilityButton` | a bottom-left button: `action`, `order`, icon, title | Global/Defs/... |
| `Hud_*` (single each) | size, art, `visible`, scale limits, theme colours | Global/Defs/... |
| `GearFit` | where gear sits on one `character` | Global/Defs/... |

Worn gear also needs `<def>_worn.obj` in Global/Gear.

## Still fixed in C++ (a bare editor cannot change these)

- Number of equipment slots (8) and their names in `equip_slot`.
- Item categories and what using an item of each does.
- The list of gear stats (bonus_*) and the three set effects (their numbers are data).
- Utility button actions (quests, skills, inventory, stats, group, system) and
  vital bar sources.
- Layout of the inventory, spellbook, skill tree and pause/settings menus; the
  position of the weapon widget, chat and utility bar (bottom corners).
- Weapon, spell and movement behaviour beyond the stats their defs expose;
  zone physics; match and respawn rules.

## Where the defs are (under GameData/Global)

- `Defs/`: `Items/` (with `EnergyCrystals/`), `Gear/` (with `Fit/`, `SetBonuses/`),
  `EquipSlots/`, `HUD/` (with `Vitals/`, `Utility/`)
- `Gear/`: `Body`, `Helmets`, `Hands`, `Belts`, `Legs`, `Boots`, `Jewelry`,
  `Vials`, `Flora`, `Cores`, `Keys`
- `Models/`: the same body-part folders for level 1 gear, plus `Weapons`, `Player`
- `Items/`: `Vials`, `Consumables`, `Loot`, `Supplies`

Only the `.ozls` files are sorted; meshes, textures and icons stay where they were.
Folders are for people: defs are found by name, so a def can live in any of them.
