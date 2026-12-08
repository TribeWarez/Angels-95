# AGENTS - Network, server, master and runtime config

Part of the agent rule set; the index is the repo-root `AGENTS.md`. These sections were moved here VERBATIM from AGENTS.md when it outgrew a single read (268 KB). They are rules, not background: read this file before changing anything it covers.

## Runtime config (verified)
- **A locally hosted server must die with the client, and the client says so explicitly.** `LaunchHostedServer` (`Core.hpp`) spawns `AngelServ` DETACHED - `start /B` on Windows, `nohup ... &` elsewhere - because the client must not block on it and must be free to exit, so nothing in the process tree ties the two lifetimes together. Closing the game therefore left an orphan: it kept the UDP port bound (the *next* Host failed to bind), kept heartbeating to the masters, and never reached `save_all_worlds()`. The fix is `--parent-pid <client pid>` (`_getpid()`/`getpid()`), which the server polls once a second and turns into its ordinary graceful shutdown - the same path a SIGTERM takes, sockets then save - rather than a kill. It must be a poll of the CLIENT's pid: the server's own parent is the transient cmd.exe / `nohup` shell, which is gone immediately and says nothing about the client. `--parent-pid` unset = standalone, never watched (the VPS fleet must outlive every client). Verified end to end: `Angels95 --host --shot ...` launches, joins, exits, and the server logs `Client process N exited - stopping hosted server` and is gone within ~1s.
- **Combat is server-authoritative for BOTH weapons and spells, and impacts are replicated.** `PLAYER_ACTION` (`WeaponFireData`) carries an OPTIONAL tail - `def[32]`, `kind` (0 bullet / 1 spell), `element`, `count`, `speed`, `lifetime`, `spread` - gated on `net::kWeaponFireSizeBase`: a pre-tail client sends exactly the base and the receiver zero-fills the rest (`kWeaponFireSizeWithTail`). The def NAME (never a path) is validated with `IsDefNameToken` and resolved against the server's own `LightningEntityRegistry`, so the client cannot invent stats; the old hardcoded speed 20 / lifetime 2 / single projectile is the legacy fallback. **Spells used to send NOTHING**, so a cast could not damage another player; they now go out as `kind=1` from `LightningEntityManager::ResolveSpellCast` (via the `set_on_spell_cast` sink), the server spends mana/PE against its own pool (the client now actually sends its pools in `PlayerUpdateData`; the server clamps them to its max), enforces a per-player cooldown (`ServerPlayer::spell_ready_at`), and either spawns N projectiles or resolves an instant AoE/heal with `GameState::spell_area_damage` (which honours friendly-fire/team rules). `COMBAT_FX` (37) is the impact fan-out: S->C for NPC hits/spell bursts (from `set_on_combat_fx`) and C->S for wall hits, which only the shooter can detect - the server has no world geometry - relayed to same-world players within 60 units. Clients draw remote shots from the relayed `PLAYER_ACTION` (`DrawRemoteProjectiles`; the `ClientProjectile` list was received and never rendered before).
- **Player hit volumes are BODIES, not eye spheres, and the test is swept.** The server used a 2.0 sphere at the player's transmitted CAMERA position, so shots at the drawn torso/legs missed while shots at the air around the aim line hit ("the arrow is the hitbox"), and a fast round could tunnel between ticks. `Source/Physics/HitVolume.hpp` (raylib-free, server-safe) builds a feet-anchored capsule from an eye position (`kEyeHeight` 2.0 / `kBodyHeight` 2.8 / `kBodyRadius` 0.75, matching PlayerMovement's defaults) and tests the projectile's segment for this tick against it. Keep those constants in step with `PlayerMovement.hpp`; pinned by `test_projectile_hits_body_volume` (legs hit, above-head miss, 30-unit single-tick sweep hit).
- **NPCs use the same swept capsule, and NPCs cannot reach a player above them.** Their old test was a 2.0 sphere at the NPC's FEET (so a tall Skaarj was hittable only around the legs); the server now uses a 2.4-unit capsule from the feet, and the CLIENT derives the height/radius from the same mesh bounds + ground offset `DrawAll` uses, so the target matches the drawn model. Separately, NPC aggro/attack is HORIZONTAL (the server has no collision mesh) and therefore gated on feet within 3 units: a player hovering/noclipping over an enemy is not "in range". Pinned by `test_npc_cannot_reach_a_hovering_player`.
- **`PLAYER_UPDATE` is relayed to SAME-WORLD players only, and a world change clears the receiver's remote list.** Every world is authored near the origin, so a global relay drew a player who was in world B at their world-B coordinates in world A - "I can see the other player although we are in different worlds". `WORLD_CHANGE` also clears `m_remote_players` so a stale body cannot linger across the switch.
- **The DEAD state is re-asserted about once a second while a respawn is pending.** `PLAYER_STATE` is a one-shot on UDP; losing it left the victim's client believing it was alive while the server teleported it on respawn - read as "I was randomly teleported". The client gates the one-shot death effects (`StripWeaponsExcept`, death sound, `player.death`) on the dead TRANSITION so the repeats cannot re-fire them.
- **`AngelServ` must resolve the install root before it reads ANY relative path.** `GameData` (worlds, pawn defs, saves), `System/Data` (the `.ozpak`/`.oztex`/`.ozsnd` packages) and `System/OzServer.ini` are all relative literals, but the natural way to start a server - `System\AngelServ.exe` from `System\` - makes every one of them resolve into `System\<...>`, where none exist. The old behaviour was the worst kind: `scan_worlds` logged one `ERROR` and returned, and the server **came up anyway with zero worlds and zero entity defs**. A joining client simply kept rendering its own locally loaded world, so the session looked hosted while nothing was interactive - no pickups, no NPCs, and every collect rejected `UNKNOWN_WORLD` because world 0 did not exist server-side. `EnsureProjectRoot(argv[0])` (first statement in `main`, before `Log::set_file_name`) walks: cwd -> cwd's parent (`<root>/System`) -> the executable's grandparent (`<root>/System/<exe>`), and an empty `g_world_list` now **refuses to start** with a message naming the cwd and `--dir`. Pinned by `test_server_refuses_empty_world_list`.
- **Client:** reads/writes `System/Angels95.ini` for real (loaded via
  `LoadClientSettings()` before `InitWindow` so window size/VSync/MSAA apply at
  creation; saved on exit by a static dtor in `Main.cpp`). Settings are grouped
  by concern under `[AngelTech.Window]`, `[AngelTech.Render]`,
  `[AngelTech.Audio]`, `[AngelTech.Gameplay]`, `[AngelTech.Input]`,
  `[AngelTech.HUD]` and `[AngelTech.Debug]` (constants in
  `ClientSettings.hpp`); bindings stay in `[Keybinds]`. A legacy flat
  `[Settings]` block is still read per key and is migrated into those sections
  on the next save. The parser is `Source/IniConfig.hpp`.
  `SaveClientSettings` loads the file before writing and uses
  `IniConfig::SaveOrdered`, because the plain `Save()` walks unordered_maps
  (the file reshuffles on every exit) and writes only the keys it was given
  (which used to delete `[MasterServers]` on every quit). The build scripts'
  template ini is only a fallback. `[MasterServers]` (keys `Master`, `Master1`..)
  lists internet master URLs (http:// or https://), read by
  `Source/Server/Master/MasterList.hpp`. Default when unset:
`https://angels95.tribewarez.com/master`. TLS uses WinHTTP (Windows) / `curl`
(Linux) — see `Source/Server/Master/MasterHttp.hpp`; Windows links `-lwinhttp`.
  `IniConfig` strips a leading UTF-8 BOM. PowerShell's
  `Set-Content -Encoding UTF8` (the build scripts and CI) and Notepad both write
  one, and its bytes are not in the whitespace trim set — so before this the
  FIRST section of `System/Angels95.ini` never parsed and every key in it was
  dropped. Harmless while that section was the unused `[Video]` template block;
  a real bug once it holds settings.
- **Server:** `System/OzServer.ini` is a template written by build scripts -
  never read at runtime. Server behavior is controlled entirely by CLI flags
  (`--port`, `--http-port`, `--dir`, `--master`, `--master-http`, `--public-ip`,
  `--server-name`).
- `AngelEd` reads its INI (`g_config.Load("System/AngelEd.ini")`).
- **Player profiles:** `System/PlayerProfiles.ini`, written by
  `Source/PlayerProfile.{hpp,cpp}` (`PlayerProfileManager::Instance()`). Holds
  player slots (`displayName`, `modelPath`, `voiceSet`, `team`) edited in the
  title menu's Character pane (`Source/Menu/TitleMenu.hpp`). Loaded once in
  `AngelTechInit()` and re-saved on every mutation (no exit hook), so reopening
  the pane never discards edits. The struct is **raylib-free** so AngelEd and the
  server can read the same file; `SetPath()` redirects it for tests. One
  `[Profiles]` section with `Profile<N>_*` keys — **not** one section per profile,
  because `IniConfig` stores sections in an `unordered_map` and per-profile
  sections would come back in arbitrary order. Writing bypasses `IniConfig::Save`
  (unordered) to keep the file hand-editable; loading still uses `IniConfig`.
- **Profile over the wire (protocol v2):** the active profile is attached to
  `CLIENT_AUTH` as `net::ClientAuthPayload` (packed, with a `structSize`
  forward-compat field so optional fields can be appended without another bump).
  `PROTOCOL_VERSION` went 1->2 and is now actually sent and checked - it was a
  dead constant before, so there had been **no** version negotiation on the wire.
  A payload shorter than `kAuthSizeV2` is a v1 peer and is still accepted with
  generated defaults; an unrecognised `protocolVersion` is **rejected** rather
  than guessed at, because a misparse here assigns the wrong identity to a player.
  **Trust model - every field in that payload is client-claimed.** The server
  sanitises with `net::SanitizeDisplayName` (strips C0/DEL, keeps UTF-8),
  `net::SanitizeAssetRef` (ASCII only, **rejects `..` path segments**) and
  `net::ClampRequestedTeam` (out of range -> 0, never clamps onto a real team).
  `modelPath`/`voiceSet` are **opaque strings the server never opens or
  resolves** - if a future server-side loader ever consumes `modelPath` it must
  treat it as untrusted input. Display names are de-duplicated via
  `net::MakeUniqueName` because GameState persists save data keyed by name, so
  two players sharing one would collide. The server replies `PROFILE_STATE` so the
  client learns what was actually accepted instead of assuming its own values
  were honoured.
  **Team is NOT trusted and NOT assigned yet - the server has no team concept at
  all.** `ServerPlayer::team` (server-owned, always 0 today) is the only field
  gameplay may read; `requested_team` is the untrusted client hint, recorded for
  a future team system. Nothing may score or match on `requested_team`.
  Covered by `tests/Network.test.cpp` (profile round-trip and de-duplication run
  over a real loopback socket).

## Build identity, master listing and TDM teams

- **`Source/Version.hpp` is the ONE build identity.** `OZ_BUILD_VERSION` is
  injected by the build (`make BUILD_VERSION=b100`, CI sets it to
  `${{ github.ref_name }}`) and falls back to `"dev"`. It feeds the AngelServ
  startup log, `--version`, the heartbeat `gamever`, `/status`, LAN discovery,
  the title footer and About. The old `"build b58"` literal and the `"0.2.1"`
  heartbeat/`/status` constants were hand-edited and never changed: every build
  claimed the same version. **`gamever` is a build id; `proto` is the enforced
  wire id (`net::PROTOCOL_VERSION`).** Do not put the protocol number only in
  `gamever` — a client cannot compare a string.
- **`proto` is an optional heartbeat/JSON field** (`MasterProtocol.hpp`) and is
  in `/status` too; 0 means a legacy master that omitted it. The browser shows
  `Build:`/`Protocol:` and refuses a non-zero mismatch with the real reason
  (the server drops a mismatched `CLIENT_AUTH` and the client would only see a
  timeout).
- **The heartbeat limiter keys on the announced `ip:port`, not the source IP.**
  `HeartbeatLimiter` (`MasterProtocol.hpp`, unit-tested) also has a coarse
  per-source cap (10/s) and is pruned. The old per-source-only limit meant four
  servers on one `network_mode: host` VPS could never all be listed; the
  membership was decided by phase drift. `MasterUplink` also jitters its first
  send and its 30 s cadence, and logs a non-2xx HTTP heartbeat at **WARN**
  (`HttpRequest` returns true for a 400, so rate limiting used to log as INFO).
- **`publicip` is trusted only from a PRIVATE source** (`ResolveAnnouncedIp`).
  A public source already is the listed address; trusting its claim lets any
  host poison the list. The private case is the LAN / local reverse-proxy /
  Docker-DNAT case, where the claimed public address is the only usable one.
- **The advertised `maxplayers` is the world's `levelinfo maxPlayers`**
  (`GameState::max_players()`), not `net::MAX_PLAYERS` (32). The shipped levels
  author 8; the browser used to show 24 phantom slots. `on_player_join` now
  acts on `add_player` returning nothing: it sends "server is full" and kicks,
  instead of leaving a ghost connected at the network layer.
- **Arena matches end, hold an intermission, and restart.** Deathmatch has `teamCount` 1, so
  every player is on team 0, and the team check summed EVERYONE's frags into `teamScores[0]`: a
  30-frag match ended after 30 kills between all players and announced "Team 0 wins". Free-for-all
  arena modes now use `CheckPlayerWinConditions` (per-player frag limit; time limit -> leader, tie
  -> draw), evaluated on the kill itself. Once decided, `register_kill` and `damage_player` are
  frozen, `GameTypeInfo::intermissionSeconds` (10, `.ozls` key `intermission_seconds`) counts
  down in `tick()`, then `reset_match()` zeroes score/kills/deaths, respawns every connected
  player on a chosen pad (all marked dead first so `choose_spawn` spreads them), restores every
  pickup through the normal respawn report and drops projectiles. Non-arena modes keep the old
  "ends for good" rule. **`intermissionSeconds` is the LAST field of `GameTypeInfo` on purpose**:
  the built-in table is positional aggregate init. `SCORE_STATE` carries a second optional tail
  `ScoreStateMatch {winningPlayer, intermissionSeconds}` (gate `kScoreStateSizeWithMatch`, no
  protocol bump). The client stamps `match_over_at` on the transition only (it re-stamped on every
  1 Hz row, restarting the banner) and CLEARS `m_matchOver` when a row says the match is live
  again; the HUD forces the full scoreboard open for the intermission with the winner and a
  countdown. The server's "Match over" chat used to repeat every second; it now fires on the
  end and restart transitions only.
- **TDM friendly fire is enemy-only.** The projectile PvP loop skips a
  same-team target when `m_gameTypeInfo.teamBased`, and `register_kill` refuses
  to score a team kill even if a future caller reaches it directly. With
  `friendlyFire=1` (the deployed mode worlds) the old code was all-vs-all AND
  awarded the killer's team a point for a teammate kill.
- **`--bind` now binds both sockets on both daemons.** `NetworkServer::init`
  takes the bind address (AngelServ's game UDP used to be INADDR_ANY while only
  the HTTP listener honoured `--bind`), and AngelMaster's `http_listen` uses
  the resolved `--bind` too. The master also reads the full HTTP request body
  (Content-Length) instead of one `recv`.
- **Release pipeline:** b95/b96 exist as git tags but have **no GitHub
  Releases** because the CI b95/b96 runs fail at `make test`; the infra
  auto-updater polls `releases/latest`, so it stayed on b94. The failure was
  the bare `Angels95` ignore pattern swallowing `GameData/Game/Angels95/`:
  a fresh checkout had no `: game` defs and `test_game`/`test_game_state`
  failed at `gm.Loaded()`. `.gitignore` now anchors the root binaries
  (`/Angels95`, `/AngelServ`, …) and the 25 hierarchy files are tracked.
  **b97 was tagged before that fix and also failed; b98 carried the fixes but
  its Linux job then failed at miniz (`ftello`/`fseeko` under `-std=c99`), so
  its release is Windows-only; b100 pins the Linux runner to `ubuntu-24.04`
  and gates GLIBC <= 2.39, and is the first USABLE release.** b99 had all
  assets but was built on the new `ubuntu-latest`/glibc 2.43: `sqrtf`/`atan2f`
  required `GLIBC_2.43`, every AngelServ container died on the `ubuntu:24.04`
  image, and the public fleet went down. Do not rewrite the pushed b97 tag.
  Fixing the Linux `make test` job is what unblocks the infra, not a master
  rebuild alone (`Master.cpp` is unchanged since b77).

## LAN discovery (`NetworkDiscovery`, UDP 27100)

- **A probe/announce must target MORE than `255.255.255.255`.** Windows sends a global broadcast out of **one** interface, whichever the routing table picks, so a VPN, Hyper-V or WSL adapter silently swallows it and the server is invisible on the real LAN while it is listening perfectly on 27015/27100. Measured on the dev box: the only `OZRESPONSE` came back from the WSL adapter (`172.17.208.x`) while the actual LAN is `192.168.2.x`.
- **The per-interface address comes from the OS, never from a `/24` guess.** Windows `SIO_GET_INTERFACE_LIST` (`ws2_32`, no `iphlpapi` dependency) reports `iiBroadcastAddress` as **`255.255.255.255` for every adapter** (measured — it is the very value that gets swallowed), but `iiNetmask` is real, so the directed address is derived as `(addr & mask) | ~mask`. POSIX uses `getifaddrs()`'s `ifa_broadaddr`, falling back to the same mask derivation. Loopback is always included, so a same-host server is discoverable (and the round-trip test does not depend on broadcast delivery). APIPA (`169.254/16`) is skipped.
- **A scan ENDS, and it says why.** `BeginScan(now)` / `TickScan(now, 5s)` return `Scanning | Found | TimedOut`; the LAN tab shows "Scanning… (N addresses probed)" and then either the found list or "No LAN servers answered in 5s…" with a firewall hint. `last_error()`, `probes_sent()`, `send_failures()`, `replies_seen()` and `targets()` are exposed and logged, so a failed scan is a diagnosis, not a spinner.
- **Every syscall is checked and reported through `OZ_*`, not `fprintf(stderr)`.** `socket()`, `SO_BROADCAST`, `bind()`, the non-blocking switch, every `sendto` and the probe reply carry the OS error text (`WSA error N` / `strerror`). `SO_REUSEADDR` is **deliberately not set on Windows**: it lets a second socket steal the same port silently, which is exactly the hidden failure this class must surface — so a second server on the host now fails `bind()` loudly instead.
- **The LAN tab scans on entry** rather than opening empty until "Scan LAN" is pressed.
- **Tests are end-to-end, not shape-only.** `test_discovery_probe_reply_roundtrip` starts a real server-mode discovery and a real client-mode one on a private port, sends a probe, pumps both sockets and asserts the discovered record (name/version/port/players/map/HTTP/password) plus `replies_seen()`; `test_discovery_scan_is_bounded` pins the timeout state machine; `test_discovery_broadcast_targets` asserts global-first, loopback-flagged, and no link-local target.
- **The client needs a firewall rule TOO, and the fixed reply port is why.** A probe is a **broadcast**, but the answer is a **unicast** from the server's own address, so Windows' stateful UDP filter does not associate the reply with the outbound probe and drops it. That produces a very specific asymmetry: the machine with a rule for `AngelServ.exe` is visible to everyone, while its client sees nobody. The client therefore binds a **fixed** reply port (`CLIENT_DISCOVERY_PORT`, discovery_port + 1 = 27101 by default) instead of an ephemeral one — an ephemeral port cannot be described by a rule — and falls back to ephemeral with a warning only when the port is taken.
  ```
  netsh advfirewall firewall add rule name="angelserv-in" dir=in action=allow ^
      program="<FULL path to System\AngelServ.exe>" protocol=any enable=yes
  netsh advfirewall firewall add rule name="angels95-in" dir=in action=allow ^
      program="<FULL path to System\Angels95.exe>" protocol=any enable=yes
  ```
  `program=` needs the **real absolute path** (`<...>` above is a placeholder netsh rejects with "invalid characters"). A `-Verb RunAs` / Administrator prompt is required. `AngelEd.exe` needs no rule.
- **`profile` is the second trap.** A rule with no `profile=` applies to all, but a machine may already carry profile-split rules — this dev box has `angelserv` **allow** on Private/Domain and explicit **block** on Public, so a network Windows classifies as Public makes the server unreachable even though it is listening. Check with `Get-NetConnectionProfile` (a home LAN must read `Private`; marking the network Private is usually the better fix than opening Public).
  Rule the diagnosis by hand before blaming the code: `netsh advfirewall firewall show rule name=all | findstr /i angelserv`, then `Get-NetConnectionProfile`.

## Networked pickups (`PickupPawns` + `PawnSystem::ApplyPickupNetState`)
Three lists exist and confusing any two of them is what made pickups look broken:
1. the **server's** `ServerPickup` (authoritative, `GameState::m_worlds`),
2. the **client's shadow** `ClientPickup` (`OmegaClient::m_pickups`) — the client's view of the server,
3. the **drawn** `PickupNode` (`PawnSystem::m_pickups`) — what you actually see.
- **(2) drives (3), via `netId`.** `OmegaClient::set_on_pickups_changed` fires from a *copy* taken under `m_msg_mutex`; `Main.cpp` converts it and calls `PawnSystem::ApplyPickupNetState(net, world_index)`. Previously the collect flipped `active` on **(2)** only, so the mesh never vanished and every walk back re-requested an already-consumed pickup.
- **`PickupNode::netId` is the file-order index of the `pickup` line in `World.ozone`,** matching `seed_world_entities`' `nextPickupId++`. Both sides must keep enumerating the parsed primitives in file order or a collect targets the wrong physical pickup. `tests/GameState.test.cpp` pins the server side by re-reading the file independently.
- Matching is on `netId`, **not** `id` — `PickupNode::id` is a local handle from a counter shared with every other entity type.
- **`netId == -1` means "not the server's"** (e.g. a script `spawn_pickup`); `ApplyPickupNetState` leaves those alone rather than hiding a scripted pickup MP never owned. A drawn node with a `netId` but *no* server entry is left alone and **reported** — hiding on a partial snapshot is how a whole level disappears.
- **Nothing about a refused collect is silent.** `GameState::collect_pickup` returns a `PickupReject` (`UNKNOWN_PLAYER`/`WRONG_WORLD`/`UNKNOWN_WORLD`/`NOT_FOUND`/`OUT_OF_RANGE`), logged by the server, which then answers with a re-sync snapshot of the player's own world. Previously all four paths were a bare `return false` with no log and no reply, which turned the bug into a four-way guess.
- **Three ways state re-syncs:** the join snapshot, the server's 15 s per-player/own-world resync (UDP gives no delivery guarantee, so one lost `PICKUP_RESPAWN` used to strand a pickup permanently), and `PICKUP_RESYNC` (client-initiated, `PickupPawns` fires it when it has local pickups but no server state for the world).
- **`PickupRespawnData::typeName` is an OPTIONAL TRAILING FIELD.** Gate on `net::kPickupRespawnSizeBase`, never `sizeof()`. Requiring `sizeof()` made a client drop every message from a server predating the field — silently, a whole world's pickups at once. Same forward-compatible tail pattern as `ClientAuthPayload::structSize`; **no `PROTOCOL_VERSION` bump**, and `PICKUP_RESYNC = 26` is a new `MessageType` which is compatible by definition.
- **The snapshot must carry INACTIVE pickups too, and `active` is a second optional tail.** `send_pickup_snapshot` (join, re-sync answer, 15 s loop) uses `GameState::for_each_pickup`, not `for_each_active_pickup`. The client draws its own copy of every `pickup` line from `World.ozone`, so a pickup another player had already taken was absent from the snapshot, stayed **drawn forever**, and every walk-over was refused `NOT_FOUND` — the server had nothing to tell it. `PickupRespawnData::active` (gate on `kPickupRespawnSizeWithActive`; a shorter message means ACTIVE, because a legacy server only ever sent live pickups) makes the client apply `p.active = false`. Pinned by `test_pickup_snapshot_carries_inactive_state`.
- **`scan_worlds` must SORT `g_world_list`.** Plain co-op places every joiner in world 0, and the list came straight from `FindFirstFile`/`readdir`: Windows returns index order, Linux returns directory-hash order, so the same build started in a different world per host — the deployed fleet kept landing in `Dessert_Dreams` and the scene handshake then moved every joining client there. The sort makes world 0 deterministic (and keeps `current_map_name`/`/map` in agreement with the actual join world).
- **`g_network_world_index` must never be `-1`.** `-1` makes `PickupPawns`' `p.world_index != local_world` filter reject every pickup *and* the server's world check reject every collect, with nothing sent and nothing logged. A parse miss now keeps the previous value and warns.
- **A NOCLIP player does not collect, and that is a shared-state rule.** `PickupPawns::Update` is skipped while `g_playerMovement.isNoClip` (Main.cpp). Noclip lets a player fly through the whole map, and the walk-over scan is 2u at 4 Hz, so a flight path hoovers every pickup on it; the server applies and broadcasts each collect, and the other players then find them inactive for the 20-60 s respawn - with `KEY`/`COIN` never respawning at all. Reported as "I can't pick anything up while the other player is in noclip". Noclip is an observer/dev mode, so it must not touch the shared world; the same applies to anything else added to that mode later. (The server cannot enforce this: noclip is client-only and not in `PlayerUpdateData`, so this is a client-side rule, like the rest of the movement modes.)
- `OmegaClient::on_disconnected` clears `m_pickups`, `m_pending_collects` and `m_scores`; they are per-session server state.

- **A multiplayer pickup is NEVER consumed for the session.** `ServerPickup::respawnable` is seeded **true for every type** from both the world file and the procedural fallback, and `pickup_respawn_delay()` always resolves to a positive delay: the authored 4th number when it is > 0, otherwise the type default, otherwise `kPickupRespawnFallback` (30 s). So an authored `0` - and `KEY`/`COIN`, whose table entry is 0 and used to mean "never respawn" - come back like everything else. The collect effects are idempotent and `AdvanceObjective` refuses to move an objective past its target, so a re-collectable key cannot farm a campaign objective. **The world SAVE cannot undo this**: `load_world_state` restores only the position, the value, `active` and the elapsed timer - `respawnable` is forced true and `respawn_time` re-derived, because a save written by an older build can hold `respawnable = 0` for a KEY/COIN, and trusting that file would resurrect "picked up once and gone" on any server with history.
- **Both delivery paths are load-bearing and were verified separately, on a live server, standing on the west-yard shotgun.** The 30 s respawn came back on the *join snapshot* after a rejoin (`shots: before/after`), and `PICKUP_RESPAWN` reached a client that stayed connected across it (`Pickups reconciled (world 13): 0 hidden, 1 restored`, then the server logged a second collect because the camera was standing on the spot). Testing only the rejoin path would have missed a broken broadcast, and vice versa.
- **A pickup that respawns under a player standing on it is re-collected within a second**, which looks like "it never came back" from that player's own screen while everyone else sees it. That is correct for a pickup that respawns into your body, but it is why "it does not respawn" reports need the `Pickups reconciled ... restored` line in the client log before believing them.

## World routing (`REQUEST_WORLD` / `WORLD_CHANGE`)
- **A packaged install has no `GameData/Worlds`, so the SERVER has three resolvers of its own, and all three were missing.** `scan_worlds` enumerated only directories, so an installed `AngelServ` logged `scan: couldnt open GameData/Worlds` and then refused to start ("no worlds found") - which killed `--host`, the Co-op pane's Host button and every self-hosted session from the installer, while the client listed the worlds fine. It now merges `ServerPackagedWorlds(g_gamedata_dir)` (`System/Data/Zones/world_*.ozone`, found relative to `--dir` first) after the authored scan, and `EnsureProjectRoot` accepts a root that has `System/Data/Zones` instead of requiring `GameData/Worlds` (otherwise a shortcut launched from `System\` left every relative path one level off). `ServerWorldOzonePath` resolves the authored `World.ozone` first, then the packaged container; it replaced three hand-built `gamedata_dir + "/Worlds/" + name + "/World.ozone"` strings (rules/levelinfo pass, entity seeding, HTTP `/map`) - add a fourth and the packaged install loads an empty world there. **The server also never called `PackageAssetLoader::Init()`**, so an installed server reported `LightningRegistry: loaded 0 entity definitions` and fell back to hardcoded pawn stats: no packaged pickups, weapons or NPC defs. `InitEntityContentSources()` (declared in `LightningEntityRegistry.hpp`, defined in its .cpp, called from the server before `Init()`) is that call, and `PackageAssetLoader::Init()` is now idempotent so the client's own startup call and the registry's cannot double-scan. It cannot be called from `Server.cpp` directly: that TU has `windows.h` in, and `PackageAssetLoader.hpp` includes `raylib.h`. Pinned by `tests/GameState.test.cpp` (`server resolves packaged worlds...`).
- **`ServerPlayer::world_index` was written ONCE at creation and never updated**, so it was permanently `0`. There was no server-side world-switch mechanism at all, which made three authoritative checks compare against 0 forever: `collect_pickup`'s `WRONG_WORLD` reject, `MELEE_HIT`'s world match, and the 15 s per-player pickup resync. Any server whose active world was not index 0 rejected **every** collect and dropped **every** melee hit — silently except for one `OZ_WARN` on the melee path. `tests/GameState.test.cpp` had a `FIXME` acknowledging it.
- **`REQUEST_WORLD` (27) is client → server and the index is UNTRUSTED.** The client names a world by position in the server's own list, so the handler bounds-checks it against `GameState::world_count()` before it reaches anything that indexes `m_worlds`. A refused request **must be reported, not silent** — otherwise the client waits forever for a world it never got. It answers with the world the player is *actually* in, so the client reconciles rather than assuming it is lost. Re-requesting the current world still answers, so a client retrying after a lost datagram converges.
- **`WORLD_CHANGE` (28) is server → client and is sent on JOIN as well as on request.** The client's request is advisory; it must learn the server's decision rather than assume its own took. `accepted == 0` means refused and `world_index` is then where the player remains. It is sent **before** the pickup snapshot on join, because that snapshot is scoped to the player's world and the client derives its own index from this message.
- **Gate on `net::kWorldChangeSizeBase`, never `sizeof()`.** The tails are optional for the same reason `PickupRespawnData::typeName` is: requiring the full size made a client drop every message from a server predating the field. **No `PROTOCOL_VERSION` bump** — a new `MessageType` is forward/backward compatible by definition, the same reasoning as `SCORE_STATE` and `PICKUP_RESYNC`. 
  - `kWorldChangeSizeBase = offsetof(WorldChangeData, spawnX)` gates the world/accepted fields only.
  - `kWorldChangeSizeWithSpawn = offsetof(WorldChangeData, mission)` gates the spawn tail.

## Player state, death, hit FX and the scoreboard

- **`PLAYER_STATE` (34) carries a FEET position, and only on a respawn.** `ps.x/y/z` is `ServerPlayer::position`, which `respawn_dead_player` has just set from `choose_spawn` / `ws->spawn_*` - i.e. the authored `playerstart`, whose `z` is the floor. The client camera is an EYE, so the client must add `PLAYER_EYE_HEIGHT` **before** `SnapCameraFeetToGround`, which itself subtracts it: `MainCamera.position = {x, y + PLAYER_EYE_HEIGHT, z}`. Passing the feet straight through made the snap cast down from 2 units *under* the slab, find no floor and leave the respawned player buried - and it looked intermittent because a local respawn path (next bullet) raced it. The join path (`g_netJoinSpawn`) already did this correctly; the two must stay identical.
- **The single-player death/respawn block in `Core.hpp` is gated on `!g_network_enabled`, and must stay that way.** In multiplayer the server owns death: it sets `dead`/`respawn_at`, resets health and teleports on `PLAYER_STATE`. Running the local block as well gave the client a second 5 s respawn clock that fought the server's 3 s one and dropped the player on a random local pad - the other half of the "spawned under the ground" bug, and the source of the death count that opened the GAME OVER overlay in a deathmatch.
- **`PLAYER_HIT` (35) is a server -> client(s) message, additive.** `{victim_id, attacker_id, x/y/z, dir_x/y/z, damage}`. It exists because damage is server-authoritative: `PLAYER_STATE` goes only to the victim, so the *attacker* never learned where their shot landed and nothing was drawn for a PvP hit, while an NPC hit sprays blood locally. `GameState::set_on_player_hit` fires from `tick_projectiles` **before** `damage_player` (so the effect describes the impact, not the corpse) and `Server.cpp` fans it out to the attacker, the victim and anyone in the same world within 40 units - scoped by world because every shipped world is authored near the origin. `dir_*` is the impact's OUTWARD normal (the shot's travel reversed), the same vector the local NPC path uses, so the client hands it straight to `CombatFX::SpawnImpact` + `SpawnBlood` exactly as that path does.
- **`SCORE_STATE` is broadcast to EVERY player, one row per player.** The loop used to send a row only to the player it named (`if (np.id != p.id) continue`), so `OmegaClient::m_scores` could only ever hold one entry - the client's own - and the scoreboard read empty in multiplayer however many people were in the match.
- **The scoreboard columns are an OPTIONAL TRAILING TAIL** (`ScoreStateTotals` = `name[24]`, `kills`, `deaths`), read only when `msg.size >= kScoreStateSizeWithTotals`; a base-only message leaves the previous totals alone (never zeroes a live table) and the row degrades to `P<id> <score>`. The wire layout is `ScoreStateData` **followed by** `ScoreStateTotals`, built with two memcpys and not one packed struct: the base has tail padding, so a combined struct's field offsets would depend on the compiler while the reader slices by `sizeof(ScoreStateData)`. **No `PROTOCOL_VERSION` bump.**
- **`ServerPlayer::kills`/`deaths` are the scoreboard's counters and are independent of `score`.** `deaths++` in `damage_player`'s death transition (suicides included), `kills++` in `register_kill`'s scoring path. `score` is what the mode's win condition watches and only moves in arena modes; the K/D columns must count in every mode, which is why they are separate fields.

## Remote players: rotation, and gunshot/footstep audio

- **Yaw AND pitch are both on the wire, and both are used.** `PlayerUpdateData` carries `yaw`/`pitch` (computed in `Main.cpp` as `atan2f(fwd.x, fwd.z)` / `asinf(fwd.y)`), `Server.cpp` relays the sender's own payload, and `DrawRemotePlayers3D` applies yaw to the model plus a chest-anchored aim line that follows the transmitted pitch. Before that line existed, pitch was transmitted and thrown away, so a player scanning the catwalk was indistinguishable from one staring at the floor.
- **`PlayerModel::kFacingOffsetDeg` maps a mesh's AUTHORED forward axis onto that yaw, and it is 0.** Yaw 0 is +Z in engine space and the sender's forward is `(sin yaw, 0, cos yaw)`; the shipped Plague Arcanist GLB is authored facing +Z, so no correction is needed. It sat at **180** for years, left over from the PSX Killer rig the model replaced in **b88** and never re-checked - every player was drawn 180 degrees backwards, so standing in front of someone showed their back and the body pointed opposite its own aim line. A future character authored facing -Z needs 180, one facing +/-X needs 270/90; there is no per-character override (`CharacterDef` has no facing field), so **all characters must share the authored axis**. Measure it, do not assume: put a client at a known yaw and photograph it from the front. The offset is invisible in the yaw-only path - only the body/aim-line disagreement exposed it.
- **A remote player's colour must never be black or transparent.** `id_to_color_packed` used to pack the blue channel with `(c >> 16) & 0xFF0000`, which keeps bits 32..39 of a 32-bit value - always 0 - so every generated colour was red/green only and player 0 (`c == 0`) was pure black, invisible as a facing indicator on the dark floor. It now steps a hue by the golden ratio and packs AABBGGRR like `unpack_color`.
- **`PLAYER_SOUND` (36) is the one-shot audio channel: gunshots and footsteps ride the same message.** `{player_id, kind, x/y/z, def[32]}`; the server overwrites `player_id`, refuses a dead sender, and relays to the other players **in the same world**. `kind` is `PlayerSoundKind` (FIRE / STEP_WALK / STEP_RUN) and `def` is a def NAME, never a path.
- **The asset path never travels - a def NAME does, and the receiver resolves it against its own content.** `net::IsDefNameToken` is the trust boundary (printable, no `/ \ :`, bounded; empty = the Player def) and it is unit-tested in `tests/Network.test.cpp`. `Main.cpp`'s `ResolveDefSound` then mirrors `WeaponBehaviour::PlayWeaponSound`: the weapon def's `fire_sound`/`fire_volume`/`fire_pitch`, or the same hardcoded `machgf3b.wav` fallback, so a peer's shot is the sound the shooter heard even on a content mismatch. Footsteps resolve `walk_sound`/`run_sound` off the `Player` def and fall back to `WalkingSound.mp3`, the file the local footstep loop falls back to.
- **The claimed position is CLAMPED, not trusted**: within 8 units of the server's own copy of that player, which covers a muzzle offset plus prediction error but stops a client baiting someone with a sound across the map. Only the position is clamped, because it is the only field used as a place.
- **Footsteps are sent per STEP, not as a loop.** The local footstep sound is a continuous loop (`PlayWalkLoop`) with no step phase, so `PlayerController::UpdateFootsteps` keeps its own accumulator (one step per PI, the same rate the head-bob uses) and fires an injected sink; `Main.cpp` forwards it to `send_player_sound`. A receiver only sees 60 Hz position jumps, so the sender is the side that knows the stride.
- **3D is synthesised, because raylib's `Sound` is non-positional.** `oz::audio::ComputeSpatialGain` (`Source/Audio/SpatialAudio.hpp`, raylib-free and tested) owns the rules: quadratic fade to silence at `maxDistance`, pan from the source direction projected on the listener's right vector, pan faded in over the first 4 units, and `{0,0}` for a non-finite input so NaN can never reach `SetSoundPan`. `SoundManager::PlayStatSound3D` applies it; the listener is set once per frame from the camera in `DrawWorld`.
- **A 3D play NEVER reuses the shared `PlayStatSound` handle.** `PlaySound` on a busy handle restarts it, so panning a distant shot would cut the local player's own shot and replace it with someone else's. Each path gets up to 4 `LoadSoundAlias` voices (shared sample data, independent volume/pan), pruned after 20 idle seconds - and `ResetWorldAudio` unloads the ALIASES BEFORE the base handles, since unloading the base is what frees the sample data they point at.
- **`OZ_SOUND_SELFTEST=1` sends one `PLAYER_SOUND` (fire, `Pistol_01`) on the first connected frame**, so a two-client session can exercise the whole path with nobody pulling a trigger; the `PLAYER_SOUND` field is not echoed to its sender, so one client cannot test it alone. The receiving client logs ONE `Remote sound kind=... -> path=...` line per kind per session - the first thing to check when a report is "I cannot hear other players".
- **`--shot-cam` is re-applied EVERY frame.** It used to be applied once (guarded by `camApplied`), so anything that moved `MainCamera` afterwards - a multiplayer join placing the player on a spawn pad, a world load, `--host` - captured that view instead of the requested one while still reporting a successful run. The benchmark camera has always worked this way.
  - `kWorldChangeSizeWithMission = sizeof(WorldChangeData)` gates the mission tail (`mission[40]`). The client MUST read each tail only when its gate is satisfied (memcpy into a zero-initialised struct and NUL-terminate the string), and the callback is fired **after** the lock is released (accessors are not re-entrant on a non-recursive mutex). `send_world_change` truncates overlong mission names with `OZ_WARN`. The mission name is used only for co-op `mission.start`/`mission.complete` beats and is **not** bound into `GameManager` (a multiplayer session must not overwrite `Campaign.sav`). `test_world_change_roundtrip` and `test_world_change_without_spawn_tail` pin the sizes and boundaries.
  - **The spawn in that tail is PER PLAYER.** `send_world_change` calls `GameState::choose_spawn(world_index, player.id, ...)`, which avoids pads a living player is standing on and falls back to the farthest-from-nearest when every pad is claimed (`Source/Pawn/SpawnSelect.hpp`). `send_player_state(teleport)` sends the position the server actually chose (`sp.position`), never `ws->spawn_*`: the cached first pad would teleport every respawn onto pad #1 and undo the selection. `WorldState::spawns` holds every `playerstart`; `spawn_x/y/z` is only `spawns[0]`, for the callers that want "where does this world start" (HTTP `/map`). Pinned by `tests/SpawnSelect.test.cpp` (8 pads / 8 joins, all distinct) and `test_eight_players_get_eight_spawns`.
- **A protocol with no caller is not a fix.** `request_world()` and `set_on_world_changed` shipped alongside the handler, and the two places that actually change the client's world still did not use them, so the client and server still disagreed after a portal. The client-side world changes are: the **portal** path (`Core.hpp`, `UpdateEntitiesSim`) and the scene handshake's `active_world` (`Main.cpp`). The portal path must call `NetworkRequestWorld(NetworkWorldIndexByName(target))`; the handshake path must **not**, because the server is the one telling us to switch. `NetworkWorldIndexByName` returns **-1** on a miss — never 0, which is a real world — so an offline single-player portal to an unloaded world still works.
- **The portal path needs the hook because Core.hpp cannot see `OmegaClient`.** Core.hpp is textually included before Main.cpp's statics exist, which is exactly why `NetworkSession.hpp` declares `extern` globals rather than exposing the client. `NetworkRequestWorld` / `NetworkWorldIndexByName` follow that same pattern: declared in the header, defined in `Main.cpp` next to `g_client`.
- **`set_on_world_changed` must write `g_network_world_index`, not just record a field.** The pickup filter (`ApplyPickupNetState`), the `m_pending_collects` path and `WeaponBehaviour`'s NPC-damage reports all read `g_network_world_index`, so if the callback only updates client-internal state the drawn world and the stamped index stay wrong. It also triggers `request_pickup_resync()`, because a world change means the current snapshot is for the wrong world.
- **The server's world is a THIRD index, distinct from the client's local one.** `OmegaClient::server_world_index()` is what the server last *told* us (`m_serverWorldIndex`, `-1` = not yet known); `g_network_world_index` is the client's own view of what it renders. They can disagree — a client that switches worlds locally without asking the server has collects the server will reject. `on_disconnected` resets both, because a stale `0` is indistinguishable from a real world 0.
- **`WeaponBehaviour` no longer reports NPC damage at all — the server is authoritative for both weapon kinds.** It used to run a second client-side NPC raycast and call `send_npc_damage` (`NPC_DAMAGE`) on top of the real path, so every trigger dealt damage TWICE: melee already goes through `FireSelectedWeapon` → `ResolveMeleeTarget` → `ReportMeleeHit` → `MELEE_HIT` (server re-validates world, reach cap, stamina, damage cap), and ranged already spawns a server projectile from `PLAYER_ACTION` that `tick_projectiles` damages. The duplicate `NPC_DAMAGE` leg validated only distance and rate — no world check, no damage cap. Both loops are gone; `WeaponBehaviour::FireWeapon` now only sends `send_weapon_fire` for ranged (melee sends nothing, `MELEE_HIT` already went out). `NPC_DAMAGE` remains client-reachable, so it is **hardened server-side on its own**: it now rejects `world_index != attacker->world_index` (as `MELEE_HIT` does) and clamps damage to `net::NPC_MAX_DAMAGE` with range `net::NPC_MAX_RANGE` (`Server.cpp` NPC_DAMAGE case).
- **The server IGNORES client-originated `NPC_STATE_UPDATE`.** It used to apply the client's values to `GameState` and re-broadcast them verbatim, with no ownership/range/world/rate check — unlike both neighbouring handlers. Any client could set `health = 0, active = false` on any `npc_index` in any world. No legitimate client sends it (the shipped client only *receives* it, and its NPCs are `networkControlled`), so the handler was attack surface with no caller; it is gone, and the now-dead `GameState::update_npc_state` with it. A legitimate client→server NPC report belongs on a NEW message type with real validation.

