# NPCs, dialogue, quests and trade

Everything below is data in `GameData/Global/Npc/` (`.ozls`). Add or change a file and it is picked up; no rebuild.
Positions are OZONE (Z-up), the same numbers `World.ozone` uses. Select a def in AngelEd and use **New Child** to copy it.

| Type | Folder | What it holds |
|---|---|---|
| `: character` | `Characters/` | name, title, world, pos, yaw, model, height (whole model, props included), head_height (name tag; default = height), role (`talk`, `quest`, `merchant`, `transport`), dialogue, greeting, catalog, routes, patrol1..n |
| `: dialogue` | `Dialogue/` | one node: `text`, `voice`, `cue`, `choiceN`, `nextN`, `ifN`, `doN` |
| `: quest` | `Quests/` | giver, turnin, requires, level, faction, `goalN = "kill Walker 4"` (or `collect`, `talk`), rewards, repeatable |
| `: catalog` | `Catalogs/` | `sell_rate`, `itemN = "HealthVial price=120 stock=5 restock=300 level=1"` |
| `: loot` | `Loot/` | source monster, item, chance, min, max, optional quest (drops only while it is needed), `world`, `area = "x y radius"` |
| `: gather` | `Gather/` | herb or essence picked by hand: item, world, respawn seconds, min, max, `spot1..16 = "x y z"`. Drawn as the item def's `mesh` standing on the floor (`mesh_scale`; `mesh_spin` deg/s makes it hover and turn), or its icon as a billboard when it has none. Models: `tools/gen_collectible_meshes.ps1` -> `GameData/Global/Items/Models/` |
| `: route` | `Routes/` | `flight` or `portal`, world, pos, price, speed, altitude, condition |
| `: hub` | `Hubs/` | safe circle: monsters do not attack or enter |

Conditions (`ifN`, route `condition`), joined with `;`, `!` negates:
`quest:ID=available|active|ready|done|not_started`, `level>=N`, `class=X`, `faction=X`, `rep:F>=N`, `money>=N`, `item:Name>=N`.

Actions (`doN`): `accept:q`, `turnin:q`, `shop:catalog`, `travel:route`, `teleport:route`, `event:name`, `join:faction`, `rep:faction+10`.

## In game
| What | How |
|---|---|
| Talk | walk up, press Interact (E); answer with the mouse or 1-9 |
| Gather | stand on a herb, press Interact; it grows back after a while (per player) |
| Quest log | J, or the scroll button bottom left |
| Markers | gold `!` new quest, gold `?` ready, silver `?` in progress, `$` vendor, `>` flight master |
| Minimap | top right (`Hud_Minimap`), region map (M) shows the same icons |
| Party (co-op) | type `/party name` in chat, `/leave` to leave |

Item sell prices come from `sell_price` on the item def; `quest_item = 1` items cannot be sold.

## Herbs and drops

| Item | Where |
|---|---|
| Scarweed | The Scar, Silent Gorge |
| Sun-Touched Glory | West Meadow, AlShaddai_Metropolis |
| Void Thistle | Moonlit_Hill, Phantom_Hubs, Digital_Purgatory (Cybrosis) |
| Grove Caps | Pandora Grove |
| Choir Lichen | Choir Hall |
| Lumen Lotus | Moon Pool (Moonlit_Hill) |
| Mote of Essence | Floaters; single nodes at the Silent Pines shrine, Pandora Grove and Moon Pool |
| Spore Clusters | Walker, Skaarj and Brute inside Greyhorn Cave |
| Unidentified Flora Parts | Floaters in Pandora Grove |

## Co-op
AngelServ decides every request and keeps one ledger per player name in `GameData/Saves/Ledgers.sav`.
The client sends `NPC_REQUEST` and mirrors `NPC_REPLY`. Kill credit goes to the killer, to others who hit the mob,
and to party members of either within 40 units. Offline, quests save to `GameData/Saves/Quests.sav`.

Code: `Source/Game/Rpg/` (data, rules, wire, client, game loop), `Source/Pawn/NpcPawn.hpp`, `Source/UI/RpgUi.hpp`,
`Source/Server/RpgServer.hpp`. Tests: `tests/Rpg.test.cpp` (build line in its header).

## Known limits
- Shadowfen Outpost is at the Moon Pool in Moonlit_Hill. Valendor Citadel is the Valendor Market of the Moonlit
  Sanctuary hub (tools/gen_moonlit_sanctuary.py), with the forge, job board, Hall of Disciplines, Artisans' Row, portal
  rings and Moonrest Inn around it. NPC anchor spots for every district are listed in
  GameData/Worlds/Moonlit_Hill/README.md; the generator moves hub_valendor / route_valendor / npc_citadel_portal /
  npc_citadel_armorer onto them and writes the hub_sanctuary_* safe circles. Edit the defs freely otherwise.
- NPC models do not animate. Everyone has their own low-poly, late-90s console style figure (about 2k triangles, one 256px point-filtered atlas) from `tools/gen_npc_psx.ps1`, written to `GameData/Global/Models/Npc/<first name>.glb`. The tool prints the `height` / `head_height` to put in the def: 1.2 units per metre, so a standing adult is about 2.2 and looks the player in the eye. `tools/gen_npc_meshes.ps1` (smooth figures) and `tools/gen_npc_models.py` (painted cut-outs) are the earlier looks and no longer feed any def.
- Dialogue has `voice` fields but no voice recordings.
- In co-op the server only knows items it handed out or saw picked up, and trusts the client about using them up.
- `AddObjective` mission objectives and NPC quests are separate systems.
