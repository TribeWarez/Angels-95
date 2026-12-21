'use strict';

// Authoritative reference: Source/Script/LightningScriptParser.cpp,
// Source/Script/LightningScriptContext.cpp, Source/Script/LightningEntityDef.hpp,
// Source/Script/LightningEntityManager.cpp and Source/Core.hpp's .cfg loader.

const ENTITY_TYPES = new Set([
  'weapon', 'armor', 'consumable', 'upgrade', 'pickup', 'projectile',
  'skyzone', 'pawn', 'Mesh.Static', 'Mesh.Skeletal', 'ParticleEmitter',
  'WindZone', 'skill', 'GameUI', 'light', 'gametype', 'spell',
  'game', 'campaign', 'sector', 'mission', 'objective', 'trigger', 'event'
]);

// The parser knows exactly these body keys. Everything else is warned about and dropped.
const TOP_KEYS = new Set([
  'mesh', 'texture', 'icon', 'skybox', 'music',
  'mesh_type', 'anim_idle', 'anim_patrol', 'anim_chase', 'anim_return', 'anim_death',
  'anim_speed', 'movement_speed',
  'fog_color', 'ambient_light', 'fog_density'
]);

const BLOCK_KEYS = new Set(['stats', 'actions', 'variants']);

const KNOWN_HOOKS = new Set([
  'on_fire', 'on_swing', 'on_hit', 'on_reload', 'on_cast', 'on_use',
  'on_equip', 'on_unequip', 'on_collect', 'on_unlock', 'on_tick',
  'on_patrol', 'on_chase', 'on_return', 'on_death', 'on_enter', 'on_exit',
  'on_start', 'on_complete', 'on_world_load', 'on_zone_enter', 'on_zone_exit',
  'on_trigger_enter', 'on_trigger_exit', 'on_pickup_collect',
  'on_entity_chase', 'on_entity_patrol', 'on_entity_return', 'on_entity_death',
  'on_player_hurt', 'on_player_death',
  'on_mission_start', 'on_mission_complete', 'on_emit'
]);

const OPCODES = new Set([
  'var', 'if', 'else', 'endif', 'goto', 'jump', 'stop', 'end',
  'say', 'msg', 'wtflag', 'rtflag', 'toggle_flag', 'set_cooldown',
  'play_sound', 'set_fog', 'restore_fog', 'set_ambient', 'restore_ambient',
  'set_skybox', 'restore_skybox', 'spawn_pawn', 'spawn_pickup',
  'heal', 'damage', 'playerstat', 'consume',
  'emit_event', 'objective', 'set_worldflag', 'get_worldflag', 'give_xp',
  'teleport', 'change_world', 'grant_item', 'apply_area_damage',
  'spawn_projectile', 'play_clip'
]);

const NUMERIC_CFG_KEYS = new Set([
  'speed', 'aggroRange', 'attackRange', 'damage', 'maxHealth',
  'model_scale', 'anim_speed', 'model_y_offset',
  'hover_amplitude', 'hover_speed', 'accent'
]);

const BOOL_CFG_KEYS = new Set(['hover']);

const INT_CFG_KEYS = new Set(['maxHealth', 'accent']);

const CFG_KEYS = new Set([
  'name', 'speed', 'aggroRange', 'attackRange', 'damage', 'maxHealth',
  'sprite_path', 'scream_path', 'model_path', 'model_texture', 'model_scale',
  'mesh_type', 'anim_idle', 'anim_patrol', 'anim_chase', 'anim_return',
  'anim_death', 'anim_speed', 'animfile', 'anim_file', 'model_y_offset',
  'hover', 'hover_amplitude', 'hover_speed',
  // GameData/Pawn/Player/characters.cfg (the character roster)
  'mesh', 'texture', 'portrait', 'bio', 'accent',
  // roster ordering pseudo-key
  'Order'
]);

/* --------------------------------------------------------------- hover docs */

const ENTITY_TYPE_DOCS = {
  weapon: 'Player weapon. `mesh`/`texture`/`icon` plus the weapon stat block; `variants` select a tier by player level.',
  armor: 'Equippable armor. `on_equip`/`on_unequip` fire on the hotbar path.',
  consumable: 'Single-use item. `on_use` runs on the use key; `consume` removes it from the hotbar.',
  upgrade: 'Generic item/upgrade type. `Player.ozls` is `: upgrade` — there is no dedicated `: player` type.',
  pickup: 'World pickup def. Read by `pickup` OZONE lines and the server pickup table.',
  projectile: 'Reserved projectile def type; the shipped weapons use the projectile stats on the weapon instead.',
  skyzone: 'Zone script def. Resolved by the zone\'s `name=` in World.ozone. Owns fog/ambient/music and on_enter/on_exit.',
  pawn: 'Pawn FSM hook carrier. Stats live in `GameData/Pawn/PawnDefs/<Name>.cfg`; this def supplies the script hooks.',
  'Mesh.Static': 'Def form of a static mesh entity (the OZONE line is the usual authoring path).',
  'Mesh.Skeletal': 'Def form of a skeletal mesh entity (the OZONE line is the usual authoring path).',
  ParticleEmitter: 'Def form of a particle emitter.',
  WindZone: 'Def form of a wind zone.',
  skill: 'Passive skill-tree node. `on_unlock` fires when the node is bought.',
  GameUI: 'Declarative HUD data: the object-bar atlas and `slot_rects`. Read by `GameUi`, drawn by `SlotBar`.',
  light: 'Defaults layer for an OZONE light, resolved by the light\'s `name=`. intensity/radius/colour stay line-owned.',
  gametype: 'Game-type override stats (scores, limits, spawn rules). Read by `GameTypeInfoFromOverride`.',
  spell: 'Castable spell. Consumes mana or psychic energy; `on_cast` runs on resolution.',
  game: 'Top-level game def (global, regardless of file location). Loaded by `GameManager`.',
  campaign: 'Campaign def (global). Lists sectors and the starting point.',
  sector: 'Sector def (global). Lists missions and sector metadata.',
  mission: 'Mission def (global). Pins a world, objectives and the `next=` mission.',
  objective: 'Objective def (global). `type`, `target` and `count` are the consumed keys.',
  trigger: 'Trigger def (global). Referenced by an OZONE `trigger` volume; actions only.',
  event: 'Event def (global). Actions only; emitted by the event bus.'
};

const TOP_KEY_DOCS = {
  mesh: 'Model path. Prefer a whitespace-free path; quotes are stored verbatim by this parser.',
  texture: 'Diffuse texture override.',
  icon: 'Hotbar / inventory icon. Must be a readable, quote-free path.',
  skybox: 'Skybox texture for a skyzone def.',
  music: 'World-music asset prefix. Consumed by `SoundManager::PlayWorldMusic`.',
  mesh_type: '`static` or `skeletal`. The string is compared exactly; `skeletal` uses `GetSkeletalChecked`.',
  anim_idle: 'Skeletal clip name for IDLE.',
  anim_patrol: 'Skeletal clip name for PATROL.',
  anim_chase: 'Skeletal clip name for CHASE.',
  anim_return: 'Skeletal clip name for RETURN.',
  anim_death: 'Skeletal clip name for DEAD.',
  anim_speed: 'Animation playback speed multiplier (default 1.0).',
  movement_speed: 'Player walk-speed multiplier (player defs only).',
  fog_color: 'Skyzone fog colour, `(r, g, b)`. A `vec3` prefix is invalid.',
  ambient_light: 'Skyzone ambient colour, `(r, g, b)`.',
  fog_density: 'Exponential fog rate per world unit. Skyzones usually author 0.003-0.007.'
};

const STAT_DOCS = {
  // weapon
  damage: 'Damage per hit/projectile/tick, depending on the def type.',
  fire_rate: 'Seconds between shots.',
  magazine: 'Rounds per magazine. The dedicated server keeps a hand-maintained table in `Server.cpp`.',
  reload_time: 'Reload duration in seconds.',
  spread: 'Projectile spread. For a multi-projectile weapon, separate from `projectile_count`.',
  stamina_cost: 'Stamina consumed per swing/shot.',
  recoil: 'View-model recoil kick.',
  swing_speed: 'Melee swing rate.',
  reach: 'Melee reach in world units.',
  range: 'Authored weapon range (automag); no current runtime reader — use projectile_lifetime / reach.',
  projectile_speed: 'Projectile speed.',
  projectile_lifetime: 'Projectile lifetime in seconds (`lifetime` is the legacy alias).',
  projectile_count: 'Projectiles per shot. MP sends the VOLLEY total damage, not the per-pellet value.',
  projectile_submesh: 'Mesh index inside `projectile_mesh` used for this calibre.',
  projectile_scale: 'Projectile model scale.',
  projectile_mesh: 'Projectile model path.',
  projectile_texture: 'Projectile texture path.',
  projectile_color: 'Projectile tint `(r, g, b)`.',
  projectile_yaw: 'Projectile yaw correction.',
  viewmodel_mesh: 'First-person model override.',
  viewmodel_texture: 'First-person texture override.',
  viewmodel_offset: 'Camera-space offset `(x, y, z)`. The model centre is placed here; keep `z - length/2 >= 0.5`.',
  viewmodel_rot: 'Camera-space rotation `(x, y, z)` in degrees. Guns use yaw 100, not 90.',
  viewmodel_scale: 'Held length relative to the 0.55-unit reference rifle — not a uniform scale.',
  viewmodel_fov: 'First-person view-model projection FOV in degrees (default 65; ViewModel::Draw).',
  viewmodel_depth: 'First-person view-model projection depth (default 0.5; ViewModel::Draw).',
  viewmodel_skeletal: '1 = force skeletal playback, -1 = force static, absent/0 = auto (`BoneIdsFitSkeleton`).',
  viewmodel_attachment: 'Reload magazine attachment name.',
  viewmodel_attachment_mesh: 'Mesh INDEX inside the attachment GLB (1 = inserted magazine); not a path.',
  viewmodel_attachment_offset: 'Reload magazine offset `(x, y, z)`.',
  viewmodel_attachment_scale: 'Reload magazine scale.',
  viewmodel_anim_fps: 'Keyframe-to-seconds conversion for the view-model clip (default 30).',
  fire_sound: 'Shot sound. Quote-free and space-free; falls back to a global handle.',
  fire_volume: 'Shot volume (default 1.0).',
  fire_pitch: 'Shot pitch.',
  swing_sound: 'Melee swing sound. No generic fallback: an unauthored blade is silent.',
  swing_volume: 'Swing volume.',
  swing_pitch: 'Swing pitch.',
  hit_sound: 'Melee connect sound. Only plays in the `!blocked` branch.',
  hit_volume: 'Hit volume.',
  reload_sound: 'Reload sound. No generic fallback.',
  reload_volume: 'Reload volume.',
  equip_sound: 'Equip sound. Falls back to a global handle.',
  equip_volume: 'Equip volume.',
  // spell
  mana_cost: 'Mana consumed per cast.',
  pe_cost: 'Psychic-energy cost (when `cost_type` selects PE).',
  cost_type: '`psychic_energy`/`pe` selects PE; anything else uses mana.',
  cooldown: 'Seconds before the spell can be cast again.',
  radius: 'Area radius (spells) or emitter radius.',
  targets_self: '1 = the spell may target the caster.',
  heal: 'Healing amount.',
  cast_time: 'Cast wind-up in seconds.',
  cast_sound: 'Cast sound. Quote-free and space-free.',
  cast_volume: 'Cast volume.',
  cast_pitch: 'Cast pitch.',
  element: 'Spell element label.',
  // player
  health: 'Current health (runtime).',
  max_health: 'Maximum health.',
  mana: 'Current mana.',
  max_mana: 'Maximum mana.',
  psychic_energy: 'Current psychic energy.',
  max_psychic_energy: 'Maximum psychic energy.',
  level: 'Player level (drives weapon-variant tier selection).',
  xp: 'Current experience.',
  xp_to_next: 'Experience needed for the next level.',
  model_height: 'Rendered player height. Negative = use the authored scale.',
  starting_weapon: 'Weapon def granted on spawn.',
  jump_sound: 'Jump sound.',
  jump_volume: 'Jump volume.',
  land_sound: 'Landing sound. No generic fallback.',
  land_volume: 'Landing volume.',
  walk_sound: 'Walk loop sound.',
  walk_volume: 'Walk-loop volume.',
  run_sound: 'Run loop sound.',
  run_volume: 'Run-loop volume.',
  hurt_sound: 'Hurt sound (non-fatal).',
  hurt_volume: 'Hurt volume.',
  death_sound: 'Death sound.',
  death_volume: 'Death volume.',
  // pawn (also .cfg keys)
  speed: 'Pawn chase/walk speed.',
  aggroRange: 'Radius at which a pawn starts chasing.',
  attackRange: 'Melee reach.',
  maxHealth: 'Pawn maximum health.',
  sprite_path: 'Billboard fallback texture (used when the model is missing).',
  scream_path: 'Aggro scream.',
  model_path: 'Pawn model path.',
  model_texture: 'Optional pawn diffuse override.',
  model_scale: 'Pawn model scale.',
  // light
  effect: 'Light effect: 0 NONE, 1 WATERY, 2 TORCH, 3 FIRE, 4 LAMP.',
  flare: 'Billboard halo (0/1).',
  corona: 'Wider, dimmer halo (0/1).',
  period: 'Flicker period in seconds. Scaled once in the shader.',
  cast_shadow: 'Stored but no shadow system exists.',
  is_static: 'Stops flicker phase advance; it does not bake anything.',
  inner_cone: 'Spot inner cone as a COSINE.',
  outer_cone: 'Spot outer cone as a COSINE.',
  // equipment / armor
  defense: 'Armor defense value. Summed across equipped armor by LightningEntityManager.',
  equip_slot: 'Equipment slot (`weapon`, `armor`, `helmet`, `legs`, `boots`, `accessory1`, `accessory2`, `jewelry1`, `jewelry2`).',
  // skill tree
  cost: 'Skill-tree unlock cost in the `cost_type` resource (mana / psychic_energy).',
  tier: 'Skill-tree tier/row (1-based; clamped to >= 1).',
  col: 'Skill-tree column (0-based).',
  row: 'Authored skill-tree row hint; SkillTree lays out by tier and col only.',
  requires: 'Skill def name that must be unlocked before this node.',
  max_health_bonus: 'Skill unlock bonus: flat max health.',
  max_mana_bonus: 'Skill unlock bonus: flat max mana.',
  max_psychic_energy_bonus: 'Skill unlock bonus: flat max psychic energy.',
  move_speed_bonus: 'Skill unlock bonus: additive walk-speed multiplier.',
  // pickup
  item_id: 'Numeric pickup identity.',
  pickup_category: 'Pickup category string (`health`, `weapon`, ...).',
  preview_color: 'Pickup preview tint `(r, g, b)` authored for UI previews (no current runtime reader).',
  value: 'Pickup/consumable value metadata (amount / price; C++ pickups key off item_id and name).',
  respawn_time: 'Respawn seconds. OZONE also accepts a bare 4th positional number.',
  mesh_scale: 'World-pickup mesh scale.',
  // GameUI (SlotBar)
  slot_rects: 'Comma-separated source-texture rects `x,y,w,h` per hotbar cell (no spaces).',
  hud_width_pct: 'Hotbar bar width as a fraction of screen width (`0..1`, default 0.42).',
  hud_bottom_margin: 'Gap in px between the hotbar bar and the screen bottom (default 18).',
  icon_inset: 'Inset in source-texture pixels applied to each cell rect before fitting the icon.',
  show_slot_numbers: '1 = draw the 1..8 slot number in each cell corner.',
  show_slot_name: '1 = draw the selected item name under the bar.',
  // game hierarchy
  modes: 'Comma-separated game-mode list for a `: game` def. No spaces.',
  start_sector: 'Starting sector id.',
  save_enabled: '1/0 save policy.',
  game: 'Owning game id on a `: campaign` def.',
  coop_max_players: 'Authored game-def pacing knob (cooperative player cap); no runtime reader yet.',
  checkpoint_policy: 'Authored game-def checkpoint policy (`mission`); no runtime reader yet.',
  sectors: 'Comma-separated sector list.',
  numerology: 'Sector flavour code.',
  theme: 'Sector theme id.',
  role: 'Sector/objective role.',
  skybox: 'Sector skybox texture path (authored metadata on `: sector`).',
  missions: 'Comma-separated mission list.',
  sector: 'Owning sector id.',
  world: 'World directory name.',
  mode: 'Game mode key.',
  objectives: 'Comma-separated objective ids.',
  next: 'Next mission id (walks the `next=` graph).',
  type: 'Objective type (`kill`, `collect`, ...).',
  target: 'Optional target filter — NPC def name or pickup name.',
  count: 'Required count.',
  topic: 'Trigger topic string (`trigger.enter`); scaffold metadata.',
  once: 'Authored trigger latch flag; OZONE also accepts `once` positionally.',
  team: 'Authored trigger team filter; scaffold metadata.',
  kill_score: 'Score per kill.',
  suicide_penalty: 'Score penalty for suicide.',
  flag_capture_score: 'Score per flag capture.',
  objective_score: 'Score per objective.',
  score_limit: 'Score limit.',
  team_count: 'Team count.',
  respawn_time: 'Respawn delay.',
  time_limit_minutes: 'Match time limit.',
  friendly_fire: '0/1. TDM friendly fire is enemy-only.',
  respawn_enabled: '0/1.',
  score_limit_enabled: '0/1.',
  time_limit_enabled: '0/1.',
  allowed_spawn_pawns: 'Comma-separated allowed pawn defs.',
  allowed_weapons: 'Comma-separated allowed weapon defs.'
};

const HOOK_DOCS = {
  on_fire: 'Runs after a ranged shot passes the ammo/cooldown gate.',
  on_swing: 'Start of a melee swing, before the reach test.',
  on_hit: 'Melee connect (only the `!blocked` branch) or spell impact.',
  on_reload: 'Reload started, manual or automatic.',
  on_cast: 'Spell resolution.',
  on_use: 'Hotbar use key.',
  on_equip: 'Item/weapon equipped.',
  on_unequip: 'Item/weapon unequipped.',
  on_collect: 'Pickup collected.',
  on_unlock: 'Skill-tree node unlocked.',
  on_tick: 'Every frame. 30-step budget; declaring it keeps the instance alive.',
  on_patrol: 'Pawn FSM -> PATROL.',
  on_chase: 'Pawn FSM -> CHASE.',
  on_return: 'Pawn FSM -> RETURN.',
  on_death: 'Pawn FSM -> DEAD.',
  on_enter: 'Zone enter (the bus fallback for `zone.enter`).',
  on_exit: 'Zone exit.',
  on_start: 'Mission/campaign start (fallback for `mission.start`).',
  on_complete: 'Mission/campaign complete.',
  on_world_load: 'World load event.',
  on_zone_enter: 'Namespaced zone.enter handler.',
  on_zone_exit: 'Namespaced zone.exit handler.',
  on_trigger_enter: 'Trigger volume enter.',
  on_trigger_exit: 'Trigger volume exit.',
  on_pickup_collect: 'Pickup collect event.',
  on_entity_chase: 'Pawn chase event.',
  on_entity_patrol: 'Pawn patrol event.',
  on_entity_return: 'Pawn return event.',
  on_entity_death: 'Pawn death event.',
  on_player_hurt: 'Player damaged.',
  on_player_death: 'Player died.',
  on_mission_start: 'Mission start event.',
  on_mission_complete: 'Mission complete event.',
  on_emit: 'Action on a `: event` def (Script Manager event template).'
};

const OPCODE_DOCS = {
  var: '`var <name> = <value>` — declares an int (no dot) or a float (a dot).',
  if: 'Condition block. Supports `&&`, `||` and parentheses; `endif` closes the non-brace form.',
  else: 'Alternative branch.',
  endif: 'Closes a non-brace `if`.',
  goto: '`goto <label>` — jump to a label or action name.',
  jump: 'Alias of `goto`.',
  stop: 'Stop the action body.',
  end: 'Alias of `stop`.',
  say: '`say "text"` — log and stdout.',
  msg: '`msg "text"` — on-screen message.',
  wtflag: '`wtflag <0-63> <value>` — write a toggle flag.',
  rtflag: '`rtflag <0-63>` — read a toggle flag into `$result`.',
  toggle_flag: '`toggle_flag <0-63>` — flip a toggle flag.',
  set_cooldown: '`set_cooldown <seconds>` — overrides this shot\'s fire delay.',
  play_sound: '`play_sound "<path>"` — package-aware one-shot.',
  set_fog: '`set_fog <r> <g> <b> <density>` — pending fog.',
  restore_fog: 'Restore the level\'s authored fog.',
  set_ambient: '`set_ambient <r> <g> <b>` — pending ambient.',
  restore_ambient: 'Restore the level\'s authored ambient.',
  set_skybox: '`set_skybox "<name>"` — pending skybox.',
  restore_skybox: 'Restore the level\'s authored skybox.',
  spawn_pawn: '`spawn_pawn "<DefName>" <x> <y> <z>` — engine Y-up space.',
  spawn_pickup: '`spawn_pickup "<name>" <x> <y> <z> [respawn]` — respawn defaults to 30 s.',
  heal: '`heal <amount>` — deferred player health gain.',
  damage: '`damage <amount>` — deferred player health loss plus the hurt flash.',
  playerstat: '`playerstat <name> <op> <value>` — `= += -= *= /=`; a leading `$` is stripped.',
  consume: 'Remove the consumable from the hotbar.',
  emit_event: '`emit_event "<topic>" [int]` — publish on the event bus.',
  objective: '`objective <id> <op> <value>` — `+=` is the default.',
  set_worldflag: '`set_worldflag <name> <value>` — cross-instance world flag.',
  get_worldflag: '`get_worldflag <name>` — writes `$result`.',
  give_xp: '`give_xp <amount>`.',
  teleport: '`teleport <x> <y> <z>` — engine Y-up space.',
  change_world: '`change_world "<World>"` — queues a world load.',
  grant_item: '`grant_item "<Def>" [qty]` — qty is parsed but ignored; always one.',
  apply_area_damage: '`apply_area_damage <radius> <damage>`.',
  spawn_projectile: '`spawn_projectile <speed> <damage> <life> [count] [spread]` — count/spread are parsed but ignored.',
  play_clip: '`play_clip "<Clip>"` — forced clip on matching pawns, and the held view-model when it matches.'
};

const CFG_KEY_DOCS = {
  name: 'Required def name. Matched by `npc <name>` and by `<name>.ozls` for FSM hooks.',
  speed: 'Walk/chase speed. Parsed by `std::stof` with no try/catch on the client and editor — a non-number TERMINATES the process.',
  aggroRange: 'Radius at which the pawn starts chasing.',
  attackRange: 'Melee reach.',
  damage: 'Contact/melee damage.',
  maxHealth: 'Integer health (`std::stoi`).',
  sprite_path: 'Billboard fallback texture.',
  scream_path: 'Aggro scream sound.',
  model_path: 'GLB/OBJ model. A loadable model replaces the billboard.',
  model_texture: 'Optional diffuse override.',
  model_scale: 'World-space model multiplier.',
  mesh_type: '`static` or `skeletal`. Empty = static.',
  anim_idle: 'Clip name for IDLE.',
  anim_patrol: 'Clip name for PATROL.',
  anim_chase: 'Clip name for CHASE.',
  anim_return: 'Clip name for RETURN.',
  anim_death: 'Clip name for DEAD.',
  anim_speed: 'Clip playback multiplier.',
  animfile: 'External vertex-keyframe `.ozanim` clip for an unrigged model.',
  anim_file: 'Alias of `animfile`.',
  model_y_offset: 'Explicit vertical offset. 0 derives `-bounds.min.y * model_scale`.',
  hover: '1/true/yes = skip gravity and bob around the spawn height.',
  hover_amplitude: 'Hover bob amplitude in units.',
  hover_speed: 'Hover bob speed in rad/s.',
  mesh: 'Roster model path (`characters.cfg`).',
  texture: 'Roster texture override.',
  portrait: 'Roster portrait path; empty renders the mesh.',
  bio: 'Roster flavour text. Do not use a semicolon in the value.',
  accent: 'Roster palette index 0..7.',
  Order: 'Roster display order, comma-separated character ids.'
};

/* ------------------------------------------------------- stat key prefixes */
// Fallback documentation when a stat key has no exact STAT_DOCS entry: hover
// explains the family the key belongs to, while still noting that the parser
// accepts every stat key.
const STAT_PREFIXES = {
  viewmodel_: 'First-person view-model stats (mesh/texture/offset/rot/scale/fov/depth/skeletal/attachment_*).',
  projectile_: 'Projectile stats (speed/lifetime/count/spread/mesh/submesh/scale/texture/color/yaw).',
  fire_: 'Ranged shot stats/audio (fire_rate, fire_sound, fire_volume, fire_pitch).',
  swing_: 'Melee swing stats/audio (swing_speed, swing_sound, swing_volume, swing_pitch).',
  hit_: 'Melee/spell hit audio (hit_sound, hit_volume, hit_pitch).',
  reload_: 'Reload timing/audio (reload_time, reload_sound, reload_volume).',
  equip_: 'Equipment/equip audio (equip_slot, equip_sound, equip_volume).',
  cast_: 'Spell cast stats/audio (cast_time, cast_sound, cast_volume, cast_pitch).',
  jump_: 'Player jump audio (jump_sound, jump_volume).',
  land_: 'Player landing audio (land_sound, land_volume).',
  walk_: 'Player walk-loop audio (walk_sound, walk_volume).',
  run_: 'Player run-loop audio (run_sound, run_volume).',
  hurt_: 'Player hurt audio (hurt_sound, hurt_volume).',
  death_: 'Player death audio (death_sound, death_volume).',
  hud_: 'GameUI hotbar layout (hud_width_pct, hud_bottom_margin, ...).',
  max_: 'Capacities or skill-tree bonuses (max_health, max_mana_bonus, ...).'
};

/* ------------------------------------------------------------- .ozmat data */
// Authoritative reference: Source/Material/OzMaterial.{hpp,cpp} and
// Source/Material/MaterialRegistry.cpp.

const OZMAT_DIRECTIVES = new Set([
  'ozmat', 'material', 'node', 'output', 'bake', 'pos', 'hash', 'baked'
]);

const OZMAT_NODE_TYPES = new Set(['texture', 'constant', 'multiply', 'normal']);

const OZMAT_GATES = new Set(['diffuse', 'alpha', 'normal', 'emissive']);

const OZMAT_CHANNELS = new Set(['r', 'g', 'b', 'a', 'l']);

const OZMAT_DIRECTIVE_DOCS = {
  ozmat: '**`ozmat <version>`** — file header. Must be the first non-comment line; version must be an integer >= 1. Without it `OzMaterial::Parse` rejects the file.',
  material: '**`material "<Name>"`** — graph name. Runtime binding is by NAME (`material=<Name>` / `surfMaterial=` / `face<name>_material=` in OZONE), not by file path. Missing name falls back to the file stem.',
  node: '**`node <id> <type> ...`** — adds one DAG node. `<id>` must be unique. Types: `texture`, `constant`, `multiply`, `normal`.',
  output: '**`output <gate> <node>[.r|.g|.b|.a|.l]`** — wires a node (optionally one channel or luminance) into an output gate. Use `output <gate> -` (or `none`) to leave a gate deliberately unset.',
  bake: '**`bake <width> <height>`** — baked PNG size in pixels (default 256x256, clamped 1..4096). Part of the graph hash, so changing it marks the bake stale.',
  pos: '**`pos <node-id> <x> <y>`** — editor layout hint only. Not part of the hash and a stale/unknown id is ignored.',
  hash: '**`hash <fnv1a>`** — FNV-1a hash of the graph (nodes + outputs + bake size). A missing or mismatched hash makes MaterialRegistry mark the material stale.',
  baked: '**`baked <albedo> <normal> <emissive>`** — baked PNG paths (or `-` for an unset map). `GameData/`-rooted paths resolve verbatim; relative paths resolve beside the `.ozmat`. All three unset = MaterialRegistry rejects the material.'
};

const OZMAT_NODE_TYPE_DOCS = {
  texture: '**`texture "<path>"`** — decodes an image and resamples it to the bake size. Quoted paths keep spaces; a ` //` (space-slash-slash) inside a quoted path is still stripped as a trailing comment before tokenizing.',
  constant: '**`constant r g b a`** — flat RGBA colour in 0..1. Needs exactly four float components after the type.',
  multiply: '**`multiply <nodeA> <nodeB>`** — per-channel product of two nodes (`a.rgba * b.rgba`). Both ids must exist; cycles are parse errors.',
  normal: '**`normal <source> [strength]`** — height-to-tangent-space normal map from the source node\'s luminance. `strength` defaults to 1.0; a value <= 0 falls back to 1.0.'
};

const OZMAT_GATE_DOCS = {
  diffuse: '**`diffuse`** gate — base colour RGB + opacity A. Diffuse multiplies its alpha by the resolved `alpha` gate, if any. An optional `.r/.g/.b/.a/.l` suffix applies a channel selector to the source.',
  alpha: '**`alpha`** gate — opacity only, layered over the diffuse alpha. Defaults to luminance (`.l`) when no channel suffix is given.',
  normal: '**`normal`** gate — tangent-space normal map. Expects a `normal` node (height -> normal) or an image already in tangent space (copied through); alpha is forced to 1.',
  emissive: '**`emissive`** gate — self-illumination added after lighting. Alpha is forced to 1.'
};

const OZMAT_CHANNEL_DOCS = {
  r: '`.r` — red channel selector. In an `output` source, `node.r` feeds that channel.',
  g: '`.g` — green channel selector.',
  b: '`.b` — blue channel selector.',
  a: '`.a` — alpha channel selector.',
  l: '`.l` — luminance channel selector (`0.2126 R + 0.7152 G + 0.0722 B`); the default for the `alpha` gate.'
};

const OZMAT_LANGUAGE_DOCS = {
  channel: 'Channel suffix: `.r` red, `.g` green, `.b` blue, `.a` alpha, `.l` luminance. Normalized to lowercase by `SplitChannel`; anything else stays part of the node id.',
  unset: '`-` / `none` — a deliberately unset output gate (or unset baked map path). A gate left unset is skipped by `Evaluate`.',
  cycle: 'Graph references are resolved after parsing and cycles are rejected as parse errors.'
};

module.exports = {
  ENTITY_TYPES,
  TOP_KEYS,
  BLOCK_KEYS,
  KNOWN_HOOKS,
  OPCODES,
  NUMERIC_CFG_KEYS,
  BOOL_CFG_KEYS,
  INT_CFG_KEYS,
  CFG_KEYS,
  ENTITY_TYPE_DOCS,
  TOP_KEY_DOCS,
  STAT_DOCS,
  HOOK_DOCS,
  OPCODE_DOCS,
  CFG_KEY_DOCS,
  STAT_PREFIXES,
  OZMAT_DIRECTIVES,
  OZMAT_NODE_TYPES,
  OZMAT_GATES,
  OZMAT_CHANNELS,
  OZMAT_DIRECTIVE_DOCS,
  OZMAT_NODE_TYPE_DOCS,
  OZMAT_GATE_DOCS,
  OZMAT_CHANNEL_DOCS,
  OZMAT_LANGUAGE_DOCS
};
