#include "OzOzoneLoader.hpp"
#include "rlgl.h"
#include "OzoneFrustum.hpp"
#include "../GameplayFlags.hpp"
#include "../Renderer/OzAssetMapper.hpp"
#include "../Renderer/SurfaceMaterial.hpp"
#include "../Renderer/CullState.hpp"
#include "../Pawn/OzPawnSystem.hpp"
#include "../Script/LightningEntityRegistry.hpp"
#include "../Events/TriggerSystem.hpp"
#include "../Boxed/BoxedTypeRegistry.hpp"
#include "OzoneParser.hpp"
#include "../Log.hpp"
#include "../Package/PackageAssetLoader.hpp"
#include "../Material/MaterialRegistry.hpp"
#include "../Physics/OzBsp.hpp"
#include "../Physics/AutoConvex.hpp"
#include "../Diagnostics/FrameProfiler.hpp"
#include "../Diagnostics/PerfToggles.hpp"
#include "../Renderer/Mesh/MeshCache.hpp"
#include "../Renderer/LitLightning.hpp"
#include "LightmapBaker.hpp"
#include "raymath.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cctype>
#include <cmath>
#include <chrono>
#include <string>
#include <unordered_map>

// Defined with the other per-face surface helpers further down, but needed by
// DrawSurface() which comes first.
static void BuildFaceMeshes(OzoneRenderable& r);

// Cache the world-space AABB used by the frustum cull and the backdrop pass.
//
// `hasBounds` was declared on OzoneRenderable and NEVER assigned, so both
// `if (r.hasBounds && ...)` gates in DrawWorldGeometry/Draw were dead: every
// brush in every world was submitted to the draw loop on every frame, in the
// client AND once per editor pane. That is why frustum culling appeared to do
// nothing on large maps.
//
// Rotation-aware for the same reason collision is (RotatedAabbY): an unrotated
// box for a rotated beam is not conservative, so a cull would pop its ends off
// screen. The small pad keeps a brush exactly on a frustum plane from flickering.
static void UpdateRenderableBounds(OzoneRenderable& r) {
    r.hasBounds = false;
    if (!r.loaded || r.model.meshCount <= 0 || !r.model.meshes) return;
    const BoundingBox mb = GetMeshBoundingBox(r.model.meshes[0]);
    const AabbBox local{mb.min.x, mb.min.y, mb.min.z, mb.max.x, mb.max.y, mb.max.z};
    const AabbBox world = RotatedAabbY(local, r.rotation,
                                       r.position.x, r.position.y, r.position.z,
                                       r.scale);
    // Deliberately generous. A 0.05-unit pad made objects pop the instant
    // their AABB touched a frustum plane; a margin of 1 unit plus 2% of the
    // brush's largest extent keeps edge geometry alive for a few frames of
    // movement without re-introducing the "draw the whole world" cost.
    const float ex = world.maxX - world.minX;
    const float ey = world.maxY - world.minY;
    const float ez = world.maxZ - world.minZ;
    const float pad = 1.0f + 0.02f * fmaxf(ex, fmaxf(ey, ez));
    r.bounds.min = {world.minX - pad, world.minY - pad, world.minZ - pad};
    r.bounds.max = {world.maxX + pad, world.maxY + pad, world.maxZ + pad};
    r.hasBounds = true;
}
#include <algorithm>
#include <fstream>
#include <unordered_map>
#include <filesystem>
namespace fs = std::filesystem;

// StripQuotes is defined in OzoneParser.cpp (linked into both client and
// server) and declared in OzoneParser.hpp. It used to be static here, which
// meant GameState.cpp could not link against it.

// True for primitives that carry entity/level metadata rather than brush
// geometry â€” they are handled by ParseOzoneEntities, not the mesh builder.
//
// SKYBOX is a GEOMETRY primitive, so it is deliberately NOT in this list. It is
// filtered out of the collision pass instead, because a skybox is a hollow room:
// treating it as a solid would put an invisible wall around the player.
static bool IsEntityPrimitive(OzonePrimitiveType t) {
    switch (t) {
        case OzonePrimitiveType::ENTITY_PLAYERSTART:
        case OzonePrimitiveType::ENTITY_PICKUP:
        case OzonePrimitiveType::ENTITY_ZONE:
        case OzonePrimitiveType::ENTITY_NPC:
        case OzonePrimitiveType::ENTITY_LIGHT:
        case OzonePrimitiveType::ENTITY_PORTAL:
        case OzonePrimitiveType::ENTITY_LEVELINFO:
        case OzonePrimitiveType::ENTITY_PARTICLES:
        case OzonePrimitiveType::ENTITY_EMITTER:
        case OzonePrimitiveType::ENTITY_MESH_STATIC:
        case OzonePrimitiveType::ENTITY_MESH_SKELETAL:
        case OzonePrimitiveType::ENTITY_PARTICLE_EMITTER:
        case OzonePrimitiveType::ENTITY_PATH_NODE:
        case OzonePrimitiveType::ENTITY_WIND_ZONE:
            return true;
        default:
            return false;
    }
}

// Fill a light's unauthored fields from its `.ozls` def (EntityType::LIGHT),
// resolved by the light's `name=` kwarg - the same lookup zones use for their
// skyzone defs, so a world-scoped `torch.ozls` next to the world works without
// a new OZONE kwarg.
//
// DEFAULTS ONLY. A value the OZONE line authored always wins, which means
// intensity / radius / color / position / target can never be moved by editing
// the def: those are positional on every light line, and a def that could
// override them would silently retune every already saved level.
// Resolve a light's def by name, falling back from a dotted placement name to
// its base: `Light.Point` -> `Light`. The editor's GameEngine.Light leaves name
// placed lights `Light.Point` / `Light.Spot` / `Light.Directional`, and those are
// what the saved worlds carry (TestMap, BuildTestJungle) - but only `Light.ozls`
// ships, so every such light silently skipped the defaults layer. A specific
// `Light.Spot.ozls` still wins when one exists.
static const EntityDef* FindLightDef(const std::string& name) {
    auto& reg = LightningEntityRegistry::Instance();
    std::string key = name;
    while (!key.empty()) {
        const EntityDef* def = reg.Find(key);
        if (def && def->type == EntityType::LIGHT) return def;
        const size_t dot = key.rfind('.');
        if (dot == std::string::npos) break;
        key.resize(dot);
    }
    return nullptr;
}

static void ApplyLightDefDefaults(LightNode& node, const OzonePrimitive& prim) {
    if (node.name.empty()) return;
    const EntityDef* def = FindLightDef(node.name);
    if (!def) return;

    const auto& S = def->stats;
    auto stat = [&](const char* key, float& dst, bool authored) {
        if (authored) return;
        auto it = S.floats.find(key);
        if (it != S.floats.end()) dst = it->second;
    };

    // effect / flare / corona apply only when the line omitted them, which the
    // parser records as -1 (see OzonePrimitive). They are authored as floats in
    // the def and clamped into the enum's range rather than reinterpret_cast -
    // a def is data, and a bad value in it must not reach memory as bits.
    if (prim.lightEffect < 0) {
        auto it = S.floats.find("effect");
        if (it != S.floats.end()) {
            const int e = (int)it->second;
            if (e >= (int)LitLightEffect::NONE && e <= (int)LitLightEffect::LAMP)
                node.effect = (LitLightEffect)e;
        }
    }
    if (prim.lightFlare < 0) {
        auto it = S.floats.find("flare");
        if (it != S.floats.end()) node.flare = (it->second != 0.0f);
    }
    if (prim.lightCorona < 0) {
        auto it = S.floats.find("corona");
        if (it != S.floats.end()) node.corona = (it->second != 0.0f);
    }

    // Always def-owned: the light line cannot express these at all.
    stat("period", node.period, false);
    if (auto it = S.floats.find("cast_shadow"); it != S.floats.end())
        node.castShadow = (it->second != 0.0f);
    if (auto it = S.floats.find("is_static"); it != S.floats.end())
        node.isStatic = (it->second != 0.0f);
    stat("inner_cone", node.innerCone, false);
    stat("outer_cone", node.outerCone, false);
}

// Apply the same defaults layer to a light built in CODE rather than parsed from
// an OZONE line (the editor's GameEngine.Light placement). A code-built node
// authored nothing, so it behaves as if every optional field on the line was
// omitted: effect / flare / corona and the def-owned period / cast_shadow /
// is_static / inner_cone / outer_cone all come from the def.
//
// Without this the editor hardcoded WHITE / 1.0 / radius 20 / cone 0.95,0.80 in
// the spawn handler, so editing Light.Point.ozls changed loaded worlds but not
// newly placed lights - two different sources of truth for the same thing.
void ApplyLightDefDefaultsToNode(LightNode& node) {
    OzonePrimitive prim;
    prim.type = OzonePrimitiveType::ENTITY_LIGHT;
    prim.name = node.name;
    prim.lightEffect = -1;
    prim.lightFlare = -1;
    prim.lightCorona = -1;
    ApplyLightDefDefaults(node, prim);
}

static bool ParseOzoneEntity(const OzonePrimitive& prim,
                             OzoneZoneCounters& zoneCounters,
                             const std::string& worldDir,
                             OzoneEntitySet& out) {
    auto& settings = out.settings;
    switch (prim.type) {
        case OzonePrimitiveType::ENTITY_PLAYERSTART:
            if (prim.args.size() >= 3) {
                out.playerStarts.push_back(
                    {0, {prim.args[0], prim.args[2], prim.args[1]},
                     prim.args.size() >= 4 ? prim.args[3] : 0.0f});
            }
            return true;
        case OzonePrimitiveType::ENTITY_PICKUP:
            if (prim.args.size() >= 3) {
                PickupNode node;
                node.position = {prim.args[0], prim.args[2], prim.args[1]};
                node.typeName = prim.entityType;
                if (prim.args.size() >= 4) node.respawnTime = prim.args[3];
                // Server id = file-order index among ENTITY_PICKUP primitives.
                // Must stay in lockstep with seed_world_entities' nextPickupId++;
                // see the PickupNode::netId comment for why.
                node.netId = (int)out.pickups.size();
                out.pickups.push_back(node);
            }
            return true;
        case OzonePrimitiveType::ENTITY_ZONE:
            if (prim.args.size() >= 6) {
                ZoneVolumeNode node;
                node.bounds.min = {
                    std::min(prim.args[0], prim.args[3]),
                    std::min(prim.args[2], prim.args[5]),
                    std::min(prim.args[1], prim.args[4])
                };
                node.bounds.max = {
                    std::max(prim.args[0], prim.args[3]),
                    std::max(prim.args[2], prim.args[5]),
                    std::max(prim.args[1], prim.args[4])
                };
                node.zoneType = ZoneTypeFromString(prim.entitySubType);
                if (prim.args.size() >= 7) node.intensity = prim.args[6];
                // Generate unique zone name for .ozls script hook matching.
                // An explicit name= kwarg overrides the auto-generated one so
                // scripted zones survive zone reordering in the editor.
                auto& counter = zoneCounters[prim.entitySubType];
                node.name = prim.name.empty()
                    ? ("zone_" + prim.entitySubType + "_" + std::to_string(counter++))
                    : prim.name;
                // Extended env override args (optional, after intensity):
                // fogR fogG fogB fogDensity fogStart fogEnd ambR ambG ambB ambIntensity reverbMix reverbDecay
                if (prim.args.size() >= 17) {
                    node.envOverrides.applyFog = true;
                    node.envOverrides.fogR = (int)prim.args[7];
                    node.envOverrides.fogG = (int)prim.args[8];
                    node.envOverrides.fogB = (int)prim.args[9];
                    node.envOverrides.fogDensity = prim.args[10];
                    node.envOverrides.fogStart = prim.args[11];
                    node.envOverrides.fogEnd = prim.args[12];
                    node.envOverrides.applyAmbient = true;
                    node.envOverrides.ambR = (int)prim.args[13];
                    node.envOverrides.ambG = (int)prim.args[14];
                    node.envOverrides.ambB = (int)prim.args[15];
                    node.envOverrides.ambIntensity = prim.args[16];
                    // Reverb args: 18 args => reverbMix only (decay keeps its
                    // default); 19 args => mix + decay (off-by-one fixed).
                    if (prim.args.size() >= 18)
                        node.envOverrides.reverbMix = prim.args[17];
                    if (prim.args.size() >= 19)
                        node.envOverrides.reverbDecay = prim.args[18];
                }
                // An explicit `applyFog=` / `applyAmbient=` wins over the
                // positional block's "both were authored, so both are on"
                // inference. Without this a zone edited to ambient-only came
                // back with fog at the panel default density (1.0) on entry.
                if (prim.zoneApplyFog >= 0)
                    node.envOverrides.applyFog = (prim.zoneApplyFog != 0);
                if (prim.zoneApplyAmbient >= 0)
                    node.envOverrides.applyAmbient = (prim.zoneApplyAmbient != 0);
                // Per-zone physics overrides (named kwargs; absent = defaults)
                node.physics = prim.physics;
                // Gameplay-sound profile. Until this was copied the profile was
                // declared, consumed by SoundManager, and never filled: no map
                // could author zone ambience at all.
                node.soundProfile.ambience_loop  = prim.zoneAmbience;
                node.soundProfile.music_on_enter = prim.zoneMusic;
                node.soundProfile.sfx_on_enter   = prim.zoneSfx;
                node.soundProfile.volume_mult    = prim.zoneVolume;
                out.zones.push_back(node);

                // For sky zones, also build a SkyZoneNode
                if (node.zoneType == ZoneType::ZONE_SKY) {
                    SkyZoneNode skyNode;
                    skyNode.bounds = node.bounds;
                    skyNode.position = {
                        (node.bounds.min.x + node.bounds.max.x) * 0.5f,
                        (node.bounds.min.y + node.bounds.max.y) * 0.5f,
                        (node.bounds.min.z + node.bounds.max.z) * 0.5f
                    };
                    skyNode.name = node.name;
                    skyNode.intensity = node.intensity;
                    // Look up .ozls SKYZONE entity by name for initial config.
                    // The global registry holds defs from ALL worlds, and zone
                    // names are generated per world (e.g. "zone_sky_0") â€” so a
                    // name hit may belong to another world. Disambiguate by
                    // matching the def's skybox path against this world dir.
                    const EntityDef* edef = LightningEntityRegistry::Instance().Find(node.name);
                    if (edef && edef->type == EntityType::SKYZONE) {
                        if (!worldDir.empty() && edef->skybox.find(worldDir) == std::string::npos)
                            edef = nullptr; // name collided with another world's def
                    } else {
                        edef = nullptr;
                    }
                    if (!edef) {
                        std::vector<const EntityDef*> skyDefs;
                        LightningEntityRegistry::Instance().FindByType(EntityType::SKYZONE, skyDefs);
                        for (auto* d : skyDefs) {
                            if (!worldDir.empty() &&
                                d->skybox.find(worldDir) != std::string::npos) {
                                edef = d;
                                break;
                            }
                        }
                    }
                    if (edef && edef->type == EntityType::SKYZONE) {
                        skyNode.def = edef;
                        skyNode.skyboxPath = edef->skybox;
                        OZ_INFO("OZONE sky zone '%s': resolved def '%s' skybox='%s'",
                                node.name.c_str(), edef->name.c_str(), edef->skybox.c_str());
                        // Look up fov from stats if available
                        auto fit = edef->stats.floats.find("fov");
                        if (fit != edef->stats.floats.end())
                            skyNode.fov = fit->second;
                        auto sit = edef->stats.vec3s.find("scroll_speed");
                        if (sit != edef->stats.vec3s.end()) {
                            skyNode.scrollSpeed = {sit->second[0], sit->second[1], sit->second[2]};
                        }
                    } else if (!worldDir.empty()) {
                        // Registry lookup failed (name collided with another world's
                        // def). Read the skybox path straight from this world's own
                        // .ozls files so the correct texture still applies.
                        namespace fs = std::filesystem;
                        std::error_code ec;
                        for (auto& entry : fs::directory_iterator(worldDir, ec)) {
                            if (ec || !entry.is_regular_file()) continue;
                            std::string ext = entry.path().extension().string();
                            std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
                            if (ext != ".ozls") continue;
                            std::ifstream in(entry.path());
                            if (!in.is_open()) continue;
                            std::string line;
                            while (std::getline(in, line)) {
                                size_t sky = line.find("skybox");
                                if (sky == std::string::npos) continue;
                                size_t q1 = line.find('"', sky);
                                size_t q2 = (q1 == std::string::npos)
                                    ? std::string::npos : line.find('"', q1 + 1);
                                if (q2 == std::string::npos) continue;
                                skyNode.skyboxPath = line.substr(q1 + 1, q2 - q1 - 1);
                                OZ_INFO("OZONE sky zone '%s': skybox from world file '%s'",
                                        node.name.c_str(), skyNode.skyboxPath.c_str());
                                break;
                            }
                            if (!skyNode.skyboxPath.empty()) break;
                        }
                    }
                    out.skyZones.push_back(skyNode);
                }
            }
            return true;
        case OzonePrimitiveType::ENTITY_NPC:
            // NPC spawning goes through PawnDef resolution, which only exists in
            // the entity system, so it is recorded as a pending spawn request.
            if (prim.args.size() >= 3) {
                PawnSpawnRequest req;
                req.position = {prim.args[0], prim.args[2], prim.args[1]};
                req.defName = prim.entityType;
                out.pawnSpawns.push_back(req);
            }
            return true;
        case OzonePrimitiveType::ENTITY_MESH_STATIC:
        case OzonePrimitiveType::ENTITY_MESH_SKELETAL: {
            // Mesh.Static|Skeletal <meshPath> x y z yaw [scale=N] [tex=path] [anim=Clip] [speed=N]
            // `yaw` may be omitted when the line carries only `scale=`: a missing
            // yaw is 0, not "the scale, misread as an angle". The scale has its
            // own field (prim.meshScale) so it can never shift the positionals.
            if (prim.args.size() >= 3) {
                MeshObjectNode node;
                node.meshPath = StripQuotes(prim.meshPath);
                node.texturePath = StripQuotes(prim.texPath);
                node.position = {prim.args[0], prim.args[2], prim.args[1]}; // Z-up -> Y-up
                node.yaw = (prim.args.size() >= 4) ? prim.args[3] : 0.0f;
                // A 5th positional number is the legacy spelling and still wins.
                node.scale = (prim.args.size() >= 5) ? prim.args[4] : prim.meshScale;
                node.skeletal = (prim.type == OzonePrimitiveType::ENTITY_MESH_SKELETAL);
                node.windAffected = prim.meshWind;
                node.maxDrawDistance = prim.meshMaxDist;
                node.lodPath = StripQuotes(prim.meshLod);
                node.lodDistance = prim.meshLodDist;
                node.animClip = StripQuotes(prim.animClip);
                node.animFile = StripQuotes(prim.animFile);
                node.animSpeed = prim.animSpeed;
                node.materialName = StripQuotes(prim.materialName);
                node.baseDir = worldDir.empty() ? std::string() : (worldDir + "/");
                out.meshObjects.push_back(node);
            }
            return true;
        }
        case OzonePrimitiveType::ENTITY_WIND_ZONE: {
            // WindZone minX minY minZ maxX maxY maxZ dirX dirY dirZ strength [freq]
            if (prim.args.size() >= 10) {
                auto arg = [&](int i, float def) -> float {
                    return (i >= 0 && i < (int)prim.args.size()) ? prim.args[i] : def;
                };
                WindZoneNode z;
                z.bounds.min = {std::min(prim.args[0], prim.args[3]),
                                std::min(prim.args[2], prim.args[5]),
                                std::min(prim.args[1], prim.args[4])};
                z.bounds.max = {std::max(prim.args[0], prim.args[3]),
                                std::max(prim.args[2], prim.args[5]),
                                std::max(prim.args[1], prim.args[4])};
                z.direction = {arg(6, 1.0f), arg(8, 0.0f), arg(7, 0.0f)}; // Z-up -> Y-up
                z.strength = arg(9, 1.0f);
                z.frequency = arg(10, 1.0f);
                out.windZones.push_back(z);
            }
            return true;
        }
        case OzonePrimitiveType::ENTITY_DOOR: {
            // door <meshPath> x y z yaw [key=] [anim=] [locked=]
            //
            // Four numbers, not five: the gate used to require >= 5, so the
            // natural line never loaded at all. It is still parse-only (nothing
            // draws, collides with or opens a door), so say so once rather than
            // letting the author believe it worked. No shipped world uses `door`.
            if (prim.args.size() >= 4) {
                static bool s_warnedDoor = false;
                if (!s_warnedDoor) {
                    s_warnedDoor = true;
                    OZ_WARN("OZONE: `door` entities have no runtime behaviour yet "
                            "(nothing draws or opens them); the line is parsed and kept");
                }
                DoorNode d;
                d.meshPath = StripQuotes(prim.meshPath);
                d.position = {prim.args[0], prim.args[2], prim.args[1]}; // Z-up -> Y-up
                d.yaw = prim.args[3];
                d.keyName = prim.doorKey;
                d.animClip = StripQuotes(prim.doorAnim);
                d.locked = prim.doorLocked;
                out.doors.push_back(d);
            }
            return true;
        }
        case OzonePrimitiveType::ENTITY_TRIGGER: {
            // trigger <def> minX minY minZ maxX maxY maxZ [once] [team=N]
            // args[0..5] = bounds, args[6] = once, args[7] = team (see OzoneParser).
            if (prim.args.size() >= 6) {
                TriggerNode t;
                t.defName = StripQuotes(prim.entityType);
                t.bounds.min = {std::min(prim.args[0], prim.args[3]),
                                std::min(prim.args[2], prim.args[5]),
                                std::min(prim.args[1], prim.args[4])};
                t.bounds.max = {std::max(prim.args[0], prim.args[3]),
                                std::max(prim.args[2], prim.args[5]),
                                std::max(prim.args[1], prim.args[4])};
                if (prim.args.size() >= 7) t.once = prim.args[6] != 0.0f;
                if (prim.args.size() >= 8) t.team = (int)prim.args[7];
                out.triggers.push_back(t);
            }
            return true;
        }
        case OzonePrimitiveType::ENTITY_PATH_NODE: {
            // PathNode <name> x y z [radius=R] [next=a,b,c] [loop]
            if (prim.args.size() >= 3) {
                PathNode node;
                node.name = prim.entityType.empty()
                    ? ("path_" + std::to_string((int)prim.args[0]) + "_" +
                       std::to_string((int)prim.args[2]))
                    : prim.entityType;
                node.position = {prim.args[0], prim.args[2], prim.args[1]}; // Z-up -> Y-up
                if (prim.args.size() >= 4) node.radius = prim.args[3];
                node.loop = prim.pathLoop;
                std::string names = StripQuotes(prim.entitySubType);
                size_t start = 0;
                while (start <= names.size()) {
                    size_t comma = names.find(',', start);
                    std::string part = names.substr(
                        start, comma == std::string::npos ? std::string::npos : comma - start);
                    if (!part.empty()) node.next.push_back(part);
                    if (comma == std::string::npos) break;
                    start = comma + 1;
                }
                out.pathNodes.push_back(node);
            }
            return true;
        }
        case OzonePrimitiveType::ENTITY_PARTICLE_EMITTER: {
            // ParticleEmitter <type> x y z [rate life speed spread sizeStart sizeEnd
            //   r g b rEnd gEnd bEnd gravity radius dirX dirY dirZ yaw] [tex=path]
            //
            // `spread` is a HALF-ANGLE IN DEGREES (arg 6). It used to be a raw
            // unit-vector offset, so the `spread 10..20` every shipped fire
            // emitter authors was read as 10-20 world units of jitter per axis
            // and produced an isotropic spray rather than a cone. See
            // oz::particles::ConeDirection.
            if (prim.args.size() < 3) {
                // A short line used to vanish here with no diagnostic - the same
                // failure portal/trigger had: it parses, never reaches a runtime
                // container, and the next editor save deletes it.
                OZ_WARN("OZONE line %d: ParticleEmitter needs at least x y z - line dropped",
                        prim.line);
                return true;
            }
            {
                // A named kwarg (particleOverrides) wins over the positional
                // slot it names, so `gravity=-0.8` retunes one value without
                // restating the twenty-two around it. Overrides are applied
                // LAST, after every positional default is resolved, so a
                // kwarg never loses to a positional value.
                auto arg = [&](int i, float def) -> float {
                    for (const auto& ov : prim.particleOverrides)
                        if (ov.first == i) return ov.second;
                    return (i >= 0 && i < (int)prim.args.size()) ? prim.args[i] : def;
                };
                // Colours are components, so they must CLAMP rather than wrap.
                // A straight cast turned an out-of-range authored value (300)
                // into a different colour (44) with no warning at all.
                auto byte = [](float v) -> unsigned char {
                    return (unsigned char)std::clamp(v, 0.0f, 255.0f);
                };
                ParticleEmitterNode node;
                node.type = prim.entityType.empty() ? "fire" : prim.entityType;
                node.position = {prim.args[0], prim.args[2], prim.args[1]}; // Z-up -> Y-up
                node.rate = arg(3, 20.0f);
                node.lifetime = arg(4, 1.0f);
                node.speed = arg(5, 2.0f);
                node.spread = arg(6, 12.0f);
                node.sizeStart = arg(7, 0.4f);
                node.sizeEnd = arg(8, 0.0f);
                node.colorStart = (Color){byte(arg(9, 255)), byte(arg(10, 180)),
                                          byte(arg(11, 80)), 255};
                node.colorEnd = (Color){byte(arg(12, 60)), byte(arg(13, 20)),
                                        byte(arg(14, 10)), 0};
                node.gravity = arg(15, 0.0f);
                node.radius = arg(16, 0.0f);
                float dx = arg(17, 0.0f), dy = arg(18, 1.0f), dz = arg(19, 0.0f);
                node.direction = {dx, dz, dy}; // Z-up -> Y-up
                node.yaw = arg(20, 0.0f);
                const bool glowKind = node.type == "fly" || node.type == "wisp";
                node.glow = arg(21, glowKind ? 1.0f : 0.0f) > 0.5f;
                node.texturePath = StripQuotes(prim.texPath);
                out.particleEmitters.push_back(node);
            }
            return true;
        }
        case OzonePrimitiveType::ENTITY_EMITTER:
            // emitter sound|music x y z  (Z-up conversion like the other entities)
            if (prim.args.size() >= 3) {
                EmitterNode node;
                node.type = (prim.entityType == "music") ? EmitterType::MUSIC : EmitterType::SOUND;
                node.position = {prim.args[0], prim.args[2], prim.args[1]};
                out.emitters.push_back(node);
            }
            return true;

        case OzonePrimitiveType::ENTITY_LIGHT: {
            LightNode node;
            node.active = true;
            std::string subtype = prim.entityType;
            auto arg = [&](int i) -> float {
                return (i >= 0 && i < (int)prim.args.size()) ? prim.args[i] : 0.0f;
            };
            if (subtype == "point" && prim.args.size() >= 7) {
                // light point x y z r g b intensity radius [effect] [flare] [corona]
                node.type = LitLightType::POINT;
                node.position = {arg(0), arg(2), arg(1)}; // Z-up conversion
                node.color = (Color){(unsigned char)arg(3), (unsigned char)arg(4), (unsigned char)arg(5), 255};
                node.intensity = arg(6);
                node.radius = arg(7);
                if (prim.args.size() >= 9) node.effect = (LitLightEffect)(int)arg(8);
                if (prim.args.size() >= 10) node.flare = arg(9) != 0.0f;
                if (prim.args.size() >= 11) node.corona = arg(10) != 0.0f;
            } else if (subtype == "spot" && prim.args.size() >= 12) {
                // light spot x y z tx ty tz r g b intensity radius innerCone
                //          outerCone [effect] [flare] [corona]
                node.type = LitLightType::SPOT;
                node.position = {arg(0), arg(2), arg(1)};
                node.target = {arg(3), arg(5), arg(4)};
                node.color = (Color){(unsigned char)arg(6), (unsigned char)arg(7), (unsigned char)arg(8), 255};
                node.intensity = arg(9);
                node.radius = arg(10);
                node.innerCone = arg(11);
                node.outerCone = arg(12);
                if (prim.args.size() >= 14) node.effect = (LitLightEffect)(int)arg(13);
                if (prim.args.size() >= 15) node.flare = arg(14) != 0.0f;
                if (prim.args.size() >= 16) node.corona = arg(15) != 0.0f;
            } else if (subtype == "directional" && prim.args.size() >= 6) {
                // light directional x y z r g b intensity [flare] [corona]
                node.type = LitLightType::DIRECTIONAL;
                node.target = {arg(0), arg(2), arg(1)};
                // A directional light has no emitter position, only an aim
                // point. The lighting shader resolves its direction as
                //     lightDir = normalize(position - target)
                // so leaving position at the origin made lightDir point from the
                // authored point DOWN to the world: for an overhead sun
                // (`... 100` in OZONE z) every up-facing surface got NdotL = 0 and
                // the ground was lit by ambient alone. That is why outdoor
                // levels needed absurd ambient values to be visible at all.
                //
                // Treat the authored point as the light SOURCE and aim at the
                // world origin, which is the intuitive reading of
                // `light directional <x> <y> <z>` and makes an overhead sun
                // light the ground.
                node.position = node.target;
                node.target = {0.0f, 0.0f, 0.0f};

                // A directional light's direction is `normalize(position - target)`
                // and the target is hardcoded to the world origin, so an authored
                // source at the ORIGIN makes the direction normalize(vec3(0)).
                //
                // In GLSL normalize() of a zero vector is undefined - in practice
                // NaN - and NaN propagates through NdotL, where max(NaN, 0.0) is
                // implementation-defined. The light then contributes nothing while
                // still occupying a slot in the 32-light budget, and
                // LitLightning_UpdateFrame's `anyActiveLight` scan counts it, so it
                // also SUPPRESSES the camera fill light: a level whose suns are all
                // degenerate renders with no light at all.
                //
                // `light directional 0 0 0 ...` appears three times in the shipped
                // worlds, so this is not hypothetical.
                //
                // Fall back to the same direction the light gizmo already uses for
                // the degenerate case (OzPawnSystem.cpp, `travel` fallback), so the
                // gizmo and the shader agree. Displace the SOURCE, keeping the aim
                // at the origin, so the resulting direction is straight down.
                if (Vector3Length(node.position) < 0.01f) {
                    node.position = {0.0f, -1.0f, 0.0f};
                    OZ_WARN("OZONE: directional light has no aim point "
                            "(source at the world origin); treated as a straight-down sun");
                }
                node.color = (Color){(unsigned char)arg(3), (unsigned char)arg(4), (unsigned char)arg(5), 255};
                node.intensity = arg(6);
                if (prim.args.size() >= 8) node.flare = arg(7) != 0.0f;
                if (prim.args.size() >= 9) node.corona = arg(8) != 0.0f;
            } else {
                OZ_WARN("OZONE: invalid light definition (subtype=%s args=%zu)", subtype.c_str(), prim.args.size());
                return true;
            }
            // Named kwargs win over the positional tail. They are what the
            // editor writes, because the positional form is ambiguous: with no
            // `effect` authored, a following flare float slid into the effect
            // slot and a TORCH-less flickering light came back as WATERY.
            if (prim.lightEffect >= 0) node.effect = (LitLightEffect)prim.lightEffect;
            if (prim.lightFlare  >= 0) node.flare  = prim.lightFlare != 0;
            if (prim.lightCorona >= 0) node.corona = prim.lightCorona != 0;
            if (!prim.name.empty())   node.name = prim.name;

            // `.ozls` defaults layer. `name=` resolves a def exactly the way a
            // zone's name= resolves its skyzone def, and the def fills only the
            // values the line did NOT author.
            //
            // intensity / radius / color / position / target stay line-owned on
            // purpose: the OZONE light line always writes them positionally, so a
            // def that could override them would silently retune every already
            // saved level the next time the def was touched - the exact hazard
            // the positional/kwarg split above was added to avoid.
            ApplyLightDefDefaults(node, prim);
            out.lights.push_back(node);
            return true;
        }
        case OzonePrimitiveType::ENTITY_PORTAL: {
            // portal targetWorld minX minY minZ maxX maxY maxZ [spawnX spawnY spawnZ] [bidir]
            // Coordinates are OZONE Z-up â€” convert to engine Y-up.
            if (prim.args.size() >= 6) {
                ZonePortal portal;
                portal.targetWorld = prim.entityType;
                portal.bounds.min = {
                    std::min(prim.args[0], prim.args[3]),
                    std::min(prim.args[2], prim.args[5]),
                    std::min(prim.args[1], prim.args[4])
                };
                portal.bounds.max = {
                    std::max(prim.args[0], prim.args[3]),
                    std::max(prim.args[2], prim.args[5]),
                    std::max(prim.args[1], prim.args[4])
                };
                if (prim.args.size() >= 9) {
                    portal.targetSpawn = {prim.args[6], prim.args[8], prim.args[7]}; // Z-up conversion
                } else {
                    portal.targetSpawn = {
                        (portal.bounds.min.x + portal.bounds.max.x) * 0.5f,
                        portal.bounds.min.y,
                        (portal.bounds.min.z + portal.bounds.max.z) * 0.5f
                    };
                }
                if (prim.args.size() >= 10) portal.bidirectional = prim.args[9] != 0.0f;
                portal.requiresWorld = prim.portalRequires;
                portal.mode = prim.portalMode == "sp" ? 1 : (prim.portalMode == "coop" ? 2 : 0);
                portal.label = prim.portalLabel;
                portal.useWorldStart = prim.portalSpawnStart;
                for (char& c : portal.label) if (c == '_') c = ' ';
                out.portals.push_back(portal);
            }
            return true;
        }
        case OzonePrimitiveType::ENTITY_LEVELINFO:
            // levelinfo gameType maxPlayers respawnTime timeLimitEnabled timeLimitMinutes
            //           scoreLimit friendlyFire skyboxPath [skyboxSidePath]
            ParseLevelInfo(settings, prim.args,
                            StripQuotes(prim.entityType),
                            StripQuotes(prim.entitySubType),
                            StripQuotes(prim.gametypeKey),
                            StripQuotes(prim.skyboxCapKey));
            return true;
        case OzonePrimitiveType::ENTITY_PARTICLES:
            // particles type density speed r g b windX windZ
            ParseLevelParticles(settings, prim.args);
            return true;
        default:
            return false;
    }
}

// ---------------------------------------------------------------------------
// Entity ingestion
// ---------------------------------------------------------------------------
void ParseOzoneEntities(const std::vector<OzonePrimitive>& primitives,
                        const std::string& worldDir,
                        OzoneZoneCounters& zoneCounters,
                        OzoneEntitySet& out) {
    for (const auto& prim : primitives)
        ParseOzoneEntity(prim, zoneCounters, worldDir, out);
}

// ---------------------------------------------------------------------------
// Boxed types — one inject hook per engine world-entity type. This TU is the
// only place that knows the concrete types, so it casts the opaque
// BoxedInjectContext back. InjectOzoneEntities iterates the registry, so a game
// type registers itself without editing this file.
// ---------------------------------------------------------------------------
namespace {

void InjectPlayerStarts(const oz::boxed::BoxedInjectContext& c) {
    for (const auto& n : c.entities->playerStarts) c.pawns->AddPlayerStart(n);
}
void InjectPickups(const oz::boxed::BoxedInjectContext& c) {
    for (const auto& n : c.entities->pickups) c.pawns->AddPickup(n);
}
void InjectZones(const oz::boxed::BoxedInjectContext& c) {
    for (const auto& n : c.entities->zones) c.zones->AddZone(n);
}
void InjectSkyZones(const oz::boxed::BoxedInjectContext& c) {
    for (const auto& n : c.entities->skyZones) c.pawns->AddSkyZone(n);
}
void InjectPortals(const oz::boxed::BoxedInjectContext& c) {
    for (const auto& n : c.entities->portals) c.zones->AddPortal(n);
}
void InjectLights(const oz::boxed::BoxedInjectContext& c) {
    for (const auto& n : c.entities->lights) c.pawns->AddLight(n);
}
void InjectMeshObjects(const oz::boxed::BoxedInjectContext& c) {
    for (const auto& n : c.entities->meshObjects) c.pawns->AddMeshObject(n);
}
void InjectPathNodes(const oz::boxed::BoxedInjectContext& c) {
    for (const auto& n : c.entities->pathNodes) c.pawns->AddPathNode(n);
}
void InjectWindZones(const oz::boxed::BoxedInjectContext& c) {
    for (const auto& n : c.entities->windZones) c.pawns->AddWindZone(n);
}
void InjectDoors(const oz::boxed::BoxedInjectContext& c) {
    for (const auto& n : c.entities->doors) c.pawns->AddDoor(n);
}
void InjectParticleEmitters(const oz::boxed::BoxedInjectContext& c) {
    for (const auto& n : c.entities->particleEmitters) c.pawns->AddParticleEmitter(n);
}
void InjectEmitters(const oz::boxed::BoxedInjectContext& c) {
    for (const auto& n : c.entities->emitters) c.pawns->AddEmitter(n);
}
void InjectTriggers(const oz::boxed::BoxedInjectContext& c) {
    for (const auto& t : c.entities->triggers) {
        oz::events::TriggerVolume v;
        v.defName = t.defName;
        v.minX = t.bounds.min.x; v.minY = t.bounds.min.y; v.minZ = t.bounds.min.z;
        v.maxX = t.bounds.max.x; v.maxY = t.bounds.max.y; v.maxZ = t.bounds.max.z;
        v.once = t.once;
        v.team = t.team;
        c.triggers->AddTrigger(v);
    }
}
void InjectPawnSpawns(const oz::boxed::BoxedInjectContext& c) {
    for (const auto& req : c.entities->pawnSpawns) c.pawns->Spawn(req.position, req.defName.c_str());
}

void RegisterEngineBoxedTypes() {
    using oz::boxed::BoxedTypeDesc;
    auto& r = oz::boxed::BoxedTypeRegistry::Instance();
    r.Register(BoxedTypeDesc{"playerstart",     "engine", &InjectPlayerStarts});
    r.Register(BoxedTypeDesc{"pickup",          "engine", &InjectPickups});
    r.Register(BoxedTypeDesc{"zone",            "engine", &InjectZones});
    r.Register(BoxedTypeDesc{"skyzone",         "engine", &InjectSkyZones});
    r.Register(BoxedTypeDesc{"portal",          "engine", &InjectPortals});
    r.Register(BoxedTypeDesc{"light",           "engine", &InjectLights});
    r.Register(BoxedTypeDesc{"Mesh.Static",     "engine", &InjectMeshObjects});
    r.Register(BoxedTypeDesc{"Mesh.Skeletal",   "engine", &InjectMeshObjects});
    r.Register(BoxedTypeDesc{"PathNode",        "engine", &InjectPathNodes});
    r.Register(BoxedTypeDesc{"WindZone",        "engine", &InjectWindZones});
    r.Register(BoxedTypeDesc{"door",            "engine", &InjectDoors});
    r.Register(BoxedTypeDesc{"ParticleEmitter", "engine", &InjectParticleEmitters});
    r.Register(BoxedTypeDesc{"emitter",         "engine", &InjectEmitters});
    r.Register(BoxedTypeDesc{"trigger",         "engine", &InjectTriggers});
    r.Register(BoxedTypeDesc{"npc",             "engine", &InjectPawnSpawns});
}

} // namespace

void InjectOzoneEntities(const OzoneEntitySet& entities, PawnSystem& pawns) {
    static bool s_registered = false;
    if (!s_registered) { RegisterEngineBoxedTypes(); s_registered = true; }

    oz::boxed::BoxedInjectContext ctx;
    ctx.entities = &entities;
    ctx.pawns    = &pawns;
    ctx.zones    = &ZoneManager::Instance();
    ctx.triggers = &oz::events::TriggerSystem::Instance();
    for (const auto& t : oz::boxed::BoxedTypeRegistry::Instance().All()) {
        if (t.inject) t.inject(ctx);
    }

    // Lights only make sense bound to a volume, and volumes live in ZoneManager.
    pawns.AssignLightZones();
    pawns.GetWorldInfo().settings = entities.settings;
}

// ---------------------------------------------------------------------------
// Singleton
// ---------------------------------------------------------------------------
OzoneLoader& OzoneLoader::Instance() {
    static OzoneLoader instance;
    return instance;
}

Shader OzoneLoader::s_litFogShader = {0};
Shader OzoneLoader::s_backupLitFogShader = {0};

void OzoneLoader::SetLitFogShader(Shader shader) {
    s_litFogShader = shader;
    for (auto& r : m_renderables) {
        if (r.loaded && r.model.meshCount > 0 && shader.id > 0)
            r.model.materials[0].shader = shader;
    }
    if (m_hmReady && m_hmModel.meshCount > 0 && shader.id > 0)
        m_hmModel.materials[0].shader = shader;
}

void OzoneLoader::SetLitFogShaderEnabled(bool enabled) {
    if (enabled) {
        s_litFogShader = s_backupLitFogShader;
        // Re-apply restored shader to all existing renderables
        Shader sh = s_litFogShader;
        for (auto& r : m_renderables) {
            if (r.loaded && r.model.meshCount > 0 && sh.id > 0)
                r.model.materials[0].shader = sh;
        }
        if (m_hmReady && m_hmModel.meshCount > 0 && sh.id > 0)
            m_hmModel.materials[0].shader = sh;
    } else {
        if (s_litFogShader.id > 0)
            s_backupLitFogShader = s_litFogShader;
        for (auto& r : m_renderables) {
            if (r.loaded && r.model.meshCount > 0)
                r.model.materials[0].shader = Shader{0};
        }
        if (m_hmReady && m_hmModel.meshCount > 0)
            m_hmModel.materials[0].shader = Shader{0};
        s_litFogShader = Shader{0};
    }
}

// ---------------------------------------------------------------------------
// World texture loading â€” loads ALL .png from oztex/tileset/ into vector
// Textures are indexed 1..N by their sorted filename order.
// ---------------------------------------------------------------------------
void OzoneLoader::LoadWorldTextures(const std::string& worldDir,
                                    const std::string& worldName) {
    UnloadTextures();
    std::string tilesetDir = worldDir + "oztex/tileset/";
    if (!fs::exists(tilesetDir)) {
        // No authored tree: a RELEASED install keeps the tileset inside the
        // world's own package (build-data.ps1 packs the whole world directory).
        // Without this the world still loaded but every texSlot brush fell back
        // to LIGHTGREY - a grey untextured level, which reads as "worlds are
        // empty".
        if (!worldName.empty()) LoadPackagedWorldTextures(worldName);
        return;
    }

    std::vector<std::string> texFiles;
    for (auto& entry : fs::directory_iterator(tilesetDir)) {
        if (!entry.is_regular_file()) continue;
        std::string ext = entry.path().extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
        if (ext == ".png")
            texFiles.push_back(entry.path().filename().string());
    }
    if (texFiles.empty()) return;

    std::sort(texFiles.begin(), texFiles.end());
    for (auto& f : texFiles) {
        Texture2D tex = LoadTexture((tilesetDir + f).c_str());
        if (tex.id) {
            m_tilesetTex.push_back(tex);
            m_tilesetPaths.push_back(tilesetDir + f);
            OZ_INFO("OzoneLoader: tex[%zu] = %s", m_tilesetTex.size(), f.c_str());
        }
    }
    OZ_INFO("OzoneLoader: loaded %zu textures from %s", m_tilesetTex.size(), tilesetDir.c_str());
}

// ---------------------------------------------------------------------------
// Packaged tileset. A world package carries the same PNGs twice:
//   System/Data/Zones/world_<name>.ozone        key "oztex/tileset/<file>.png"
//   System/Data/Textures/world_<name>_tex.oztex key "tileset/<file>.png"
// The world package is preferred: it is the pack that also holds the world
// text, so the two cannot come from different builds.
//
// ORDER IS THE CONTRACT. A brush's `texSlot` is a 1-based index into this
// vector and was authored against a SORTED FILENAME list, so this path sorts
// exactly like the directory scan above. Get it wrong and every brush in a
// packaged install draws a different texture than the level was authored with.
// ---------------------------------------------------------------------------
void OzoneLoader::LoadPackagedWorldTextures(const std::string& worldName) {
    struct Source { std::string pkg; std::string prefix; };
    const Source sources[] = {
        { "world_" + worldName + ".ozone",     "oztex/tileset/" },
        { "world_" + worldName + "_tex.oztex", "tileset/" },
    };
    auto& packages = PackageAssetLoader::Instance();

    for (const Source& src : sources) {
        std::vector<std::string> keys =
            packages.ListPackageEntries(src.pkg.c_str(), src.prefix.c_str());
        if (keys.empty()) continue;

        // Sort by BASENAME, exactly like the directory scan.
        std::sort(keys.begin(), keys.end(),
                  [](const std::string& a, const std::string& b) {
                      return a.substr(a.find_last_of('/') + 1) <
                             b.substr(b.find_last_of('/') + 1);
                  });

        for (const std::string& key : keys) {
            size_t sz = 0;
            const uint8_t* data = packages.ResolveInPackage(src.pkg.c_str(), key.c_str(), sz);
            if (!data || sz == 0) {
                OZ_WARN("OzoneLoader: packaged tileset entry '%s' missing from %s",
                        key.c_str(), src.pkg.c_str());
                continue;
            }
            // Same in-memory path LoadTextureWithFallback uses: a released
            // install has no file on disk to hand raylib.
            Image img = LoadImageFromMemory(".png", data, (int)sz);
            if (!img.data) {
                OZ_WARN("OzoneLoader: packaged tileset entry '%s' is not a readable PNG",
                        key.c_str());
                continue;
            }
            Texture2D tex = LoadTextureFromImage(img);
            UnloadImage(img);
            if (!tex.id) continue;
            m_tilesetTex.push_back(tex);
            // Diagnostics only: not a path on disk in a packaged install, and
            // the hot-reload watcher (editor) never loads from a package.
            m_tilesetPaths.push_back("GameData/Worlds/" + worldName + "/" + key);
            OZ_INFO("OzoneLoader: tex[%zu] = %s (packed %s)", m_tilesetTex.size(),
                    key.c_str(), src.pkg.c_str());
        }
        if (!m_tilesetTex.empty()) {
            OZ_INFO("OzoneLoader: loaded %zu textures from %s",
                    m_tilesetTex.size(), src.pkg.c_str());
            return;
        }
    }
    // Not a warning on its own: several worlds (Sektor_01) texture everything
    // with explicit `texPath=` and have no tileset at all. The precise check is
    // after parsing, in LoadFile - it only complains if a texSlot brush exists.
    OZ_INFO("OzoneLoader: no tileset for world '%s' (no oztex/ dir and no packaged copy)",
            worldName.c_str());
}

void OzoneLoader::UnloadTextures() {
    for (auto& tex : m_tilesetTex)
        if (tex.id) UnloadTexture(tex);
    m_tilesetTex.clear();
    m_tilesetPaths.clear();
}

// ---------------------------------------------------------------------------
// Re-apply texture on a model based on texSlot (1-based index into tileset)
// ---------------------------------------------------------------------------
void OzoneLoader::ApplyTexSlotToModel(Model& model, int slot) {
    if (model.meshCount == 0) return;
    Texture2D tex{0};
    Color fallback = LIGHTGRAY;
    if (slot >= 1 && slot <= (int)m_tilesetTex.size()) {
        tex = m_tilesetTex[slot - 1];
    }
    if (tex.id)
        model.materials[0].maps[MATERIAL_MAP_DIFFUSE].texture = tex;
    else
        model.materials[0].maps[MATERIAL_MAP_DIFFUSE].color = fallback;
    if (GetLitFogShader().id > 0)
        model.materials[0].shader = GetLitFogShader();
}

// ---------------------------------------------------------------------------
// Apply a texture to a model's diffuse map (or flat color fallback)
// ---------------------------------------------------------------------------
static void ApplyTex(Model& model, Texture2D tex, Color fallback) {
    if (tex.id)
        model.materials[0].maps[MATERIAL_MAP_DIFFUSE].texture = tex;
    else
        model.materials[0].maps[MATERIAL_MAP_DIFFUSE].color = fallback;
    if (OzoneLoader::GetLitFogShader().id > 0)
        model.materials[0].shader = OzoneLoader::GetLitFogShader();
}

// ---------------------------------------------------------------------------
// Build* Ã¢â‚¬â€ each applies the best texture for its role
// ---------------------------------------------------------------------------
Model OzoneLoader::BuildBox(float w, float h, float d) {
    Mesh mesh = GenMeshCube(w, h, d);
    // Walls (h >= 1.0) get 16x UV tiling so the 32x32 tileset texture
    // doesn't look stretched across large faces
    // Floors (h < 1.0) get 8x tiling so ground tiles repeat sensibly
    float tiling = (h >= 1.0f) ? 16.0f : 8.0f;
    if (mesh.texcoords) {
        for (int i = 0; i < mesh.vertexCount; i++) {
            mesh.texcoords[i*2 + 0] *= tiling;
            mesh.texcoords[i*2 + 1] *= tiling;
        }
        UpdateMeshBuffer(mesh, 1, mesh.texcoords,
                         mesh.vertexCount * 2 * (int)sizeof(float), 0);
    }
    Model model = LoadModelFromMesh(mesh);
    // Auto-select: slot 1 (floor) if thin, slot 2 (wall) if tall
    Texture2D tex = (m_tilesetTex.size() >= 1 && h < 1.0f) ? m_tilesetTex[0] :
                    (m_tilesetTex.size() >= 2) ? m_tilesetTex[1] : Texture2D{0};
    Color fallback = (h < 1.0f) ? LIGHTGRAY : (Color){180,180,200,255};
    ApplyTex(model, tex, fallback);
    return model;
}

// Tapered cylinder (a cone frustum). GenMeshCylinder is uniform, so the taper
// was collapsed to max(rTop, rBot) and every `cyl` was a straight tube.
//
// AXIS CONVENTION: the mesh spans y in [-h, 0], so the authored `cz` is the TOP
// of the cylinder, not its centre or its base. That is the convention the level
// comments were written against ("support column, spans z 0..4" for cz=4,h=4;
// "finial, spans z 1.5..3.5" for cz=3.5,h=2) and the one the endless_snow
// building+roof-slab pair requires (building cz=12 h=12 with its roof at
// cz=12.2 h=0.4 only lines up if the building occupies [0,12]). `box` is
// centre-based, so the two primitives differ - see the Wiki.
//
// Sides get normals from the frustum slope: the surface tangent in the
// (radial, y) plane is (1, dr/dy) with dr/dy = (rTop - rBot)/h, so the outward
// normal is normalize(radial * h, rBot - rTop). A straight cylinder reduces to
// the radial direction, which is what GenMeshCylinder used to give.
// Tapered cylinder (cone frustum). The geometry lives in
// oz::brushmesh::BuildCylinderMesh (Source/World/BrushMesh.hpp) because building
// the raylib Mesh needs a GL context but TRIANGLE WINDING does not - and both caps
// of this cylinder shipped inside-out, which is invisible under backface culling:
// the lid simply was not there and you could see into the tube. A headless test
// can pin winding; it cannot pin it from in here.
//
// AXIS: the mesh spans y in [-h, 0], so the authored `cz` is the TOP. See the
// convention note on the builder for the level-file evidence.
Model OzoneLoader::BuildCylinder(float rTop, float rBot, float h, int slices) {
    BrushMeshData data;
    oz::brushmesh::BuildCylinderMesh(data, rTop, rBot, h, slices);

    Mesh mesh = {0};
    mesh.vertexCount   = data.VertexCount();
    mesh.triangleCount = data.TriangleCount();
    mesh.vertices  = (float*)RL_MALLOC(data.vertices.size()  * sizeof(float));
    mesh.normals   = (float*)RL_MALLOC(data.normals.size()   * sizeof(float));
    mesh.texcoords = (float*)RL_MALLOC(data.texcoords.size() * sizeof(float));
    mesh.indices   = (unsigned short*)RL_MALLOC(data.indices.size() * sizeof(unsigned short));
    if (!mesh.vertices || !mesh.normals || !mesh.texcoords || !mesh.indices) {
        // Free whatever did allocate, then report rather than hand back a Mesh
        // with null arrays - UploadMesh would read them.
        if (mesh.vertices)  RL_FREE(mesh.vertices);
        if (mesh.normals)   RL_FREE(mesh.normals);
        if (mesh.texcoords) RL_FREE(mesh.texcoords);
        if (mesh.indices)   RL_FREE(mesh.indices);
        OZ_WARN("BuildCylinder: out of memory for %d vertices", data.VertexCount());
        return Model{0};
    }
    memcpy(mesh.vertices,  data.vertices.data(),  data.vertices.size()  * sizeof(float));
    memcpy(mesh.normals,   data.normals.data(),   data.normals.size()   * sizeof(float));
    memcpy(mesh.texcoords, data.texcoords.data(), data.texcoords.size() * sizeof(float));
    memcpy(mesh.indices,   data.indices.data(),   data.indices.size()   * sizeof(unsigned short));

    UploadMesh(&mesh, false);
    Model model = LoadModelFromMesh(mesh);
    Texture2D tex = (m_tilesetTex.size() >= 3) ? m_tilesetTex[2] : Texture2D{0};
    ApplyTex(model, tex, SKYBLUE);
    return model;
}
Model OzoneLoader::BuildSphere(float r, int segments) {
    Mesh mesh = GenMeshSphere(r, segments, segments);
    Model model = LoadModelFromMesh(mesh);
    model.materials[0].maps[MATERIAL_MAP_DIFFUSE].color = PURPLE;
    if (GetLitFogShader().id > 0)
        model.materials[0].shader = GetLitFogShader();
    return model;
}

Model OzoneLoader::BuildPyramid(float w, float d, float h) {
    // Geometry (and the winding/normal derivation) lives in
    // oz::brushmesh::BuildPyramidMesh so tests/BrushMesh.test.cpp can check it.
    // This builder previously hard-coded (0, 0.5, 0) normals and wound all six
    // faces inside-out - a see-through pyramid. No shipped world uses `pyr`; the
    // editor's toolbox can still place one.
    BrushMeshData data;
    oz::brushmesh::BuildPyramidMesh(data, w, d, h);

    Mesh mesh = {0};
    mesh.vertexCount   = data.VertexCount();
    mesh.triangleCount = data.TriangleCount();
    mesh.vertices  = (float*)RL_MALLOC(data.vertices.size()  * sizeof(float));
    mesh.normals   = (float*)RL_MALLOC(data.normals.size()   * sizeof(float));
    mesh.texcoords = (float*)RL_MALLOC(data.texcoords.size() * sizeof(float));
    mesh.indices   = (unsigned short*)RL_MALLOC(data.indices.size() * sizeof(unsigned short));
    if (!mesh.vertices || !mesh.normals || !mesh.texcoords || !mesh.indices) {
        if (mesh.vertices)  RL_FREE(mesh.vertices);
        if (mesh.normals)   RL_FREE(mesh.normals);
        if (mesh.texcoords) RL_FREE(mesh.texcoords);
        if (mesh.indices)   RL_FREE(mesh.indices);
        OZ_WARN("BuildPyramid: out of memory");
        return Model{0};
    }
    memcpy(mesh.vertices,  data.vertices.data(),  data.vertices.size()  * sizeof(float));
    memcpy(mesh.normals,   data.normals.data(),   data.normals.size()   * sizeof(float));
    memcpy(mesh.texcoords, data.texcoords.data(), data.texcoords.size() * sizeof(float));
    memcpy(mesh.indices,   data.indices.data(),   data.indices.size()   * sizeof(unsigned short));

    UploadMesh(&mesh, false);
    Model model = LoadModelFromMesh(mesh);
    model.materials[0].maps[MATERIAL_MAP_DIFFUSE].color = GOLD;
    if (GetLitFogShader().id > 0)
        model.materials[0].shader = GetLitFogShader();
    return model;
}
Model OzoneLoader::BuildPlane(float nx, float ny, float nz, float dist) {
    // Oriented 10x10 quad, `n . x = dist`. `nx/ny/nz` is an ENGINE-space normal
    // (the caller converts from OZONE's Z-up) and the geometry - including the
    // winding that makes the front face look along +n - is in
    // oz::brushmesh::BuildPlaneMesh so a test can check it. Written as a fixed
    // horizontal GenMeshPlane before, which ignored all four arguments: a vertical
    // or sloped `pln` was impossible and its normal was inert.
    BrushMeshData data;
    oz::brushmesh::BuildPlaneMesh(data, nx, ny, nz, dist, 5.0f);

    Mesh mesh = {0};
    mesh.vertexCount   = data.VertexCount();
    mesh.triangleCount = data.TriangleCount();
    mesh.vertices  = (float*)RL_MALLOC(data.vertices.size()  * sizeof(float));
    mesh.normals   = (float*)RL_MALLOC(data.normals.size()   * sizeof(float));
    mesh.texcoords = (float*)RL_MALLOC(data.texcoords.size() * sizeof(float));
    mesh.indices   = (unsigned short*)RL_MALLOC(data.indices.size() * sizeof(unsigned short));
    if (!mesh.vertices || !mesh.normals || !mesh.texcoords || !mesh.indices) {
        if (mesh.vertices)  RL_FREE(mesh.vertices);
        if (mesh.normals)   RL_FREE(mesh.normals);
        if (mesh.texcoords) RL_FREE(mesh.texcoords);
        if (mesh.indices)   RL_FREE(mesh.indices);
        OZ_WARN("BuildPlane: out of memory");
        return Model{0};
    }
    memcpy(mesh.vertices,  data.vertices.data(),  data.vertices.size()  * sizeof(float));
    memcpy(mesh.normals,   data.normals.data(),   data.normals.size()   * sizeof(float));
    memcpy(mesh.texcoords, data.texcoords.data(), data.texcoords.size() * sizeof(float));
    memcpy(mesh.indices,   data.indices.data(),   data.indices.size()   * sizeof(unsigned short));

    UploadMesh(&mesh, false);
    Model model = LoadModelFromMesh(mesh);
    Texture2D tex = (m_tilesetTex.size() >= 1) ? m_tilesetTex[0] : Texture2D{0};
    ApplyTex(model, tex, DARKGRAY);
    return model;
}
// Carry a PLANE's normal and distance onto the renderable, in ENGINE space.
// Both load paths call this so the two cannot disagree about the conversion, and
// so the editor can re-emit them (a plane's orientation is not recoverable from
// its mesh bounding box).
static void StorePlaneOrientation(OzoneRenderable& r, const OzonePrimitive& prim) {
    if (prim.type != OzonePrimitiveType::PLANE) return;
    if (prim.args.size() > 5) {
        // OZONE is Z-up -> engine Y-up, the same swap the position gets.
        r.planeNX = prim.args[3];
        r.planeNY = prim.args[5];
        r.planeNZ = prim.args[4];
    }
    if (prim.args.size() > 6) r.planeDist = prim.args[6];
}

// Carry a CYLINDER's authored taper and slice count. The mesh bbox knows only
// max(rTop, rBot), so without these a cone would save back as a straight tube.
static void StoreCylinderShape(OzoneRenderable& r, const OzonePrimitive& prim) {
    if (prim.type != OzonePrimitiveType::CYLINDER) return;
    if (prim.args.size() > 4) {
        r.cylRTop = prim.args[3];
        r.cylRBot = prim.args[4];
    }
    if (prim.args.size() > 6) r.cylSlices = (int)prim.args[6];
}

// ---------------------------------------------------------------------------
// Resolve a texture/heightmap path from an OZONE file against the world dir.
// Accepts, in order: an existing path, a repo-relative GameData/ path, an
// absolute path, and finally a world-relative path (oztex/...).
// ---------------------------------------------------------------------------
// Resolved-path cache. DrawSurface resolves a face texture EVERY FRAME, and
// this function used to stat() the filesystem before even checking the
// GameData/ prefix, so Sektor_01 paid ~1,600 stat() calls per frame. The cache
// is keyed on (world dirs, raw string) and cleared by OzoneLoader::Unload, so a
// world switch cannot leak an old world's resolution into the next one.
static std::unordered_map<std::string, std::string>& WorldAssetPathCache() {
    static std::unordered_map<std::string, std::string> cache;
    return cache;
}

static std::string ResolveWorldAssetPath(const std::string& raw,
                                         const std::string& gameDataWorldDir,
                                         const std::string& worldDir) {
    std::string s = StripQuotes(raw);
    if (s.empty()) return s;

    const std::string key = gameDataWorldDir + '\x1f' + worldDir + '\x1f' + s;
    auto& cache = WorldAssetPathCache();
    auto it = cache.find(key);
    if (it != cache.end()) return it->second;

    std::string resolved;
    // Repo-relative content is left as-is FIRST: it cannot be a relative path
    // that needs resolving, and testing it with IsPathFile was the stat that ran
    // per face per frame.
    if (s.rfind("GameData/", 0) == 0 || s.rfind("GameData\\", 0) == 0) {
        resolved = s;
    } else {
        const bool absolute = (s.size() > 1 && s[1] == ':') || s[0] == '/' || s[0] == '\\';
        if (absolute) {
            resolved = s;
        } else {
            OZ_PROFILE_COUNT("tex.stat");   // unique path, resolved once per world
            if (IsPathFile(s.c_str())) resolved = s;
            else if (!gameDataWorldDir.empty()) resolved = gameDataWorldDir + s;
            else if (!worldDir.empty()) resolved = worldDir + s;
            else resolved = s;
        }
    }
    cache.emplace(key, resolved);
    return resolved;
}

// ---------------------------------------------------------------------------
// BuildFromPrimitive
// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// BuildSkybox — six INWARD-facing quads with projected UVs.
//
// OZONE:  skybox <texPath> cx cy cz size [topTex=]
//
// Each face's UVs are derived from its vertex direction relative to the cube
// centre, so the six authored textures behave like a cube-map seen from inside
// rather than six independently stretched pictures. Winding is reversed versus
// BuildBox so the faces are visible from the interior, and the surface carries
// SURF_UNLIT + SURF_TWO_SIDED so it is drawn at full value and survives the
// camera clipping into a corner.
//
// Render-only: a skybox contributes NOTHING to the CSG collision world, so
// subtracting the shell around it never removes the player's floor.
// ---------------------------------------------------------------------------
Model OzoneLoader::BuildSkybox(float cx, float cy, float cz, float size,
                               const char* topPath) {
    const float h = size * 0.5f;
    // 8 corners, then 6 quads of 4 verts each, wound so the normal points IN.
    //   +X, -X, +Y, -Y, +Z, -Z   (matches the SurfaceFace order)
    static const float kCorners[8][3] = {
        { -1, -1, -1 }, {  1, -1, -1 }, { -1,  1, -1 }, {  1,  1, -1 },
        { -1, -1,  1 }, {  1, -1,  1 }, { -1,  1,  1 }, {  1,  1,  1 },
    };
    // Corner indices per face, wound clockwise seen from OUTSIDE so the visible
    // side (from inside) is front-facing after the reversal.
    static const int kFaceCorners[6][4] = {
        { 1, 5, 7, 3 },   // +X
        { 4, 0, 2, 6 },   // -X
        { 2, 6, 7, 3 },   // +Y (ceiling in engine space)
        { 4, 0, 1, 5 },   // -Y (floor)
        { 5, 1, 0, 4 },   // +Z
        { 6, 2, 3, 7 },   // -Z
    };

    Mesh mesh = {0};
    mesh.vertexCount = 6 * 4;
    mesh.triangleCount = 6 * 2;
    float* verts  = (float*)RL_MALLOC((size_t)mesh.vertexCount * 3 * sizeof(float));
    float* norms  = (float*)RL_MALLOC((size_t)mesh.vertexCount * 3 * sizeof(float));
    float* uvs    = (float*)RL_MALLOC((size_t)mesh.vertexCount * 2 * sizeof(float));
    unsigned short* idx = (unsigned short*)RL_MALLOC((size_t)mesh.triangleCount * 3 * sizeof(unsigned short));
    if (!verts || !norms || !uvs || !idx) {
        if (verts)  RL_FREE(verts);
        if (norms)  RL_FREE(norms);
        if (uvs)    RL_FREE(uvs);
        if (idx)    RL_FREE(idx);
        return Model{0};
    }
    mesh.vertices = verts;
    mesh.normals = norms;
    mesh.texcoords = uvs;
    mesh.indices = idx;

    for (int f = 0; f < 6; f++) {
        for (int v = 0; v < 4; v++) {
            const int ci = kFaceCorners[f][v];
            const int o = (f * 4 + v);
            const float lx = kCorners[ci][0] * h;
            const float ly = kCorners[ci][1] * h;
            const float lz = kCorners[ci][2] * h;
            verts[o * 3 + 0] = lx;
            verts[o * 3 + 1] = ly;
            verts[o * 3 + 2] = lz;
            // Inward normal: from the face axis towards the centre.
            static const float kAxis[6][3] = {
                { -1, 0, 0 }, { 1, 0, 0 }, { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 },
            };
            norms[o * 3 + 0] = kAxis[f][0];
            norms[o * 3 + 1] = kAxis[f][1];
            norms[o * 3 + 2] = kAxis[f][2];
            // Projected UV: the corner direction, normalised on the face's own
            // plane, mapped to 0..1. Simple planar projection per face - stable,
            // seam-free inside one face, and the six faces line up because the
            // mapping is a function of direction alone.
            const float du = (f == 0 || f == 1) ? lz : lx;
            const float dv = (f == 2 || f == 3) ? lz : ly;
            uvs[o * 2 + 0] = du / (2.0f * h) + 0.5f;
            uvs[o * 2 + 1] = dv / (2.0f * h) + 0.5f;
        }
        const int base = f * 4;
        idx[(f * 2 + 0) * 3 + 0] = (unsigned short)(base + 0);
        idx[(f * 2 + 0) * 3 + 1] = (unsigned short)(base + 1);
        idx[(f * 2 + 0) * 3 + 2] = (unsigned short)(base + 2);
        idx[(f * 2 + 1) * 3 + 0] = (unsigned short)(base + 0);
        idx[(f * 2 + 1) * 3 + 1] = (unsigned short)(base + 2);
        idx[(f * 2 + 1) * 3 + 2] = (unsigned short)(base + 3);
    }

    Model model = LoadModelFromMesh(mesh);   // takes ownership of the buffers
    // Texture is applied by the caller: only it knows the world directory, and a
    // skybox's path is authored relative to the world.
    return model;
}

Model OzoneLoader::BuildFromPrimitive(int type, const std::vector<float>& args) {
    switch ((OzonePrimitiveType)type) {
        case OzonePrimitiveType::BOX: {
            float w = (args.size() > 3) ? args[3] : 2.0f;
            float h = (args.size() > 4) ? args[4] : 2.0f;
            float d = (args.size() > 5) ? args[5] : 2.0f;
            return BuildBox(w, h, d);
        }
        case OzonePrimitiveType::CYLINDER: {
            float rTop = (args.size() > 3) ? args[3] : 1.0f;
            float rBot = (args.size() > 4) ? args[4] : 1.0f;
            float h    = (args.size() > 5) ? args[5] : 2.0f;
            int slices = (args.size() > 6) ? (int)args[6] : 16;
            return BuildCylinder(rTop, rBot, h, slices);
        }
        case OzonePrimitiveType::SPHERE: {
            float r   = (args.size() > 3) ? args[3] : 1.0f;
            int segs  = (args.size() > 4) ? (int)args[4] : 16;
            return BuildSphere(r, segs);
        }
        case OzonePrimitiveType::PYRAMID: {
            float w = (args.size() > 3) ? args[3] : 2.0f;
            float d = (args.size() > 4) ? args[4] : 2.0f;
            float h = (args.size() > 5) ? args[5] : 2.0f;
            return BuildPyramid(w, d, h);
        }
        case OzonePrimitiveType::PLANE: {
            // Author a normal in OZONE's Z-up space; build in ENGINE Y-up, the
            // same swap the position gets (ozone x,y,z -> engine x,z,y). Without
            // it a `pln 0 0 1` (up in the file) would build a wall.
            float nx   = (args.size() > 3) ? args[3] : 0.0f;
            float ny   = (args.size() > 4) ? args[4] : 1.0f;
            float nz   = (args.size() > 5) ? args[5] : 0.0f;
            float dist = (args.size() > 6) ? args[6] : 0.0f;
            return BuildPlane(nx, nz, ny, dist);
        }
        default:
            return BuildBox(1, 1, 1);
    }
}

// ---------------------------------------------------------------------------
// LoadPrimitives
//
// The ONE primitive -> renderable pass. LoadFile() and LoadString() used to
// carry a copy each, and the copies had already drifted: the LoadString one
// dropped brush rotation (so Ctrl+Z in the editor flattened every rotated
// brush, and the next save wrote rot 0), had no SKYBOX branch (an undo turned
// the skybox into a 1x1x1 untextured cube), and did not resolve the heightmap
// or per-brush texture paths against the world directory (so both were lost
// after an undo + save). A future field must be added HERE, once.
//
// CSG is deliberately NOT part of this pass: LoadFile keeps its mesh/csg
// timing split, and both callers rebuild afterwards.
// ---------------------------------------------------------------------------
bool OzoneLoader::LoadPrimitives(std::vector<OzonePrimitive>& primitives,
                                 const std::string& gameDataWorldDir,
                                 const std::string& worldDir) {
    InvalidateFaceFlagCache();
    // Entities are parsed into a plain set first; the orchestrator decides when
    // (and whether) to inject them into the runtime systems.
    ParseOzoneEntities(primitives, m_worldDir, m_zoneCounters, m_entities);

    for (auto& prim : primitives) {
        if (IsEntityPrimitive(prim.type)) continue;

        // Skybox: a render-only room. Handled before the generic brush path
        // because it is NOT a solid - adding it to the CSG world would put an
        // invisible wall around the player.
        if (prim.type == OzonePrimitiveType::SKYBOX) {
            OzoneRenderable sb;
            sb.typeId = (int)OzonePrimitiveType::SKYBOX;
            sb.csgOp = 0;
            sb.surface = prim.surface;
            // The authored sky texture is the brush-wide texture (the OWNER),
            // not the legacy mirror. Nothing wrote it at all before, so
            // `r->texPath` was empty at export time and every save emitted
            // `skybox  0 0 512 512` - the next load then read a centre
            // coordinate as the texture path and the skybox was destroyed.
            sb.surface.def.texPath = StripQuotes(prim.entityType);
            sb.skyTopTex = prim.skyTopTex;
            if (!sb.skyTopTex.empty()) {
                static bool s_warnedTopTex = false;
                if (!s_warnedTopTex) {
                    s_warnedTopTex = true;
                    OZ_WARN("skybox: topTex is parsed and preserved but not rendered "
                            "(one texture per skybox); the main texture covers all faces");
                }
            }
            // args: cx cy cz size [scale]
            const float cx = prim.args.size() > 0 ? prim.args[0] : 0.0f;
            const float cy = prim.args.size() > 1 ? prim.args[1] : 0.0f;
            const float cz = prim.args.size() > 2 ? prim.args[2] : 0.0f;
            float size = prim.args.size() > 3 ? prim.args[3] : 512.0f;
            if (size <= 0.0f) size = 512.0f;
            if (prim.args.size() > 4 && prim.args[4] > 0.0f) size *= prim.args[4];
            // OZONE is Z-up; the engine is Y-up.
            sb.position = { cx, cz, cy };
            sb.model = BuildSkybox(0.0f, 0.0f, 0.0f, size, nullptr);
            sb.loaded = (sb.model.meshCount > 0);
            sb.scale = 1.0f;
            if (sb.loaded) {
                // Unlit + two-sided so the interior is visible from inside, and
                // no-fog so a sky never greys out at distance.
                sb.surface.def.Set(SURF_UNLIT, true);
                sb.surface.def.Set(SURF_TWO_SIDED, true);
                sb.surface.def.Set(SURF_NO_FOG, true);
                // Bind the surface shader so the flags actually take effect.
                if (oz::SurfaceMaterial::Instance().Ready())
                    sb.model.materials[0].shader = oz::SurfaceMaterial::Instance().Get();
                const std::string tp = ResolveWorldAssetPath(
                    prim.entityType, gameDataWorldDir, worldDir);
                Texture2D tex = GetCachedWorldTexture(tp);
                if (tex.id > 0) {
                    sb.customTex = tex;
                    sb.model.materials[0].maps[MATERIAL_MAP_DIFFUSE].texture = tex;
                } else {
                    OZ_WARN("skybox: texture '%s' not found - falling back to flat colour",
                            tp.c_str());
                }
            } else {
                OZ_WARN("skybox: geometry build failed for '%s'", prim.entityType.c_str());
            }
            // Derive the legacy mirrors AFTER the flags/texture are final, so
            // `r->texPath` / `surfaceFlags` (what ExportToOzone and the draw
            // filters read) agree with the owner. Hand-assigning surfaceFlags
            // here was the one writer going the wrong direction.
            CommitRenderable(sb);
            m_renderables.push_back(sb);
            continue;
        }

        // Baked ground lightmap: render data only, no renderable
        if (prim.type == OzonePrimitiveType::LIGHTMAP) {
            LoadLightmap(prim, gameDataWorldDir, worldDir);
            continue;
        }
        // Heightmap is handled specially â€” builds its own model from image path
        if (prim.type == OzonePrimitiveType::HEIGHTMAP) {
        OzoneRenderable r;
        r.typeId = (int)prim.type;
        r.position = {0,0,0};
        r.scale = 1.0f;
        // Resolve relative paths: prefer GameData/Worlds/<name>/, fall back to package directory
        std::string imgPath = StripQuotes(prim.entityType);
        std::string texPath = StripQuotes(prim.entitySubType);
        // Keep the authored relative paths for round-trip export
        m_hmImageRel = imgPath;
        m_hmTexRel = texPath;
        imgPath = ResolveWorldAssetPath(imgPath, gameDataWorldDir, worldDir);
        if (!texPath.empty()) texPath = ResolveWorldAssetPath(texPath, gameDataWorldDir, worldDir);
        r.model = BuildHeightmap(imgPath, texPath, prim.args);
        r.loaded = m_hmReady;
        r.csgOp = 0;
        m_renderables.push_back(r);
        continue;
    }

    OzoneRenderable r;
    r.typeId = (int)prim.type;
r.csgOp = prim.csgOp;
    r.surface = prim.surface;   // per-face surface props (flags/texture/UV/pan/alpha/glow)
    // Derive, don't copy - see the twin load path above.
    DeriveLegacyRenderable(r);
    if (prim.args.size() >= 3)
        r.position = {prim.args[0], prim.args[2], prim.args[1]};

    r.scale = 1.0f;
    if (prim.type == OzonePrimitiveType::BOX && prim.args.size() >= 7)
        r.rotation = prim.args[6] * DEG2RAD;
    else if (prim.type == OzonePrimitiveType::CYLINDER && prim.args.size() >= 8)
        r.rotation = prim.args[7] * DEG2RAD;

    r.model = BuildFromPrimitive((int)prim.type, prim.args);
    r.loaded = (r.model.meshCount > 0);
    // NOTE: deliberately NOT seeding texScaleU/V from BuildBox's baked tiling
    // any more. texScaleU/V are extra multipliers ON TOP of the generated mesh
    // UVs (which already carry the tiling); seeding them with that same value
    // made every export write `texScaleU=16` for a 16x-tiled box, which on the
    // next load applied 16 to already-16x UVs -> 256x.
    // Parse optional texSlot after rotation: box has 7+1=8 args, cyl has 8+1=9
    if (prim.type == OzonePrimitiveType::BOX && prim.args.size() >= 8)
        r.texSlot = (int)prim.args[7];
    else if (prim.type == OzonePrimitiveType::CYLINDER && prim.args.size() >= 9)
        r.texSlot = (int)prim.args[8];
    else if (prim.type == OzonePrimitiveType::PYRAMID && prim.args.size() >= 7)
        r.texSlot = (int)prim.args[6];
    StorePlaneOrientation(r, prim);
    StoreCylinderShape(r, prim);
    // Apply texture override if set
    if (r.texSlot > 0) ApplyTexSlotToModel(r.model, r.texSlot);
    CommitRenderable(r);
    m_renderables.push_back(r);
    // Apply optional texture UV scaling/offset
    if (prim.texScaleU != 1.0f || prim.texScaleV != 1.0f ||
        prim.texOffsetU != 0.0f || prim.texOffsetV != 0.0f) {
        ApplyRenderableUV((int)m_renderables.size() - 1,
                          prim.texScaleU, prim.texScaleV,
                          prim.texOffsetU, prim.texOffsetV);
    }
    // Custom per-brush diffuse texture (texPath= attribute), resolved against
    // the world directory unless already rooted at GameData/ or absolute
    if (!prim.texPath.empty()) {
        std::string tp = ResolveWorldAssetPath(prim.texPath, gameDataWorldDir, worldDir);
        ApplyRenderableTexture((int)m_renderables.size() - 1, tp.c_str());
    }
    }

    InvalidateFaceFlagCache();
    return true;
}

// ---------------------------------------------------------------------------
// LoadFile Ã¢â‚¬â€ also loads world textures from the .ozone file's directory
// ---------------------------------------------------------------------------
bool OzoneLoader::LoadFile(const char* path) {
    m_loadedFile = path ? path : "";
    const auto tLoad0 = std::chrono::steady_clock::now();
    OZ_INFO("OzoneLoader: loading %s", path);
    Unload();

    // Extract world directory from the .ozone path and load textures
    std::string p(path);
    std::string worldDir;
    std::string gameDataWorldDir;
    size_t slash = p.find_last_of("/\\");
    if (slash != std::string::npos) {
        worldDir = p.substr(0, slash + 1);
        // Extract world name for GameData path resolution (e.g. "world_EngineTest.ozone" â†’ "EngineTest")
        std::string fname = p.substr(slash + 1);
        std::string prefix = "world_";
        std::string suffix = ".ozone";
        if (fname.rfind(prefix, 0) == 0 && fname.size() > prefix.size() + suffix.size()) {
            std::string worldName = fname.substr(prefix.size(), fname.size() - prefix.size() - suffix.size());
            gameDataWorldDir = std::string("GameData/Worlds/") + worldName + "/";
            // Prefer the authored GameData tileset; otherwise (a released
            // install, where only System/Data/Zones/world_<name>.ozone exists)
            // the tileset comes from that package, so it needs the world NAME.
            if (fs::exists(gameDataWorldDir + "oztex/tileset/")) {
                LoadWorldTextures(gameDataWorldDir, worldName);
            } else {
                LoadWorldTextures(worldDir, worldName);
            }
        } else {
            LoadWorldTextures(worldDir);
        }
    }
    // Remember the world directory for .ozls def matching (GameData path when
    // available so world-local skyzone defs win over same-named ones elsewhere)
    m_worldDir = gameDataWorldDir.empty() ? worldDir : gameDataWorldDir;

    const auto tTex = std::chrono::steady_clock::now();
    auto primitives = OzoneParser::parse_file(path);
    if (primitives.empty()) return false;
    const auto tParse = std::chrono::steady_clock::now();

    // ONE primitive -> renderable pass, shared with LoadString(). The two
    // copies had already drifted (rotation and the SKYBOX branch were missing
    // from the LoadString one), so a Ctrl+Z flattened every rotated brush and
    // turned the skybox into a 1x1x1 cube. See LoadPrimitives().
    LoadPrimitives(primitives, gameDataWorldDir, worldDir);

    // A missing tileset is only a problem when a brush actually indexes one.
    // Worlds like Sektor_01 use explicit `texPath=` on every face and ship no
    // oztex/ at all, so warning on the directory alone was noise.
    if (m_tilesetTex.empty()) {
        int slotBrushes = 0;
        for (const auto& r : m_renderables)
            if (r.texSlot > 0) slotBrushes++;
        if (slotBrushes > 0)
            OZ_WARN("OzoneLoader: %d brush(es) use texSlot but no tileset was found "
                    "(loose <world>/oztex/tileset/ or the world's package) - they "
                    "draw flat", slotBrushes);
    }
    // Lights are bound to zone volumes by InjectOzoneEntities(), not here.
    const auto tCsg0 = std::chrono::steady_clock::now();
    RebuildCollisionVolumes();
    const auto tCsg1 = std::chrono::steady_clock::now();
    OZ_INFO("OzoneLoader phases: total=%.1fms  tex=%.1f parse=%.1f mesh=%.1f csg=%.1f  brushes=%zu",
            std::chrono::duration<double, std::milli>(tCsg1 - tLoad0).count(),
            std::chrono::duration<double, std::milli>(tTex - tLoad0).count(),
            std::chrono::duration<double, std::milli>(tParse - tTex).count(),
            std::chrono::duration<double, std::milli>(tCsg0 - tParse).count(),
            std::chrono::duration<double, std::milli>(tCsg1 - tCsg0).count(),
            m_renderables.size());
    int r0shader = (!m_renderables.empty() && m_renderables[0].model.materialCount > 0)
        ? m_renderables[0].model.materials[0].shader.id : -1;
    OZ_INFO("OZONE: entities=%zu litShader=%d renderable0.shader=%d",
            m_entities.Count(), GetLitFogShader().id, r0shader);
    OZ_INFO("OzoneLoader: loaded %zu primitives, %zu collision volumes from %s",
            primitives.size(), m_collisionVolumes.size(), path);
    return true;
}

// ---------------------------------------------------------------------------
// LoadString
// ---------------------------------------------------------------------------
bool OzoneLoader::LoadString(const char* data, const char* worldDir) {
    Unload();

    // Optional world directory: load the tileset before parsing so texSlot
    // indices resolve to real textures (editor snapshot restore path).
    std::string wd;
    if (worldDir && worldDir[0]) {
        wd.assign(worldDir);
        if (!wd.empty() && wd.back() != '/' && wd.back() != '\\')
            wd += '/';
        LoadWorldTextures(wd);
        m_worldDir = wd;
    }

    auto primitives = OzoneParser::parse_string(data);
    if (primitives.empty()) return false;

    // The SAME pass LoadFile uses - never a second copy. See LoadPrimitives().
    LoadPrimitives(primitives, std::string(), wd);
    // Lights are bound to zone volumes by InjectOzoneEntities(), not here.
    RebuildCollisionVolumes();
    return true;
}


// ---------------------------------------------------------------------------
// DrawGlowGeometry — additive re-draw of every SURF_GLOW face.
//
// Runs after the opaque world pass, with depth TESTING still on but depth WRITE
// off and the blend additive. Without the depth test a glowing floor panel
// would shine through the wall in front of it; without the depth write it would
// also erase the very lighting it is meant to add.
//
// The glow term itself is already in Surface.fs (added after lighting, so a
// glowing sign stays bright in an unlit room). This pass is the HALO on top:
// the same face drawn again, additively, so the emissive area spills over its
// own silhouette instead of being clipped to the texture's alpha.
// ---------------------------------------------------------------------------
void OzoneLoader::DrawGlowGeometry(Camera3D& camera) {
    using namespace oz::surface;
    auto& sm = oz::SurfaceMaterial::Instance();
    if (!sm.Ready()) return;

    // Cached per-face scan shared with the portal/backdrop passes. Resolved per
    // FACE, not per brush, so a brush whose def carries the flag but whose only
    // glowing face is invisible does not open a blend state for nothing.
    if (!HasGlowFaces()) return;

    BeginBlendMode(BLEND_ADDITIVE);
    rlDisableDepthMask();
    // Emit only the emissive term for this pass. Adding the whole lit face a
    // second time is what made every textured glow surface read as a white
    // card: a 0.6 base became 1.2 and clipped, and surfGlowScale could not help
    // because it only ever scaled the emissive addend.
    sm.SetHaloPass(1);
    for (auto& r : m_renderables) {
        if (!r.loaded || (r.surfaceFlags & SURF_COLLISION_PROXY)) continue;
        if (r.typeId == (int)OzonePrimitiveType::HEIGHTMAP) continue;
        bool glows = false;
        for (int f = 0; f < FACE_COUNT; f++) {
            const SurfaceProps& p = r.surface.Resolve((SurfaceFace)f);
            if (p.Has(SURF_GLOW) && !p.Has(SURF_INVISIBLE)) { glows = true; break; }
        }
        if (!glows) continue;
        // GlowingOnly, NOT the whole brush. This used to re-draw all six faces of
        // any brush with one glowing face, so a wall with a single glowing sign
        // face picked up an additive ghost of its other five faces.
        DrawSurface(r, SurfacePass::GlowingOnly);
    }
    rlEnableDepthMask();
    EndBlendMode();
    sm.SetHaloPass(0);
}

// ---------------------------------------------------------------------------
// DrawSurface — the surface-flagged draw path.
//
// A brush with any non-default surface property is drawn one face at a time so
// each face can carry its own uniforms. A brush with nothing set keeps the
// original single DrawModel call, so the overwhelming majority of geometry is
// untouched (same shader, same batching, same cost).
//
// Invisible faces are skipped. SURF_FAKEBACKDROP is included in the shader's
// full-bright path, which is what finally lets a backdrop be drawn at its
// painted value WITHOUT mutating the shared LitFog uniforms the way the old
// DrawZoneGeometry did.
// ---------------------------------------------------------------------------
// A face is drawn in exactly ONE pass (see SurfacePass in OzOzoneLoader.hpp).
//
// The exclusion rules live here, in one loop, rather than as a brush-wide skip
// in each of the three pass entry points. That is the whole point: the old
// arrangement filtered on OzoneRenderable::surfaceFlags, which is a derived mirror
// of surface.def only, so a PER-FACE backdrop was invisible to every filter - it
// got drawn by the world pass AND by the sky pass. A per-face Invisible face is
// likewise only honoured by this loop.
static bool FaceBelongsToPass(oz::surface::SurfaceFace f,
                              const oz::surface::SurfaceProps& p,
                              OzoneLoader::SurfacePass pass) {
    using namespace oz::surface;
    if (p.Has(SURF_INVISIBLE)) return false;
    // A blended face is owned by the transparent pass. It is still drawn through
    // DrawSurface, but AFTER the opaque geometry - see SurfacePass::BlendedOnly.
    const bool blended = p.Has(SURF_TRANSLUCENT) || p.Has(SURF_ALPHABLEND);
    switch (pass) {
        case OzoneLoader::SurfacePass::Full:
            // Backdrops, portals and blended faces belong to their own passes.
            return !p.Has(SURF_FAKEBACKDROP) && !p.Has(SURF_PORTAL) && !blended;
        case OzoneLoader::SurfacePass::BlendedOnly:
            // A backdrop keeps the sky pass (it is painted scenery, not glass);
            // a portal stays opaque and is owned by the portal pass.
            return blended && !p.Has(SURF_FAKEBACKDROP) && !p.Has(SURF_PORTAL);
        case OzoneLoader::SurfacePass::GlowingOnly:
            // A portal is a hole: an additive halo over it would glow the hole.
            return p.Has(SURF_GLOW) && !p.Has(SURF_PORTAL);
        case OzoneLoader::SurfacePass::BackdropOnly:
            // A face carrying both is a portal; the portal pass owns it.
            return p.Has(SURF_FAKEBACKDROP) && !p.Has(SURF_PORTAL);
        case OzoneLoader::SurfacePass::SkyPortalOnly:
            return p.Has(SURF_PORTAL);
    }
    return false;
}

// The ONE model matrix for a brush. Scale, then rotate about the brush's own
// origin, then translate - raylib's row-vector order, and exactly what
// DrawModelEx builds, so the fast path and the per-face path place a brush
// identically. RebuildCollisionVolumes' RotatedAabbY mirrors this composition;
// if this changes, that must too.
static inline Matrix RenderableModelMatrix(const OzoneRenderable& r) {
    Matrix mdl = MatrixTranslate(r.position.x, r.position.y, r.position.z);
    if (r.rotation != 0.0f)
        mdl = MatrixMultiply(MatrixRotateY(r.rotation), mdl);
    if (r.scale != 1.0f)
        mdl = MatrixMultiply(MatrixScale(r.scale, r.scale, r.scale), mdl);
    return mdl;
}

void OzoneLoader::DrawSurface(OzoneRenderable& r, SurfacePass pass) {
    using namespace oz::surface;
    auto& sm = oz::SurfaceMaterial::Instance();
    if (!sm.Ready() || r.model.meshCount == 0 || m_flatShading) {
        // Shader missing, or the editor asked for flat shading: fall back to the
        // plain path so the brush still draws - with the SAME transform the
        // surface path would have used. Plain DrawModel has no rotation term, so
        // a rotated brush snapped back to axis-aligned exactly when the shader
        // was unavailable.
        //
        // The flat case matters for correctness, not just for a missing file: the
        // Surface program carries its OWN lights[]/ambient, and those are only
        // uploaded while the editor is in LIT. Drawing a surface brush through it
        // in Unlit meant it kept the last LIT frame's uniforms - black in a scene
        // with no ambient, stale-lit in one that had it. The material's shader is
        // the one SetLitFogShader swapped for the mode, so the single-draw path is
        // exactly what "Unlit" is supposed to show.
        DrawModelEx(r.model, r.position, {0.0f, 1.0f, 0.0f}, r.rotation * RAD2DEG,
                    {r.scale, r.scale, r.scale}, WHITE);
        return;
    }
    if (!r.faceMeshesBuilt) BuildFaceMeshes(r);

    // pos/rot/scale mirrors what DrawModel would have applied, so the geometry
    // lands in exactly the same place as the non-surface path.
    const Matrix mdl = RenderableModelMatrix(r);

    Material mat = r.model.materials[0];

    bool countedPerFace = false;
    for (int f = 0; f < FACE_COUNT; f++) {
        const SurfaceProps& p = r.surface.Resolve((SurfaceFace)f);
        if (!FaceBelongsToPass((SurfaceFace)f, p, pass)) continue;
        if (r.faceMesh[f].vaoId == 0) continue;   // no geometry on this axis
        if (!countedPerFace) {
            OZ_PROFILE_COUNT("brush.perface");
            countedPerFace = true;
        }

        // Per-face texture. A face's texSlot/texPath were stored, exported and
        // round-tripped for as long as they existed and NEVER bound, so the
        // Surface Properties dialog's texture fields did nothing until a reload.
        //
        // `mat` copies the model's Material, but raylib's Material holds a
        // POINTER to its maps array, so writing maps[DIFFUSE] reaches the model's
        // own material. Save and restore around the draw: without the restore the
        // last face's texture would become the next frame's baseline.
        const Texture2D faceTex = ResolveFaceTextureHandle(r, f);
        MaterialMap* diff = &mat.maps[MATERIAL_MAP_DIFFUSE];
        const MaterialMap saved = *diff;
        if (faceTex.id > 0) diff->texture = faceTex;

        // Baked material graph for this face. Its diffuse REPLACES the face
        // texture (that is what the graph bakes); normal/emissive ride the
        // uniforms uploaded by ApplyUniforms. Empty material name = none.
        const ozmat::MaterialAsset* asset =
            p.material.empty() ? nullptr : ozmat::MaterialRegistry::Instance().Find(p.material);
        if (asset && asset->diffuse.id > 0) diff->texture = asset->diffuse;
        sm.SetMaterialMaps(asset ? asset->diffuse : Texture2D{0},
                           asset ? asset->normal : Texture2D{0},
                           asset ? asset->emissive : Texture2D{0},
                           asset ? asset->normalStrength : 1.0f,
                           asset ? asset->emissiveScale : 1.0f);

        mat.shader = sm.Get();
        sm.ApplyUniforms(p);
        sm.BeginSurfaceState(p);
        OZ_PROFILE_COUNT("draw.calls");
        OZ_PROFILE_COUNT("draw.faces");
        OZ_PROFILE_ADD("uniform.upload", 12);   // ApplyUniforms' scalar/vector set
        DrawMesh(r.faceMesh[f], mat, mdl);
        sm.EndSurfaceState();

        *diff = saved;
    }
}

// ---------------------------------------------------------------------------
// Sky portals (SURF_PORTAL)
//
// A portal face is drawn where it is and samples the pre-rendered sky view by
// SCREEN position (GameData/Shaders/SkyPortal.fs). The face is its own mask and
// the depth test against world geometry supplies occlusion, so there is no
// stencil buffer, no portal recursion and no second world render - which is what
// makes this cheap enough to run in the same frame as everything else.
//
// The view itself is rendered by oz::SkyPortal (Renderer/SkyPortal.hpp) BEFORE
// BeginTextureMode(Target): raylib cannot nest render textures.
// ---------------------------------------------------------------------------
bool OzoneLoader::EnsureSkyPortalShader() {
    if (m_skyPortalShader.id > 0) return true;
    if (m_skyPortalShaderTried) return false;   // one attempt; a missing shader must not re-log per frame
    m_skyPortalShaderTried = true;

    m_skyPortalShader = LoadShaderWithFallback("GameData/Shaders/SkyPortal.vs",
                                               "GameData/Shaders/SkyPortal.fs");
    if (m_skyPortalShader.id == 0) {
        OZ_WARN("SkyPortal: shader failed to load - SURF_PORTAL faces will not draw");
        return false;
    }
    m_skyPortalViewportLoc = GetShaderLocation(m_skyPortalShader, "uViewport");
    return true;
}

void OzoneLoader::EnsureFaceFlagCache() const {
    using namespace oz::surface;
    if (m_faceFlagCache >= 0) return;

    int bits = 0;
    m_portalIndices.clear();
    for (int i = 0; i < (int)m_renderables.size(); ++i) {
        const OzoneRenderable& r = m_renderables[(size_t)i];
        if (!r.loaded) continue;
        const bool proxy = (r.surfaceFlags & SURF_COLLISION_PROXY) != 0;
        const bool heightmap = r.typeId == (int)OzonePrimitiveType::HEIGHTMAP;
        bool carriesPortal = false;
        for (int f = 0; f < FACE_COUNT; ++f) {
            const SurfaceProps& p = r.surface.Resolve((SurfaceFace)f);
            if (p.Has(SURF_PORTAL)) { bits |= 1; carriesPortal = true; }
            // The glow/backdrop passes skip proxies and heightmaps; mirror that
            // so their cached answer can never enable a pass that draws nothing.
            if (!proxy && !heightmap) {
                if (p.Has(SURF_GLOW) && !p.Has(SURF_INVISIBLE)) bits |= 2;
                if (p.Has(SURF_FAKEBACKDROP) && !p.Has(SURF_INVISIBLE)) bits |= 4;
            }
        }
        // Only brushes the PORTAL PASS would actually draw belong in the
        // visibility list: a proxy is drawn by no pass, so counting one would
        // force the offscreen sky render for geometry that is never sampled.
        if (carriesPortal && !proxy && !heightmap) m_portalIndices.push_back(i);
    }
    m_faceFlagCache = bits;
}

bool OzoneLoader::HasSkyPortalFaces() const {
    EnsureFaceFlagCache();
    return (m_faceFlagCache & 1) != 0;
}

bool OzoneLoader::HasGlowFaces() const {
    EnsureFaceFlagCache();
    return (m_faceFlagCache & 2) != 0;
}

bool OzoneLoader::HasBackdropFaces() const {
    EnsureFaceFlagCache();
    return (m_faceFlagCache & 4) != 0;
}

void OzoneLoader::DrawSkyPortals(Camera3D& camera, Texture2D skyView, int vpW, int vpH) {
    using namespace oz::surface;   // FACE_COUNT / SurfaceFace, as in HasSkyPortalFaces
    (void)camera;   // geometry is positioned by RenderableModelMatrix; the VP comes from rlgl
    if (skyView.id == 0 || vpW <= 0 || vpH <= 0) return;
    if (!EnsureSkyPortalShader()) return;

    if (m_skyPortalViewportLoc >= 0) {
        const float vp[2] = {(float)vpW, (float)vpH};
        SetShaderValue(m_skyPortalShader, m_skyPortalViewportLoc, vp, SHADER_UNIFORM_VEC2);
    }

    for (auto& r : m_renderables) {
        if (!r.loaded) continue;
        if (r.surfaceFlags & SURF_COLLISION_PROXY) continue;
        if (r.typeId == (int)OzonePrimitiveType::HEIGHTMAP) continue;

        bool any = false;
        for (int f = 0; f < FACE_COUNT && !any; f++) {
            if (FaceBelongsToPass((SurfaceFace)f, r.surface.Resolve((SurfaceFace)f),
                                  SurfacePass::SkyPortalOnly)) any = true;
        }
        if (!any) continue;

        if (!r.faceMeshesBuilt) BuildFaceMeshes(r);

        const Matrix mdl = RenderableModelMatrix(r);
        Material mat = r.model.materials[0];
        // Material holds a POINTER to its maps array, shared with the model, so
        // the sky view must be saved/restored around the draw - the same rule
        // DrawSurface follows for per-face textures.
        MaterialMap* diff = &mat.maps[MATERIAL_MAP_DIFFUSE];
        const MaterialMap saved = *diff;
        diff->texture = skyView;
        mat.shader = m_skyPortalShader;

        for (int f = 0; f < FACE_COUNT; f++) {
            if (!FaceBelongsToPass((SurfaceFace)f, r.surface.Resolve((SurfaceFace)f),
                                   SurfacePass::SkyPortalOnly)) continue;
            if (r.faceMesh[f].vaoId == 0) continue;
            // Opaque and depth-tested: the portal writes depth so later passes
            // (glow, pawns, view-model) sort against it correctly.
            DrawMesh(r.faceMesh[f], mat, mdl);
        }

        *diff = saved;
    }
}

// Route a renderable through the right path. Callers use this instead of
// DrawModel so the fast path and the surface path cannot drift apart.
static inline void DrawRenderable(OzoneRenderable& r) {
    if (r.typeId == (int)OzonePrimitiveType::HEIGHTMAP) return;  // handled by caller
    if (r.surface.NeedsPerFaceDraw()) {
        OzoneLoader::Instance().DrawSurface(r);
        return;
    }
    OZ_PROFILE_COUNT("brush.fast");
    OZ_PROFILE_COUNT("draw.calls");
    OZ_PROFILE_COUNT("draw.faces");
    // DrawModelEx composes scale * rotate * translate, the same matrix
    // RenderableModelMatrix builds for the surface path. This used to be
    // DrawModel(model, position, scale, WHITE), which has NO rotation term, so a
    // rotated brush with no surface decoration rendered axis-aligned while the
    // editor picked and drew its faces rotated.
    DrawModelEx(r.model, r.position, {0.0f, 1.0f, 0.0f}, r.rotation * RAD2DEG,
                {r.scale, r.scale, r.scale}, WHITE);
}

// ---------------------------------------------------------------------------
// DrawBlendedFaces — transparent geometry, after everything opaque.
//
// TRANSLUCENT/ALPHABLEND faces call rlDisableDepthMask (a glass pane must not
// occlude what is behind it), which means they do not record their own depth.
// Drawn in the opaque pass they were therefore order-dependent: any opaque brush
// at a higher renderable index passed the depth test and painted straight over
// the water. Sorting far-to-near also matters BETWEEN blended faces, since a
// nearer pane must blend over a farther one.
//
// Sorting is per renderable (by its world AABB centre), not per face: blended
// content is a handful of waterfalls/pools, and a brush's six faces are
// contiguous in space.
// ---------------------------------------------------------------------------
void OzoneLoader::DrawBlendedFaces(Camera3D& camera, const std::vector<int>& visible) {
    OZ_PROFILE_SCOPE("ozone.blended");
    using namespace oz::surface;
    // The surface shader is what carries the blend state. Without it the opaque
    // pass fell back to DrawModelEx, which drew the WHOLE brush - so drawing it
    // again here would double it. Flat shading (editor Unlit) takes that same
    // fallback above, so it must skip this pass for the same reason.
    if (!oz::SurfaceMaterial::Instance().Ready() || m_flatShading) return;

    // Reused member container (m_blendScratch), not a fresh vector per frame.
    std::vector<VisibleItem>& items = m_blendScratch;
    items.clear();
    for (int idx : visible) {
        if (idx < 0 || idx >= (int)m_renderables.size()) continue;
        OzoneRenderable& r = m_renderables[(size_t)idx];
        // Heightmaps have no surface block; they are never blended.
        if (r.typeId == (int)OzonePrimitiveType::HEIGHTMAP) continue;
        bool any = false;
        for (int f = 0; f < FACE_COUNT && !any; f++)
            any = FaceBelongsToPass((SurfaceFace)f, r.surface.Resolve((SurfaceFace)f),
                                    SurfacePass::BlendedOnly);
        if (!any) continue;
        const float cx = (r.bounds.min.x + r.bounds.max.x) * 0.5f;
        const float cy = (r.bounds.min.y + r.bounds.max.y) * 0.5f;
        const float cz = (r.bounds.min.z + r.bounds.max.z) * 0.5f;
        const float dx = cx - camera.position.x;
        const float dy = cy - camera.position.y;
        const float dz = cz - camera.position.z;
        items.push_back({dx * dx + dy * dy + dz * dz, idx});
    }
    std::sort(items.begin(), items.end(),
              [](const VisibleItem& a, const VisibleItem& b) { return a.dist2 > b.dist2; });
    for (const VisibleItem& it : items)
        DrawSurface(m_renderables[(size_t)it.index], SurfacePass::BlendedOnly);
}

// ---------------------------------------------------------------------------
// Per-frame visibility: the frustum is built ONCE and shared.
//
// The client needs it before the sky-portal view is rendered (that has to
// happen before BeginTextureMode, i.e. before any world pass), and the world
// pass needs the same planes. Two BuildFrustum calls per frame was harmless but
// made "which frustum does this gate use" ambiguous; this owns it.
//
// SetCullAspect() invalidates: the planes were built for the old aspect, and a
// split pane must not inherit the previous pane's frustum.
// ---------------------------------------------------------------------------
void OzoneLoader::BeginFrame(const Camera3D& camera) {
    BuildFrustum(camera, m_framePlanes, m_cullAspect);
    m_frameCamera = camera;
    m_frameFrustumValid = true;
}

namespace {
// Exact compare: a camera that moved even slightly invalidates the planes.
// Cheaper than rebuilding them, and only ever one call site uses the answer.
bool SameCamera(const Camera3D& a, const Camera3D& b) {
    return a.position.x == b.position.x && a.position.y == b.position.y &&
           a.position.z == b.position.z && a.target.x == b.target.x &&
           a.target.y == b.target.y && a.target.z == b.target.z &&
           a.up.x == b.up.x && a.up.y == b.up.y && a.up.z == b.up.z &&
           a.fovy == b.fovy && a.projection == b.projection;
}
} // namespace

bool OzoneLoader::AnyPortalFaceVisible() const {
    EnsureFaceFlagCache();
    if (m_portalIndices.empty()) return false;
    // No frustum yet (a caller that skipped BeginFrame): fail open. The pass is
    // correct either way; only its cost changes.
    if (!m_frameFrustumValid) return true;

    for (int idx : m_portalIndices) {
        if (idx < 0 || idx >= (int)m_renderables.size()) continue;
        const OzoneRenderable& r = m_renderables[(size_t)idx];
        if (!r.loaded) continue;
        if (!r.hasBounds) return true;   // cannot test it -> assume visible
        const BoundingBox& b = r.bounds;
        // Degenerate bounds (a zero-thickness plane/brush) are never a reliable
        // cull box anywhere else in this file, so they are not one here either.
        const bool degenerate = !(b.min.x < b.max.x || b.min.y < b.max.y ||
                                  b.min.z < b.max.z);
        if (degenerate) return true;
        if (AabbInFrustum(m_framePlanes, b)) return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// Draw — all renderables (backward compat, used by editor)
// ---------------------------------------------------------------------------
void OzoneLoader::Draw(Camera3D& camera, bool cullBackfaces) {
    BindLightmap();   // the editor draws through here, the client through DrawWorldGeometry
    // Establish the frame's culling intent explicitly rather than inheriting it
    // from whatever ran before. See the declaration in OzOzoneLoader.hpp for why
    // the editor passes this in instead of the skybox block setting it.
    oz::SetBackfaceCulling(cullBackfaces);

    // Always rebuild here: the editor calls this once PER PANE with its own
    // camera and aspect, so a cached frustum could belong to the previous pane.
    BeginFrame(camera);
    const FrustumPlane* planes = m_framePlanes;
    std::vector<int>& visible = m_visibleScratch;
    {
        OZ_PROFILE_SCOPE("ozone.cull");
        visible.clear();
        visible.reserve(m_renderables.size());
        for (int i = 0; i < (int)m_renderables.size(); i++) {
            OzoneRenderable& r = m_renderables[(size_t)i];
            if (!r.loaded) continue;
            // Generated collision proxies are invisible unless the editor has
            // explicitly asked for them - otherwise a single AutoConvex pass would
            // bury the level in a wall of grey boxes.
            if ((r.surfaceFlags & SURF_COLLISION_PROXY) && !m_drawCollisionProxies) continue;
            if (oz::diag::PerfOn("cull") && r.hasBounds &&
                (r.bounds.min.x < r.bounds.max.x ||
                 r.bounds.min.y < r.bounds.max.y ||
                 r.bounds.min.z < r.bounds.max.z) &&
                !AabbInFrustum(planes, r.bounds)) continue;
            visible.push_back(i);
        }
    }
    OZ_PROFILE_ADD("brush.total", visible.size());
    {
        OZ_PROFILE_SCOPE("ozone.draw");
        for (int i : visible) {
            OzoneRenderable& r = m_renderables[(size_t)i];
            if (r.typeId == (int)OzonePrimitiveType::HEIGHTMAP && m_hmReady) {
                OZ_PROFILE_COUNT("draw.calls");
                OZ_PROFILE_COUNT("draw.faces");
                DrawModelEx(m_hmModel, m_hmPosition, (Vector3){0,1,0}, 0,
                            (Vector3){m_hmScale, m_hmScale, m_hmScale}, WHITE);
            } else {
                DrawRenderable(r);
            }
        }
    }
    // Transparent faces are NOT drawn here: the caller runs DrawBlendedGeometry
    // after its props and pawns, exactly like the client.
}

void OzoneLoader::DrawBlendedGeometry(Camera3D& camera) {
    DrawBlendedFaces(camera, m_visibleScratch);
}

// ---------------------------------------------------------------------------
// DrawWorldGeometry - the main world pass. Facets that belong to another pass
// (backdrops) are excluded per-FACE inside DrawSurface, not per-brush here: a
// brush-wide skip on the derived mirror was invisible to a per-face backdrop, so
// such a face was drawn by BOTH this pass and the sky pass.
void OzoneLoader::DrawWorldGeometry(Camera3D& camera) {
    // Reuse the frustum the client built before the sky-portal decision, so the
    // gate and this pass cannot disagree. Rebuild when a caller did not set one,
    // or when the camera moved since (SameCamera).
    if (!m_frameFrustumValid || !SameCamera(m_frameCamera, camera)) BeginFrame(camera);
    const FrustumPlane* planes = m_framePlanes;
    BindLightmap();
    // No zone-based PVS here. A zone is an OPEN gameplay volume (sky, water,
    // reverb, gravity, CRT), not a closed occlusion cell, and it routinely
    // overlaps other zones. Culling "renderables whose centre is inside an
    // inactive zone" made the shrine and the river vanish from the bridge and
    // every other landmark disappear as soon as its local volume stopped
    // containing the camera - a regression that grew with the number of zones
    // in a world. Visibility is decided by the frustum below plus the explicit
    // SURF_OCCLUDER planes; anything beyond that needs real portal adjacency,
    // which zones do not carry.

    // Portal-plane occluders, collected ONCE (not per renderable): each is a
    // plane {normal, centre} in engine space. A `pln` carries its authored
    // normal/position; any other occluder falls back to its thinnest AABB axis.
    // The container is a member reused every frame (see m_occluderScratch).
    std::vector<OccluderPlane>& occluders = m_occluderScratch;
    occluders.clear();
    for (auto& o : m_renderables) {
        if (!o.loaded) continue;
        // HasAnywhere, not def.flags: the flag is per FACE in the dialog, and a
        // per-face Occluder was silently inert because only the brush-wide
        // default was consulted (the same omission SURF_QUANTUM had).
        if (!o.surface.HasAnywhere((uint32_t)SURF_OCCLUDER)) continue;
        OccluderPlane oc;
        oc.centre = { (o.bounds.min.x+o.bounds.max.x)*0.5f,
                      (o.bounds.min.y+o.bounds.max.y)*0.5f,
                      (o.bounds.min.z+o.bounds.max.z)*0.5f };
        if (o.typeId == (int)OzonePrimitiveType::PLANE) {
            oc.normal = {o.planeNX, o.planeNY, o.planeNZ};
        } else {
            float ex = o.bounds.max.x - o.bounds.min.x;
            float ey = o.bounds.max.y - o.bounds.min.y;
            float ez = o.bounds.max.z - o.bounds.min.z;
            oc.normal = {0,1,0};
            if (ex <= ey && ex <= ez) oc.normal = {1,0,0};
            else if (ez <= ex && ez <= ey) oc.normal = {0,0,1};
        }
        occluders.push_back(oc);
    }

    // ONE visibility test, used by both passes: the blended pass must see exactly
    // the renderables the opaque pass would have, or a pane of glass could vanish
    // depending on which loop it landed in.
    auto isVisible = [&](const OzoneRenderable& r) -> bool {
        if (!r.loaded) return false;
        // Collision proxies are never drawn in-game, whatever the editor toggle
        // says: they exist to stop the player falling through a prop.
        if (r.surfaceFlags & SURF_COLLISION_PROXY) return false;
        // Quantum obstacle: hidden exactly while it is being LOOKED AT. The
        // decision is not made here - `quantumHidden` is written once per frame by
        // Core.hpp's UpdateQuantumObstacles from the same AabbInFrustum call the
        // cull below would use, so this pass, the collision side-list and the
        // editor can never disagree about which state the brush is in.
        if (r.quantumHidden) return false;
        if (oz::diag::PerfOn("cull") && r.hasBounds &&
            (r.bounds.min.x < r.bounds.max.x ||
             r.bounds.min.y < r.bounds.max.y ||
             r.bounds.min.z < r.bounds.max.z) &&
            !AabbInFrustum(planes, r.bounds)) {
            return false;
        }
        // Occlusion: a renderable on the far side of any occluder plane is skipped.
        if (!occluders.empty()) {
            Vector3 rc = { (r.bounds.min.x+r.bounds.max.x)*0.5f,
                           (r.bounds.min.y+r.bounds.max.y)*0.5f,
                           (r.bounds.min.z+r.bounds.max.z)*0.5f };
            for (auto& oc : occluders) {
                float dCam = (camera.position.x-oc.centre.x)*oc.normal.x +
                             (camera.position.y-oc.centre.y)*oc.normal.y +
                             (camera.position.z-oc.centre.z)*oc.normal.z;
                float dR   = (rc.x-oc.centre.x)*oc.normal.x +
                             (rc.y-oc.centre.y)*oc.normal.y +
                             (rc.z-oc.centre.z)*oc.normal.z;
                if (dCam * dR < 0) return false;
            }
        }
        return true;
    };

    std::vector<int>& visible = m_visibleScratch;
    {
        OZ_PROFILE_SCOPE("ozone.cull");
        visible.clear();
        visible.reserve(m_renderables.size());
        for (int i = 0; i < (int)m_renderables.size(); i++)
            if (isVisible(m_renderables[(size_t)i])) visible.push_back(i);
    }
    OZ_PROFILE_ADD("brush.total", visible.size());

    {
        OZ_PROFILE_SCOPE("ozone.draw");
        for (int i : visible) {
            OzoneRenderable& r = m_renderables[(size_t)i];
            if (r.typeId == (int)OzonePrimitiveType::HEIGHTMAP && m_hmReady) {
                OZ_PROFILE_COUNT("draw.calls");
                OZ_PROFILE_COUNT("draw.faces");
                DrawModelEx(m_hmModel, m_hmPosition, (Vector3){0,1,0}, 0,
                            (Vector3){m_hmScale, m_hmScale, m_hmScale}, WHITE);
            } else {
                DrawRenderable(r);
            }
        }
    }
    // Glass, water and portal veils are NOT drawn here. They write no depth, so a
    // static mesh drawn later would paint over a veil standing in front of it. The
    // caller runs DrawBlendedGeometry once every opaque thing is in the depth buffer.
}

// ---------------------------------------------------------------------------
// ComputeCollisionAABB Ã¢â‚¬â€ generate world-space AABB from primitive params
// ---------------------------------------------------------------------------
void OzoneLoader::ComputeCollisionAABB(int type, const std::vector<float>& args,
                                       Vector3 position, BoundingBox& out) {
    out = {{0,0,0},{0,0,0}};
    switch ((OzonePrimitiveType)type) {
        case OzonePrimitiveType::BOX: {
            float w = (args.size() > 3) ? args[3] : 2.0f;
            float h = (args.size() > 4) ? args[4] : 2.0f;
            float d = (args.size() > 5) ? args[5] : 2.0f;
            out.min = {position.x - w/2, position.y - h/2, position.z - d/2};
            out.max = {position.x + w/2, position.y + h/2, position.z + d/2};
            break;
        }
        case OzonePrimitiveType::CYLINDER: {
            float rTop = (args.size() > 3) ? args[3] : 1.0f;
            float rBot = (args.size() > 4) ? args[4] : 1.0f;
            float h    = (args.size() > 5) ? args[5] : 2.0f;
            float maxR = (rTop > rBot) ? rTop : rBot;
            // `cz` is the TOP: the mesh spans [cz - h, cz]. This used to be
            // centre-based (position.y +/- h/2), which disagreed with the mesh
            // and with collision - three different stories for one brush.
            out.min = {position.x - maxR, position.y - h, position.z - maxR};
            out.max = {position.x + maxR, position.y,     position.z + maxR};
            break;
        }
        case OzonePrimitiveType::SPHERE: {
            float r = (args.size() > 3) ? args[3] : 1.0f;
            out.min = {position.x - r, position.y - r, position.z - r};
            out.max = {position.x + r, position.y + r, position.z + r};
            break;
        }
        case OzonePrimitiveType::PYRAMID: {
            float w = (args.size() > 3) ? args[3] : 2.0f;
            float d = (args.size() > 4) ? args[4] : 2.0f;
            float h = (args.size() > 5) ? args[5] : 2.0f;
            // Same top convention as the cylinder.
            out.min = {position.x - w/2, position.y - h, position.z - d/2};
            out.max = {position.x + w/2, position.y,     position.z + d/2};
            break;
        }
        case OzonePrimitiveType::PLANE: {
            // Oriented 10x10 quad: `n . x = dist`, so the AABB is the corner
            // spread of the rotated quad rather than a fixed horizontal slab.
            float nx   = (args.size() > 3) ? args[3] : 0.0f;
            float ny   = (args.size() > 4) ? args[4] : 1.0f;
            float nz   = (args.size() > 5) ? args[5] : 0.0f;
            float dist = (args.size() > 6) ? args[6] : 0.0f;
            // Same ozone -> engine swap BuildFromPrimitive applies.
            float enx = nx, eny = nz, enz = ny;
            float len = sqrtf(enx*enx + eny*eny + enz*enz);
            if (len < 1e-6f) { enx = 0.0f; eny = 1.0f; enz = 0.0f; len = 1.0f; }
            enx /= len; eny /= len; enz /= len;

            constexpr float kHalf = 5.0f;          // half of the 10x10 patch
            // Two tangents spanning the quad, then the four corners.
            float ux, uy, uz;
            if (fabsf(eny) > 0.99f) { ux = 1; uy = 0; uz = 0; } else { ux = 0; uy = 1; uz = 0; }
            float ax = uy*enz - uz*eny, ay = uz*enx - ux*enz, az = ux*eny - uy*enx;
            float al = sqrtf(ax*ax + ay*ay + az*az);
            if (al < 1e-6f) { ax = 1; ay = 0; az = 0; al = 1; }
            ax /= al; ay /= al; az /= al;
            const float vx = eny*az - enz*ay, vy = enz*ax - enx*az, vz = enx*ay - eny*ax;

            const float cx = position.x + enx * dist;
            const float cy = position.y + eny * dist;
            const float cz = position.z + enz * dist;
            float extX = kHalf * (fabsf(ax) + fabsf(vx));
            float extY = kHalf * (fabsf(ay) + fabsf(vy));
            float extZ = kHalf * (fabsf(az) + fabsf(vz));
            // A flat quad has no volume on one axis, which CSG cannot overlap;
            // the collision pass inflates that axis, and bounds only needs to
            // describe it.
            out.min = {cx - extX, cy - extY, cz - extZ};
            out.max = {cx + extX, cy + extY, cz + extZ};
            break;
        }
        default:
            break;
    }
}

// ---------------------------------------------------------------------------
// RebuildCollisionVolumes Ã¢â‚¬â€ iterate renderables and generate AABBs
// ---------------------------------------------------------------------------
void OzoneLoader::RebuildCollisionVolumes() {
    m_collisionVolumes.clear();
    // Rebuilt here, together with the volumes, so the side-list can never describe
    // a previous world or a brush that a History undo removed.
    m_dynamicCollision.Clear();
    m_quantumIndices.clear();

    // Phase 1: collect all brush AABBs with their CSG operations
    CsgProcessor csg;
    for (size_t ri = 0; ri < m_renderables.size(); ++ri) {
        auto& r = m_renderables[ri];
        if (!r.loaded) continue;
        // Quantum state is re-derived every rebuild: a brush edited from quantum to
        // solid (or back) must not keep the previous run's flags.
        r.isQuantum = false;
        r.quantumHidden = false;
        // A skybox is a hollow room, not a solid. Feeding it to CSG would put an
        // invisible wall around the player and, worse, any `sub` against it would
        // carve away the sky. Render-only by construction.
        //
        // This is a SPECIAL CASE of SURF_NO_BSP_CUTS, which the parser forces on
        // every skybox (OzoneParser.cpp) - but the type check runs first, so the
        // flag was never what kept a skybox out of the collision world. The docs
        // claimed the flag did. It did not, and the flag had no other consumer at
        // all, so it round-tripped through every .ozone doing nothing.
        if (r.typeId == (int)OzonePrimitiveType::SKYBOX) continue;
        // Skip entity types Ã¢â‚¬â€ handled by PawnSystem
        if (r.typeId == (int)OzonePrimitiveType::ENTITY_PLAYERSTART ||
            r.typeId == (int)OzonePrimitiveType::ENTITY_PICKUP    ||
            r.typeId == (int)OzonePrimitiveType::ENTITY_ZONE      ||
            r.typeId == (int)OzonePrimitiveType::ENTITY_NPC       ||
            r.typeId == (int)OzonePrimitiveType::ENTITY_LIGHT)
            continue;

        // Heightmap: emit an AABB covering the full terrain extent.
        // Per-cell collision is handled by SampleHeightmapY ground clamp.
        if (r.typeId == (int)OzonePrimitiveType::HEIGHTMAP && m_hmReady) {
            CsgBrush brush;
            brush.minX = m_hmPosition.x - m_hmSize.x * m_hmScale * 0.5f;
            brush.minY = m_hmPosition.y;
            brush.minZ = m_hmPosition.z - m_hmSize.z * m_hmScale * 0.5f;
            brush.maxX = m_hmPosition.x + m_hmSize.x * m_hmScale * 0.5f;
            brush.maxY = m_hmPosition.y + m_hmSize.y * m_hmScale;
            brush.maxZ = m_hmPosition.z + m_hmSize.z * m_hmScale * 0.5f;
            brush.op   = CsgOp::SOLID;
            csg.Apply(brush);
            continue;
        }

        // Conservative rotation-aware AABB. Collision is AABB-only, so a rotated
        // brush cannot be exact; using the UNROTATED mesh box let the ends of a
        // rotated beam stick out of their own collision. RotatedAabbY is the
        // tightest box containing the rotated shape, and mirrors the composition
        // RenderableModelMatrix applies at draw time.
        const BoundingBox mb = GetMeshBoundingBox(r.model.meshes[0]);
        const AabbBox local{mb.min.x, mb.min.y, mb.min.z, mb.max.x, mb.max.y, mb.max.z};
        const AabbBox world = RotatedAabbY(local, r.rotation,
                                           r.position.x, r.position.y, r.position.z,
                                           r.scale);
        CsgBrush brush;
        brush.minX = world.minX;
        brush.minY = world.minY;
        brush.minZ = world.minZ;
        brush.maxX = world.maxX;
        brush.maxY = world.maxY;
        brush.maxZ = world.maxZ;
        // Zero-thickness geometry cannot overlap in CSG — inflate slightly so
        // SUB/INTERSECT against it still produces a volume. Applied to EVERY
        // axis, not just Y: a horizontal plane slab needed the Y inflation, and
        // an oriented `pln` (which can be vertical) needs X or Z.
        if (brush.maxX - brush.minX < 0.02f) { brush.minX -= 0.05f; brush.maxX += 0.05f; }
        if (brush.maxY - brush.minY < 0.02f) { brush.minY -= 0.05f; brush.maxY += 0.05f; }
        if (brush.maxZ - brush.minZ < 0.02f) { brush.minZ -= 0.05f; brush.maxZ += 0.05f; }

        // --- Quantum obstacles (Phase 7.2) ---------------------------------
        // A quantum brush goes to the DYNAMIC side-list, never to CSG. That is not
        // an optimisation: the static collision world is a CSG *output* whose
        // volumes carry no brush identity (Subtract replaces one solid with up to
        // six, MergePass swap-removes), so "remove the volumes that came from
        // brush N" cannot be expressed. The side-list is the supported mechanism,
        // and it means SURF_QUANTUM alone is enough - the author does not also need
        // SURF_NO_BSP_CUTS, which would be an invisible trap (forget it and the
        // brush is a permanently solid wall whose quantum flag does nothing).
        //
        // HasAnywhere, not def.flags: collision is per brush, so a flag set on one
        // face has to count for the whole brush or the mechanic is untrustworthy.
        if (r.surface.HasAnywhere((uint32_t)oz::surface::SURF_QUANTUM)) {
            r.isQuantum = true;
            oz::physics::DynamicBlocker b;
            b.minX = brush.minX; b.minY = brush.minY; b.minZ = brush.minZ;
            b.maxX = brush.maxX; b.maxY = brush.maxY; b.maxZ = brush.maxZ;
            b.enabled = true;
            b.ownerId = (int)ri;
            m_dynamicCollision.Add(b);
            m_quantumIndices.push_back((int)ri);
            continue;
        }

        // SURF_NO_BSP_CUTS, made real: opt a brush out of collision entirely.
        // Cosmetic-only geometry (a trigger volume's visual, a skybox authored as a
        // plain box, a decorative wall the player should pass through) previously
        // had no way to say so - the collision world is AABB-only and every loaded
        // brush was a solid unless it was an entity. Checked AFTER the quantum
        // branch above, which must reach the side-list regardless of this flag.
        if (r.surface.def.flags & (uint32_t)oz::surface::SURF_NO_BSP_CUTS) continue;

        brush.op   = (CsgOp)r.csgOp;
        csg.Apply(brush);
    }

    // Overflow protection: merge adjacent coplanar AABBs
    int merges = csg.MergePass();
    if (merges > 0) {
        OZ_INFO("CSG: merged %d adjacent volumes (count: %d Ã¢â€ â€™ %d)",
                merges, csg.Count() + merges, csg.Count());
    }

    // Phase 2: convert CSG-processed volumes to collision volumes
    std::vector<CsgProcessor::Volume> vols;
    csg.GetVolumes(vols);
    m_collisionVolumes.reserve(vols.size());
    for (auto& v : vols) {
        OzoneCollisionVolume cv;
        cv.aabb.min = {v.minX, v.minY, v.minZ};
        cv.aabb.max = {v.maxX, v.maxY, v.maxZ};
        cv.typeId = 0;
        if (m_hmReady) {
            float hmMinX = m_hmPosition.x - m_hmSize.x * m_hmScale * 0.5f;
            float hmMinZ = m_hmPosition.z - m_hmSize.z * m_hmScale * 0.5f;
            float hmMaxX = m_hmPosition.x + m_hmSize.x * m_hmScale * 0.5f;
            float hmMaxY = m_hmPosition.y + m_hmSize.y * m_hmScale;
            float hmMaxZ = m_hmPosition.z + m_hmSize.z * m_hmScale * 0.5f;
            const float eps = 0.01f;
            if (fabsf(v.minX - hmMinX) < eps && fabsf(v.minY - m_hmPosition.y) < eps &&
                fabsf(v.minZ - hmMinZ) < eps && fabsf(v.maxX - hmMaxX) < eps &&
                fabsf(v.maxY - hmMaxY) < eps && fabsf(v.maxZ - hmMaxZ) < eps)
                cv.isHeightmap = true;
        }
        m_collisionVolumes.push_back(cv);
    }

    // Phase 2b: copy texture settings from renderables to collision volumes.
    //
    // ONLY valid when the two lists are in one-to-one correspondence. The comment
    // used to say "when the counts match (no CSG merging occurred)" and then never
    // checked that — it only bounded the write with `rCount < volumes.size()`, which
    // prevents an out-of-bounds write but not a MIS-MAPPED one.
    //
    // m_collisionVolumes is the CSG OUTPUT, and CSG does not preserve index order:
    //   * Subtract replaces one solid with up to 6 parts (OzBsp.cpp:127-133), so the
    //     list GROWS and every later solid keeps its index while the count shifts.
    //   * Intersect calls RemoveAt for a non-overlapping solid (:150), and RemoveAt is
    //     SWAP-WITH-LAST (:44) — so an unrelated solid is moved into the freed slot
    //     and the last one disappears.
    //   * MergePass merges adjacent boxes (:223/:239/:255), again via RemoveAt.
    // So once anything but plain `add` brushes is present, output index k bears no
    // relation to input index k, and the copy puts one brush's UVs onto a different
    // brush's collision box.
    //
    // Count equality is a heuristic, not a proof: CSG can split one solid and drop
    // another in the same rebuild and land back on the input count. It is adopted
    // anyway because it is exactly what the comment already claimed, it is exact for
    // every world built only from `add` brushes, and it fails to the SAFE side
    // (engine defaults) rather than the dangerous one (another brush's texture).
    // Carrying a source index through CsgProcessor would be exact but is a larger
    // change than the consumers justify: the only reader of these fields is the
    // editor's props-panel size/UV fallback, which is itself keyed on a selection
    // index rather than a volume index.
    //
    // Also surface the CSG overflow count here: a non-zero value means a `sub`
    // brush stopped carving part-way, which is invisible from the render mesh
    // alone. The budget is per BRUSH, so this is not "the world has too many
    // solids" - it is one brush whose carve was abandoned.
    if (csg.overflow_count() > 0) {
        OZ_WARN("CSG: %d brush(es) hit the %d-volume per-brush carve budget and "
                "stopped early - geometry you intended to cut is still solid",
                csg.overflow_count(), CsgProcessor::MAX_SPLITS);
    }

    // Quantum obstacles are NOT in the CSG output by construction, so say how many
    // were moved to the dynamic side-list. Without this a world whose SURF_QUANTUM
    // brushes were all skipped (typo'd flag, wrong brush type) looks identical to
    // one that has none, and the only symptom is "the mechanic does nothing".
    if (!m_quantumIndices.empty()) {
        OZ_INFO("Quantum obstacles: %d brush(es) registered in the dynamic side-list",
                (int)m_quantumIndices.size());
    }
    m_lastCsgOverflow = csg.overflow_count();

    {
        int renderableBrushCount = 0;
        for (auto& r : m_renderables) {
            if (!r.loaded) continue;
            if (r.typeId == (int)OzonePrimitiveType::ENTITY_PLAYERSTART ||
                r.typeId == (int)OzonePrimitiveType::ENTITY_PICKUP    ||
                r.typeId == (int)OzonePrimitiveType::ENTITY_ZONE      ||
                r.typeId == (int)OzonePrimitiveType::ENTITY_NPC       ||
                r.typeId == (int)OzonePrimitiveType::ENTITY_LIGHT     ||
                r.typeId == (int)OzonePrimitiveType::HEIGHTMAP)
                continue;
            renderableBrushCount++;
        }

        const bool oneToOne = (renderableBrushCount == (int)m_collisionVolumes.size());
        if (!oneToOne && renderableBrushCount > 0) {
            OZ_INFO("CSG: %d brush renderables produced %d collision volumes — "
                    "skipping texture copy (index spaces no longer correspond)",
                    renderableBrushCount, (int)m_collisionVolumes.size());
        }

        if (oneToOne) {
            int rCount = 0;
            for (auto& r : m_renderables) {
                if (!r.loaded) continue;
                if (r.typeId == (int)OzonePrimitiveType::ENTITY_PLAYERSTART ||
                    r.typeId == (int)OzonePrimitiveType::ENTITY_PICKUP    ||
                    r.typeId == (int)OzonePrimitiveType::ENTITY_ZONE      ||
                    r.typeId == (int)OzonePrimitiveType::ENTITY_NPC       ||
                    r.typeId == (int)OzonePrimitiveType::ENTITY_LIGHT     ||
                    r.typeId == (int)OzonePrimitiveType::HEIGHTMAP)
                    continue;
                m_collisionVolumes[rCount].texScaleU  = r.texScaleU;
                m_collisionVolumes[rCount].texScaleV  = r.texScaleV;
                m_collisionVolumes[rCount].texOffsetU = r.texOffsetU;
                m_collisionVolumes[rCount].texOffsetV = r.texOffsetV;
                m_collisionVolumes[rCount].texSlot     = r.texSlot;
                m_collisionVolumes[rCount].texPath     = r.texPath;
                rCount++;
            }
        }
    }

    // Phase 3: rebuild spatial partition from processed volumes
    std::vector<WorldChunkManager::Volume> wcVols;
    wcVols.reserve(vols.size());
    for (auto& v : vols)
        wcVols.push_back({v.minX, v.minY, v.minZ, v.maxX, v.maxY, v.maxZ});
    m_chunkManager.Build(wcVols);
}

// ---------------------------------------------------------------------------
// AddBrushRenderable â€” editor helper to make a new brush visible
// ---------------------------------------------------------------------------
int OzoneLoader::AddBrushRenderable(int primType, const Vector3& pos,
                                    const Vector3& size, float rot,
                                    float scale, int csgOp, int surfaceFlags,
                                    float cylRTop, float cylRBot, int cylSlices) {
    Model mdl = {0};
    float builtCylRTop = 0.0f, builtCylRBot = 0.0f;
    int   builtCylSlices = 0;
    // Bake the ghost scale into the geometry and store scale = 1. The exporter
    // writes a box's size from the mesh bbox * r->scale, but a cylinder's
    // authored radii straight from cylRTop/RBot - so a non-baked scale made a
    // placed cylinder thinner after save/reload than it was in the editor.
    const float fit = (scale > 0.0001f) ? scale : 1.0f;
    switch (primType) {
        case 0: mdl = BuildBox(size.x * fit, size.y * fit, size.z * fit); break;
        case 1: {
            // size is a DIAMETER x height x depth; BuildCylinder wants RADII.
            // Passing the raw size made a placed cylinder twice the ghost's
            // width, with its height used as a radius.
            const float diameter = fmaxf(size.x, size.z) * fit;
            builtCylRTop = (cylRTop > 0.0f) ? cylRTop * fit : diameter * 0.5f;
            builtCylRBot = (cylRBot > 0.0f) ? cylRBot * fit : builtCylRTop;
            builtCylSlices = (cylSlices > 0) ? cylSlices : 16;
            mdl = BuildCylinder(builtCylRTop, builtCylRBot, size.y * fit, builtCylSlices);
            break;
        }
        case 2: {
            // size is a DIAMETER; BuildSphere wants a RADIUS.
            const float diameter = fmaxf(size.x, fmaxf(size.y, size.z)) * fit;
            mdl = BuildSphere(diameter * 0.5f, 16);
            break;
        }
        case 3: mdl = BuildPyramid(size.x * fit, size.z * fit, size.y * fit); break;
        case 4: mdl = BuildPlane(0, 1, 0, 0); break;
        case 5: {
            // Flat platform heightmap (no file paths needed for editor preview)
            int gw = 9, gh = 9;
            std::vector<float> h(gw * gh, 0.5f);
            float cx = size.x / (float)(gw - 1);
            float cz = size.z / (float)(gh - 1);
            mdl = BuildHeightmapMesh(h, gw, gh, cx, cz, size.y);
            if (mdl.meshCount > 0)
                ApplyTex(mdl, Texture2D{0}, DARKGRAY);
            break;
        }
        default: return -1;
    }
    if (mdl.meshes == nullptr) return -1;

    OzoneRenderable r;
    r.typeId = primType;
    r.scale = 1.0f;   // `fit` is already baked into the geometry above
    // Store rotation in radians (matches file-loaded renderables); the editor
    // passes degrees from its UI fields.
    r.rotation = rot * DEG2RAD;

    // `pos` is the desired WORLD CENTRE. Cylinder/pyramid meshes span [-h, 0],
    // so assigning pos directly put them half a height below the ghost they
    // were placed from. Derive the renderable position from the mesh's own
    // local centre (rotated into world space) instead.
    {
        r.model = mdl;
        const BoundingBox mb = GetMeshBoundingBox(mdl.meshes[0]);
        const float lcx = (mb.min.x + mb.max.x) * 0.5f * r.scale;
        const float lcy = (mb.min.y + mb.max.y) * 0.5f * r.scale;
        const float lcz = (mb.min.z + mb.max.z) * 0.5f * r.scale;
        const float c = cosf(r.rotation), s = sinf(r.rotation);
        r.position = { pos.x - (lcx * c + lcz * s),
                       pos.y - lcy,
                       pos.z - (-lcx * s + lcz * c) };
    }

    if (primType == 1) {
        r.cylRTop = builtCylRTop;
        r.cylRBot = builtCylRBot;
        r.cylSlices = builtCylSlices;
    }
    r.loaded = true;
    r.csgOp = csgOp;
    // Write the OWNER, then derive the legacy mirror from it. Assigning
    // r.surfaceFlags directly (as this used to) left surface.def.flags at 0, so
    // the two fields disagreed — the one invariant every other writer in this
    // file maintains. For a collision proxy that meant the exporter compared 0
    // against 16 and wrote a literal `flags=0`, i.e. a proxy that collided but was
    // then drawn in game on the next reload.
    r.surface.def.flags = (uint32_t)surfaceFlags;
    CommitRenderable(r);
    m_renderables.push_back(r);
    return (int)m_renderables.size() - 1;
}

// ---------------------------------------------------------------------------
// AppendAutoConvexCollision - voxelise a mesh into convex collision boxes.
//
// The engine's collision world is AABB-only (CsgProcessor, see OzBsp.hpp), so a
// placed Mesh.Static prop has no collision whatsoever and the player walks
// through it. Each generated box is appended as a real SURF_COLLISION_PROXY
// brush so it exports to the .ozone as a plain `add box ... flags=N` line and
// survives a save/load round trip - the proxies are authored data, not a
// derived cache that would be lost on the next edit.
//
// Everything is built up front and only committed once the whole set is known
// to fit inside `maxBoxes`: a half-appended hull would leave a gap the player
// can fall through, which is exactly the bug this feature exists to fix.
// ---------------------------------------------------------------------------
int OzoneLoader::AppendAutoConvexCollision(const float* verts, int vertFloatCount,
                                           float cellSize, int maxBoxes,
                                           AutoConvexFail* failOut) {
    AutoConvexParams params;
    params.cellSize = cellSize;
    params.maxBoxes = maxBoxes;

    std::vector<ConvexBox> boxes;
    AutoConvexFail fail = AutoConvexFail::NONE;
    int n = AutoConvex_Build(verts, vertFloatCount, params, boxes, &fail);
    if (failOut) *failOut = fail;
    if (n <= 0) {
        // Say WHICH failure it was. The editor used to attribute every one of
        // these to the box budget, so a grid/geometry problem sent the author
        // hunting for a budget they were nowhere near.
        OZ_WARN("AutoConvex: refused (cell %.2f, budget %d): %s",
                cellSize, maxBoxes, AutoConvexFailName(fail));
        return 0;
    }

    std::vector<int> added;
    added.reserve((size_t)n);
    for (int i = 0; i < n; i++) {
        const ConvexBox& b = boxes[i];
        Vector3 size = {b.maxX - b.minX, b.maxY - b.minY, b.maxZ - b.minZ};
        Vector3 center = {(b.minX + b.maxX) * 0.5f,
                          (b.minY + b.maxY) * 0.5f,
                          (b.minZ + b.maxZ) * 0.5f};
        // SOLID (not ADD): a proxy is a plain solid volume, and SOLID is what
        // CsgProcessor treats as additive - see CsgOp in OzBsp.hpp.
        const int idx = AddBrushRenderable((int)OzonePrimitiveType::BOX, center, size,
                                           0.0f, 1.0f, (int)CsgOp::SOLID, SURF_COLLISION_PROXY);
        if (idx < 0) {
            // ALL-OR-NOTHING, the same contract maxBoxes already keeps: a hull
            // with a missing box is a hole the player falls through, which is
            // worse than no hull at all (the author can see "refused" and react;
            // a hole only shows up in play). Roll back what this call appended -
            // newest first, so each index is still valid when it is removed.
            for (auto it = added.rbegin(); it != added.rend(); ++it) RemoveRenderable(*it);
            OZ_WARN("AutoConvex: proxy %d of %d was rejected by AddBrushRenderable - "
                    "rolled back all %zu appended, nothing kept", i + 1, n, added.size());
            if (failOut) *failOut = AutoConvexFail::APPEND_FAILED;
            return 0;
        }
        added.push_back(idx);
    }
    const int appended = (int)added.size();

    RebuildCollisionVolumes();

    OZ_INFO("AutoConvex: appended %d collision proxies (%zu total renderables)",
            appended, m_renderables.size());
    return appended;
}

// ---------------------------------------------------------------------------
// ApplyRenderableUV -- modify texture UV tiling/offset on a renderable's mesh
// The transform is: new_u = uvBaseU * su + ou, new_v = uvBaseV * sv + ov
// Always recomputed from OzoneRenderable::uvBase, the pristine texcoords the
// primitive generator produced. Deriving from the base rather than trying to
// invert the previous transform is what makes repeated Apply non-compounding.
// ---------------------------------------------------------------------------
void OzoneLoader::ApplyRenderableUV(int idx, float su, float sv, float ou, float ov) {
    OzoneRenderable* r = Get(idx);
    if (!r || !r->loaded || r->model.meshCount == 0) return;
    Mesh& mesh = r->model.meshes[0];
    if (!mesh.texcoords) return;

    const size_t need = (size_t)mesh.vertexCount * 2;
    if (r->uvBase.size() != need) {
        r->uvBase.assign(mesh.texcoords, mesh.texcoords + need);
    }

    oz::surface::ApplyUVTransform(r->uvBase.data(), mesh.vertexCount,
                                  su, sv, ou, ov, mesh.texcoords);

    // Store new params
    r->texScaleU = su;
    r->texScaleV = sv;
    r->texOffsetU = ou;
    r->texOffsetV = ov;

    // Upload updated UVs to GPU (attribute index 1 = texcoords)
    UpdateMeshBuffer(mesh, 1, mesh.texcoords,
                     mesh.vertexCount * 2 * (int)sizeof(float), 0);

    // A per-face brush is drawn from its face sub-meshes, which carry their OWN
    // texcoord arrays. Without this the model's UVs below would be updated and
    // the geometry actually on screen would not - a brush-wide UV edit from the
    // Properties panel would look like it did nothing.
    if (r->surface.NeedsPerFaceDraw()) RebuildSurfaceMeshes(idx);
}

// ---------------------------------------------------------------------------
// ApplyRenderableTexture -- load a custom texture from a file path and apply
// it to the renderable's model material. Replaces any tileset or previous
// custom texture. Stores the path on the renderable for persistence.
// Returns true if the texture was loaded and applied successfully.
// ---------------------------------------------------------------------------
Texture2D OzoneLoader::GetCachedWorldTexture(const std::string& resolvedPath) {
    if (resolvedPath.empty()) return Texture2D{0};
    auto it = m_faceTexCache.find(resolvedPath);
    if (it != m_faceTexCache.end()) return it->second;
    Texture2D tex = LoadTextureWithFallback(resolvedPath.c_str());
    if (tex.id == 0) {
        OZ_WARN("Surface: texture '%s' failed to load", resolvedPath.c_str());
        m_faceTexCache[resolvedPath] = Texture2D{0};   // cache the miss: one warning, not one per use
        return Texture2D{0};
    }
    m_faceTexCache[resolvedPath] = tex;
    return tex;
}

Texture2D OzoneLoader::ResolveFaceTextureHandle(const oz::surface::SurfaceProps& p) {
    const oz::surface::FaceTextureRef ref = oz::surface::ResolveFaceTexture(p);

    if (!ref.path.empty()) {
        // The SAME resolver brush `texPath=` uses (repo-relative, world-relative
        // and absolute all handled), so a face texture behaves identically
        // wherever it was authored. A second copy of this rule would drift.
        const std::string tp = ResolveWorldAssetPath(ref.path, m_worldDir, m_worldDir);
        return GetCachedWorldTexture(tp);
    }

    if (ref.slot > 0) return GetTilesetTex(ref.slot);
    return Texture2D{0};
}

Texture2D OzoneLoader::ResolveFaceTextureHandle(OzoneRenderable& r, int face) {
    using namespace oz::surface;
    if (face < 0 || face >= FACE_COUNT) return Texture2D{0};
    if (r.faceTexCached[face]) return r.faceTexHandle[face];

    const Texture2D tex = ResolveFaceTextureHandle(r.surface.Resolve((SurfaceFace)face));
    r.faceTexHandle[face] = tex;
    r.faceTexCached[face] = true;
    return tex;
}

bool OzoneLoader::ApplyRenderableTexture(int idx, const char* path) {    OzoneRenderable* r = Get(idx);
    if (!r || !r->loaded || r->model.meshCount == 0) return false;

    // Borrow from the shared world-texture cache (it owns the handle; do NOT
    // UnloadTexture it here or on Unload — the cache frees each path once).
    Texture2D tex = GetCachedWorldTexture(path ? path : "");
    if (tex.id == 0) return false;

    r->customTex = tex;   // borrowed, not owned
    r->texSlot = 0; // custom texture overrides tileset

    // surface.def is the OWNER of a brush's texture path; r->texPath is a derived
    // view of it (DeriveLegacySurfaceMirror). Writing only the mirror left the
    // owner empty, so the next DeriveLegacyRenderable - which runs on ANY surface
    // edit - overwrote the mirror back to "" and the next export lost `texPath=`.
    // Write the owner and re-derive, exactly like every other writer.
    //
    // No mesh rebuild here on purpose: a texture is bound per draw, not baked into
    // the mesh, and setting a non-default path makes NeedsPerFaceDraw() true so
    // the lazy draw path builds the sub-meshes if they do not exist yet.
    r->surface.def.texPath = path ? path : "";
    CommitRenderable(*r);

    r->model.materials[0].maps[MATERIAL_MAP_DIFFUSE].texture = tex;
    if (GetLitFogShader().id > 0)
        r->model.materials[0].shader = GetLitFogShader();

    OZ_INFO("Applied custom texture to renderable %d: %s", idx, path);
    return true;
}

// Absolute, forward-slashed, lower-cased: the form two producers of the same
// file (the watcher's event and a stored load path) can be compared in. Same
// rule as HotReload.cpp's NormalPath - the only platform AngelEd builds for has
// a case-insensitive filesystem.
static std::string NormalizedTexturePath(const std::string& p) {
    std::error_code ec;
    const fs::path abs = fs::absolute(fs::path(p), ec);
    std::string s = (ec ? fs::path(p) : abs).lexically_normal().string();
    for (auto& c : s) {
        if (c == '\\') c = '/';
        c = (char)::tolower((unsigned char)c);
    }
    return s;
}

bool OzoneLoader::ReloadTextureFile(const std::string& path) {
    if (path.empty()) return false;
    const std::string norm = NormalizedTexturePath(path);
    bool changed = false;

    // Tileset entry (world/oztex/tileset/*.png): reload in place. A failed load
    // (the file is mid-write) keeps the old handle rather than blanking the world.
    for (size_t i = 0; i < m_tilesetTex.size() && i < m_tilesetPaths.size(); i++) {
        if (NormalizedTexturePath(m_tilesetPaths[i]) != norm) continue;
        Texture2D fresh = LoadTextureWithFallback(m_tilesetPaths[i].c_str());
        if (fresh.id == 0) continue;
        if (m_tilesetTex[i].id) UnloadTexture(m_tilesetTex[i]);
        m_tilesetTex[i] = fresh;
        changed = true;
    }

    // Explicit-path textures (brush texPath=, per-face tex=) are owned by the
    // shared cache. Drop the entry; the re-bind pass below re-resolves it, and
    // that resolution reloads the file from disk.
    for (auto it = m_faceTexCache.begin(); it != m_faceTexCache.end(); ) {
        if (NormalizedTexturePath(it->first) != norm) { ++it; continue; }
        if (it->second.id) UnloadTexture(it->second);
        it = m_faceTexCache.erase(it);
        changed = true;
    }

    if (!changed) return false;

    // Re-bind every derived view. The per-face handles are cached BY VALUE, so a
    // reloaded handle leaves them pointing at the old GL id; clearing the flag
    // makes the draw resolve them again. A brush-wide custom texture is re-applied
    // through the one function that set it, and a tileset brush gets its slot
    // re-applied to the model material.
    for (int i = 0; i < (int)m_renderables.size(); i++) {
        OzoneRenderable& r = m_renderables[i];
        if (!r.loaded) continue;
        for (int f = 0; f < oz::surface::FACE_COUNT; f++) r.faceTexCached[f] = false;
        if (r.customTex.id != 0) {
            if (!r.surface.def.texPath.empty())
                ApplyRenderableTexture(i, r.surface.def.texPath.c_str());
            else
                r.customTex = Texture2D{0};
        } else if (r.texSlot > 0) {
            ApplyTexSlotToModel(r.model, r.texSlot);
        }
    }

    OZ_INFO("OzoneLoader: hot-reloaded texture '%s'", path.c_str());
    return true;
}

// ---------------------------------------------------------------------------
// Per-face surface meshes
//
// A brush mesh is one raylib Mesh, but surface properties (unlit, masked,
// translucent, glow, pan, per-face texture) are SHADER UNIFORMS, and a uniform
// is per draw call. So a brush with any per-face difference has to be drawn as up
// to six DrawMesh calls, one per face, each with its own uniforms.
//
// Triangles are bucketed by the dominant axis of their normal, which works for
// every primitive generator (box, cylinder, sphere, pyramid, plane) instead of
// depending on raylib's internal face ordering.
//
// The sub-meshes are built lazily and cached on the renderable: an undecorated
// brush never pays for the split, and there is no per-frame cost either way.
// ---------------------------------------------------------------------------
static void BuildFaceMeshes(OzoneRenderable& r) {
    if (r.faceMeshesBuilt) return;
    r.faceMeshesBuilt = true;
    if (!r.loaded || r.model.meshCount <= 0) return;

    Mesh& src = r.model.meshes[0];
    if (!src.vertices || !src.indices || src.vertexCount <= 0) return;

    for (int f = 0; f < oz::surface::FACE_COUNT; f++)
        r.faceMesh[f] = Mesh{0};

    // First pass: which triangles belong to which face.
    std::vector<unsigned short> tris[oz::surface::FACE_COUNT];
    for (int t = 0; t < src.triangleCount; t++) {
        unsigned short i0 = src.indices[t * 3 + 0];
        unsigned short i1 = src.indices[t * 3 + 1];
        unsigned short i2 = src.indices[t * 3 + 2];
        if ((int)i0 >= src.vertexCount || (int)i1 >= src.vertexCount ||
            (int)i2 >= src.vertexCount) continue;
        const float* a = src.vertices + (size_t)i0 * 3;
        const float* b = src.vertices + (size_t)i1 * 3;
        const float* c = src.vertices + (size_t)i2 * 3;
        const float e1x = b[0] - a[0], e1y = b[1] - a[1], e1z = b[2] - a[2];
        const float e2x = c[0] - a[0], e2y = c[1] - a[1], e2z = c[2] - a[2];
        // Unnormalised cross product: only the direction matters for bucketing.
        const float nx = e1y * e2z - e1z * e2y;
        const float ny = e1z * e2x - e1x * e2z;
        const float nz = e1x * e2y - e1y * e2x;
        const int face = (int)oz::surface::FaceFromNormal(nx, ny, nz);
        if (face < 0 || face >= oz::surface::FACE_COUNT) continue;
        tris[face].push_back(i0);
        tris[face].push_back(i1);
        tris[face].push_back(i2);
    }

    // Second pass: one Mesh per face.
    //
    // Each sub-mesh ALIASES the source's vertices/normals/colors while UploadMesh
    // reads them and uploads its own VBO copies, but it OWNS its index buffer and
    // its texcoords: a face's UV scale/offset is its own, so the six faces cannot
    // share one texcoord array the way they used to.
    //
    // The borrowed aliases are DROPPED before the Mesh is stored. That is the
    // whole point: UnloadMesh frees EVERY CPU array a Mesh points at, so a stored
    // alias makes the four teardown paths (RebuildSurfaceMeshes,
    // RemoveRenderable, UpdateBrushRenderable, Unload) free arrays that
    // UnloadModel is about to free again. That double free silently corrupted the
    // heap, and it did not surface until the next world load - OzoneLoader::Unload()
    // is where the damage was detected, inside ClearScene(), BEFORE the new
    // world's "OZONE format:" log line. So the level you opened was never the
    // level at fault: any world with a surface-flagged brush (SURF_FAKEBACKDROP
    // backdrops in particular) poisons the heap, and the NEXT world you open dies
    // in ClearScene.
    //
    // The same rule is why the fresh texcoords are RL_MALLOC'd rather than
    // pointed at r.uvBase: a borrowed base would be freed by UnloadMesh and then
    // freed again when the vector dies. Nulling the remaining pointers is safe
    // because nothing reads a face sub-mesh's CPU arrays: the only consumer is
    // DrawMesh, which draws from the VBO ids UploadMesh set.
    const size_t uvCount = (size_t)src.vertexCount * 2;
    if (r.uvBase.size() != uvCount && src.texcoords)
        r.uvBase.assign(src.texcoords, src.texcoords + uvCount);
    const float* uvBase = (r.uvBase.size() == uvCount) ? r.uvBase.data() : nullptr;

    for (int f = 0; f < oz::surface::FACE_COUNT; f++) {
        const size_t n = tris[f].size();
        if (n < 3) continue;   // primitive has no geometry on this axis
        Mesh m = {0};
        m.vertexCount = src.vertexCount;
        m.triangleCount = (int)(n / 3);
        m.vertices = src.vertices;
        m.normals = src.normals;
        m.colors = src.colors;
        m.indices = (unsigned short*)RL_MALLOC(n * sizeof(unsigned short));
        if (!m.indices) continue;
        memcpy(m.indices, tris[f].data(), n * sizeof(unsigned short));

        m.texcoords = (float*)RL_MALLOC(uvCount * sizeof(float));
        if (!m.texcoords) { RL_FREE(m.indices); m.indices = nullptr; continue; }
        const oz::surface::SurfaceProps& fp =
            r.surface.Resolve((oz::surface::SurfaceFace)f);
        if (uvBase) {
            oz::surface::ApplyUVTransform(uvBase, src.vertexCount,
                                          fp.uvScaleU, fp.uvScaleV,
                                          fp.uvOffsetU, fp.uvOffsetV, m.texcoords);
        } else if (src.texcoords) {
            // NEVER zero the UVs. A face whose texcoords are all (0,0) samples a
            // single texel, so it renders as a flat slab of that texture's corner -
            // visually indistinguishable from "untextured white", and impossible to
            // diagnose from the frame. This is the only place a surface-flagged
            // brush gets its UVs, so it must always copy something real.
            memcpy(m.texcoords, src.texcoords, uvCount * sizeof(float));
        } else {
            memset(m.texcoords, 0, uvCount * sizeof(float));
            OZ_WARN("Surface: brush at (%.1f, %.1f, %.1f) has no texcoords at all; "
                    "face %d will render flat", r.position.x, r.position.y,
                    r.position.z, f);
        }

        UploadMesh(&m, false);
        // Keep indices + texcoords (both owned here); drop the three borrowed.
        m.vertices = nullptr;
        m.normals = nullptr;
        m.colors = nullptr;
        r.faceMesh[f] = m;
    }
}

void OzoneLoader::RebuildSurfaceMeshes(int idx) {
    OzoneRenderable* r = Get(idx);
    if (!r) return;
    for (int f = 0; f < oz::surface::FACE_COUNT; f++) {
        if (r->faceMesh[f].vaoId > 0) UnloadMesh(r->faceMesh[f]);
        r->faceMesh[f] = Mesh{0};
    }
    r->faceMeshesBuilt = false;
    if (r->surface.NeedsPerFaceDraw()) BuildFaceMeshes(*r);
}

void OzoneLoader::SetRenderableFace(int idx, oz::surface::SurfaceFace face,
                                    const oz::surface::SurfaceProps& p) {
    OzoneRenderable* r = Get(idx);
    if (!r) return;
    if (face == oz::surface::FACE_NONE) r->surface.def = p;
    else                                r->surface.SetFace(face, p);
    // Every derived view, not just surfaceFlags: ExportToOzone emits the
    // brush-wide UV fields from r->texScaleU/V and suppresses `surfTex=` when
    // r->texPath is non-empty, so re-deriving the flag bit alone would discard a
    // brush-wide texture or UV edit on save. See DeriveLegacySurfaceMirror.
    CommitRenderable(*r);
    // Brush-wide U/V scale and offset live in surface.def but the MESH texcoords
    // are what actually get sampled, so a brush-wide UV edit has to be pushed into
    // the mesh too. Per-face UV is handled by RebuildSurfaceMeshes: each face
    // sub-mesh owns its own texcoord array and BuildFaceMeshes applies that face's
    // resolved uvScale/uvOffset to it.
    if (face == oz::surface::FACE_NONE) {
        const oz::surface::SurfaceProps& d = r->surface.def;
        ApplyRenderableUV(idx, d.uvScaleU, d.uvScaleV, d.uvOffsetU, d.uvOffsetV);
    }
    RebuildSurfaceMeshes(idx);
}

void OzoneLoader::ResetRenderableSurface(int idx) {
    OzoneRenderable* r = Get(idx);
    if (!r) return;
    r->surface.ResetToDefault();
    CommitRenderable(*r);
    RebuildSurfaceMeshes(idx);
}

// Reset the BRUSH-WIDE default, leaving per-face overrides alone.
//
// BrushSurface::ResetToDefault deliberately KEEPS def - it means "push the
// brush default onto every face", not "wipe the brush". So the editor's brush-wide
// Reset cannot reuse ResetRenderableSurface; it needs this.
void OzoneLoader::ResetRenderableSurfaceDefault(int idx) {
    OzoneRenderable* r = Get(idx);
    if (!r) return;
    r->surface.def = oz::surface::SurfaceProps{};
    CommitRenderable(*r);
    // def's UVs are back at 1/0, so re-tile the mesh from the pristine snapshot.
    ApplyRenderableUV(idx, 1.0f, 1.0f, 0.0f, 0.0f);
    RebuildSurfaceMeshes(idx);
}

// ---------------------------------------------------------------------------
// RemoveRenderable -- remove a brush renderable at the given index.
// Unloads the model and custom texture, then erases from the list.
// ---------------------------------------------------------------------------
void OzoneLoader::RemoveRenderable(int idx) {
    OzoneRenderable* r = Get(idx);
    if (!r) return;
    for (int f = 0; f < oz::surface::FACE_COUNT; f++) {
        // The face sub-meshes own their own index buffers, so UnloadModel (which
        // only knows about r->model) never freed them: a leak on every surface-
        // flagged brush deletion, and a dangling vaoId if the indices were reused.
        if (r->faceMesh[f].vaoId > 0) UnloadMesh(r->faceMesh[f]);
        r->faceMesh[f] = Mesh{0};
    }
    r->faceMeshesBuilt = false;
    // r->customTex is a BORROWED handle owned by m_faceTexCache; Unload() frees
    // the cache once. Unloading it here would free a texture other renderables
    // still point at.
    if (r->loaded) UnloadModel(r->model);
    m_renderables.erase(m_renderables.begin() + idx);
    InvalidateFaceFlagCache();
}

// ---------------------------------------------------------------------------
// UpdateBrushRenderable -- regenerate a brush renderable's mesh from new
// position, size, and rotation. Preserves texture slot, custom texture,
// and UV transform. Called from the editor Properties panel when the user
// applies changes.
// ---------------------------------------------------------------------------
void OzoneLoader::UpdateBrushRenderable(int idx, const Vector3& pos, const Vector3& size, float rot) {
    OzoneRenderable* r = Get(idx);
    if (!r || !r->loaded) return;
    if (r->typeId < 0 || r->typeId > 4) return; // only primitive types 0..4
    if (r->model.meshCount <= 0) return;

    // Save texture state to re-apply on the new mesh
    int oldTexSlot = r->texSlot;
    Texture2D oldCustomTex = r->customTex;
    float oldSu = r->texScaleU;
    float oldSv = r->texScaleV;
    float oldOu = r->texOffsetU;
    float oldOv = r->texOffsetV;

    // `size` is in WORLD units (the Properties panel shows mesh bounds * scale).
    // Keep the old world diameter before the model is replaced, so a tapered
    // cylinder can be resized without losing its taper.
    BoundingBox oldMb = GetMeshBoundingBox(r->model.meshes[0]);
    const float oldScale = (r->scale > 0.0001f) ? r->scale : 1.0f;
    const float oldDiameter = fmaxf(oldMb.max.x - oldMb.min.x,
                                    oldMb.max.z - oldMb.min.z) * oldScale;

    Model newModel = {0};
    float newCylRTop = r->cylRTop;
    float newCylRBot = r->cylRBot;
    int   newCylSlices = r->cylSlices;
    switch (r->typeId) {
        case 0: newModel = BuildBox(size.x, size.y, size.z); break;
        case 1: {
            // BuildCylinder takes RADII; the panel edits DIAMETERS. Passing the
            // raw size made radius = diameter and height = diameter, so any
            // Properties Apply on a cylinder exploded/sheared it. Scale the
            // stored taper uniformly from the old world diameter instead of
            // flattening it to one radius.
            const float newDiameter = fmaxf(size.x, size.z);
            const float ratio = (oldDiameter > 1e-4f) ? (newDiameter / oldDiameter) : 1.0f;
            // Stored radii are LOCAL; the rebuilt mesh is baked at scale 1, so
            // convert them to world radii first or a previously scaled brush
            // comes back smaller by that factor.
            const float oldWorldTop = (r->cylRTop > 1e-4f)
                                          ? r->cylRTop * oldScale
                                          : oldDiameter * 0.5f;
            const float oldWorldBot = (r->cylRBot > 1e-4f)
                                          ? r->cylRBot * oldScale
                                          : oldWorldTop;
            newCylRTop = oldWorldTop * ratio;
            newCylRBot = oldWorldBot * ratio;
            newCylSlices = (r->cylSlices > 0) ? r->cylSlices : 16;
            newModel = BuildCylinder(newCylRTop, newCylRBot, size.y, newCylSlices);
            break;
        }
        case 2: {
            // BuildSphere takes a RADIUS; the panel edits a DIAMETER.
            const float diameter = fmaxf(size.x, fmaxf(size.y, size.z));
            newModel = BuildSphere(diameter * 0.5f, 16);
            break;
        }
        case 3: newModel = BuildPyramid(size.x, size.z, size.y); break;
        case 4: newModel = BuildPlane(r->planeNX, r->planeNY, r->planeNZ, r->planeDist); break;
    }
    if (newModel.meshCount == 0) return;

    // The rebuilt geometry already encodes the requested world size; a leftover
    // r->scale would apply it a second time. The plane ignores `size` (its shape
    // is normal + distance), so it keeps whatever scale it had.
    if (r->typeId != 4) r->scale = 1.0f;
    if (r->typeId == 1) {
        r->cylRTop = newCylRTop;
        r->cylRBot = newCylRBot;
        r->cylSlices = newCylSlices;
    }

    // Re-apply tileset texture (only if no custom texture overrides it)
    if (oldCustomTex.id > 0) {
        newModel.materials[0].maps[MATERIAL_MAP_DIFFUSE].texture = oldCustomTex;
        if (GetLitFogShader().id > 0)
            newModel.materials[0].shader = GetLitFogShader();
    } else if (oldTexSlot > 0) {
        ApplyTexSlotToModel(newModel, oldTexSlot);
    }

    // Replace old model. The fresh mesh's texcoords are PRISTINE (they carry
    // only the generator's baked tiling), so drop the stale snapshot and let
    // ApplyRenderableUV - the single owner of uvBase - re-take it and re-apply
    // the brush-wide transform. Applying the old transform inline here and then
    // snapshotting would make the snapshot capture ALREADY-transformed UVs and
    // every later edit would compound on top of it.
    UnloadModel(r->model);
    r->model = newModel;
    r->uvBase.clear();
    // Face sub-meshes were built from the previous vertex streams and must go.
    for (int f = 0; f < oz::surface::FACE_COUNT; f++) {
        if (r->faceMesh[f].vaoId > 0) UnloadMesh(r->faceMesh[f]);
        r->faceMesh[f] = Mesh{0};
    }
    r->faceMeshesBuilt = false;

    if (r->model.meshCount > 0 && r->model.meshes[0].texcoords) {
        ApplyRenderableUV(idx, oldSu, oldSv, oldOu, oldOv);
    } else if (r->surface.NeedsPerFaceDraw()) {
        BuildFaceMeshes(*r);
    }

    // Update transform
    r->position = pos;
    r->rotation = rot * DEG2RAD; // caller passes degrees; store radians
    CommitRenderable(*r);
}

void OzoneLoader::SetWorldAmbient(float r, float g, float b, float a) {
    m_worldAmbient[0] = r;
    m_worldAmbient[1] = g;
    m_worldAmbient[2] = b;
    m_worldAmbient[3] = a;
}

void OzoneLoader::SetWorldFog(const float color[3], float start, float end,
                              float density, float intensity) {
    // --- player fog tuning ---------------------------------------------------
    // Applied HERE because this is the single store every fog path writes
    // through: level defaults, skyzone on_enter/on_exit, script set_fog /
    // restore_fog and the volumetric env-zone path all end up in this function,
    // and the three shader programs read the values back out of it (LitFog and
    // Wind each frame, SurfaceMaterial via SetFog). Applying an override at the
    // four call sites instead is how the ambient/fog asymmetry bug happened.
    //
    // g_fogDensityScale always applies (it is a "how thick is the haze" knob
    // that composes with the level). g_fogOverride replaces the AUTHORED values,
    // so a level's fog is only discarded when the player asked for that.
    float c[3] = { m_worldFogColor[0], m_worldFogColor[1], m_worldFogColor[2] };
    if (color) { c[0] = color[0]; c[1] = color[1]; c[2] = color[2]; }
    if (g_fogOverride) {
        start   = g_fogStart;
        end     = g_fogEnd;
        density = g_fogDensity;
        c[0] = g_fogColorR / 255.0f;
        c[1] = g_fogColorG / 255.0f;
        c[2] = g_fogColorB / 255.0f;
    }
    density *= g_fogDensityScale;

    m_worldFogColor[0] = c[0];
    m_worldFogColor[1] = c[1];
    m_worldFogColor[2] = c[2];
    m_worldFogStart = start;
    m_worldFogEnd = end;
    m_worldFogDensity = density;
    m_worldFogIntensity = intensity;
}

void OzoneLoader::GetWorldFog(float colorOut[3], float& start, float& end,
                              float& density, float& intensity) const {
    if (colorOut) {
        colorOut[0] = m_worldFogColor[0];
        colorOut[1] = m_worldFogColor[1];
        colorOut[2] = m_worldFogColor[2];
    }
    start = m_worldFogStart;
    end = m_worldFogEnd;
    density = m_worldFogDensity;
    intensity = m_worldFogIntensity;
}

// ---------------------------------------------------------------------------
// DrawZoneGeometry - draw renderables with SURF_FAKEBACKDROP flag set
// (with optional bounds filter for backward compat)
//
// SURF_FAKEBACKDROP brushes are 2D painted backdrops, the Ocarina of Time trick:
// they stand in for distant scenery and must be seen at their painted value.
// Through the lit shader they do not get that:
//   litColor = baseColor * (colDiffuse * lightAccum)
//            + baseColor * (ambient / 10) * colDiffuse
// so a panel facing away from the directional sun has colDiffuse ~ 0 and
// collapses to black, which is what turned the fortress perimeter into a void.
//
// THIS FUNCTION USED TO MUTATE THE SHARED LitFog UNIFORMS to force that value
// (set colDiffuse to white and ambient to 5.5, then "restore" it afterwards).
// Three things were wrong with that:
//   * the "restore" put back a hardcoded constant, so every world surface drawn
//     after the sky pass rendered at ambient/10 == 0.1 instead of the world's
//     authored ambient;
//   * the shader carried no idea WHY its uniforms were wrong, so the override
//     leaked into anything else that read them;
//   * a PER-FACE backdrop could not be honoured at all, because the filter read
//     OzoneRenderable::surfaceFlags, which is a derived mirror of surface.def
//     only.
//
// Surface.fs has a full-bright branch for SURF_FAKEBACKDROP whose override lives
// in that draw's own uniforms, so this pass only has to choose a gain and route
// through DrawSurface. See SurfaceMaterial::SetFullBright.
// ---------------------------------------------------------------------------
void OzoneLoader::DrawZoneGeometry(Camera3D& camera, const BoundingBox& zoneBounds) {
    OZ_PROFILE_SCOPE("ozone.backdropPass");
    using namespace oz::surface;
    auto& sm = oz::SurfaceMaterial::Instance();

// 0.55 reproduces the gain the old ambient/10 hack produced (5.5 / 10). A full
    // value of 1.0 renders the painted panels at 100% and blows pale stone out to
    // flat white, so the 0.55 is a deliberate tone curve, not an accident. See
    // oz::surface::kBackdropGain for the full reasoning.
    //
    // The old path also added `baseColor * colDiffuse * lightAccum` on top of that
    // gain, so a backdrop in direct sunlight used to brighten with the sun. It no
    // longer does, on purpose: a painting whose panels brighten independently
    // according to the level's one directional light is not a painting. See the
    // SF_FAKEBACKDROP branch in Surface.fs.
    const float kBackdropPassGain = oz::surface::kBackdropGain;

    if (!HasBackdropFaces()) return;

    // No surface shader: DrawSurface's fallback would DrawModel the whole brush,
    // which for this pass is actually the right thing - a painted backdrop still
    // has to be visible. Reproduces the pre-surface-path behaviour exactly.
    if (!sm.Ready()) {
        for (auto& r : m_renderables) {
            if (!r.loaded) continue;
            if (r.surfaceFlags & SURF_COLLISION_PROXY) continue;
            // Resolve PER FACE. This branch used to read the brush-wide
            // `surfaceFlags` mirror, which derives from surface.def only -- so a
            // per-face backdrop was invisible to it. That mirror read is the
            // exact brush-wide filter the SurfacePass refactor removed; do not
            // reintroduce it. Without a ready SurfaceMaterial there is no
            // per-face draw available, so the whole brush is drawn when ANY face
            // is a backdrop.
            bool backdrop = false;
            for (int f = 0; f < FACE_COUNT; f++) {
                const SurfaceProps& p = r.surface.Resolve((SurfaceFace)f);
                if (p.Has(SURF_FAKEBACKDROP) && !p.Has(SURF_INVISIBLE)) { backdrop = true; break; }
            }
            if (!backdrop) continue;
            // Same transform as the surface path: plain DrawModel has no yaw, so
            // a rotated backdrop snapped axis-aligned without the shader.
            DrawModelEx(r.model, r.position, {0.0f, 1.0f, 0.0f}, r.rotation * RAD2DEG,
                        {r.scale, r.scale, r.scale}, WHITE);
        }
        return;
    }

    sm.SetFullBright(kBackdropPassGain);

    for (auto& r : m_renderables) {
        if (!r.loaded) continue;
        if (r.surfaceFlags & SURF_COLLISION_PROXY) continue;
        if (r.typeId == (int)OzonePrimitiveType::ENTITY_PLAYERSTART ||
            r.typeId == (int)OzonePrimitiveType::ENTITY_PICKUP    ||
            r.typeId == (int)OzonePrimitiveType::ENTITY_ZONE      ||
            r.typeId == (int)OzonePrimitiveType::ENTITY_NPC       ||
            r.typeId == (int)OzonePrimitiveType::ENTITY_LIGHT     ||
            r.typeId == (int)OzonePrimitiveType::HEIGHTMAP)
            continue;

        // Optional bounds filter: skip if the brush AABB doesn't overlap the zone.
        // `r.bounds` is the cached rotation-aware world AABB (UpdateRenderableBounds).
        // This used to call GetMeshBoundingBox - an O(vertices) walk - for every
        // renderable, every frame, in the backdrop pass.
        BoundingBox worldBounds = r.bounds;
        if (!r.hasBounds) {
            const BoundingBox mb = GetMeshBoundingBox(r.model.meshes[0]);
            worldBounds.min = {r.position.x + mb.min.x * r.scale,
                               r.position.y + mb.min.y * r.scale,
                               r.position.z + mb.min.z * r.scale};
            worldBounds.max = {r.position.x + mb.max.x * r.scale,
                               r.position.y + mb.max.y * r.scale,
                               r.position.z + mb.max.z * r.scale};
        }
        if (!CheckCollisionBoxes(worldBounds, zoneBounds)) continue;

        bool drawable = false;
        for (int f = 0; f < FACE_COUNT; f++) {
            const SurfaceProps& p = r.surface.Resolve((SurfaceFace)f);
            if (p.Has(SURF_FAKEBACKDROP) && !p.Has(SURF_INVISIBLE)) { drawable = true; break; }
        }
        if (!drawable) continue;

        DrawSurface(r, SurfacePass::BackdropOnly);
    }

    // Back to 1.0 for whichever pass runs next (the world pass). Restored here
    // rather than only on the early-out above so a level that loses its backdrops
    // cannot leave every following frame's world pass dimmed.
    sm.SetFullBright(oz::surface::kFullBrightGain);
}


// ---------------------------------------------------------------------------
// DrawZoneGeometry - draw all SURF_FAKEBACKDROP brushes (no bounds filter)
// ---------------------------------------------------------------------------
// Delegates to the bounds-filtered overload with a box that always contains the
// backdrop, so the unlit-painted-backdrop handling lives in exactly one place.
// (Two separate loops previously meant the fix had to be duplicated, and this
// overload - the one the renderer actually calls - was missed.)
void OzoneLoader::DrawZoneGeometry(Camera3D& camera) {
    const BoundingBox all = { {-1e9f, -1e9f, -1e9f}, {1e9f, 1e9f, 1e9f} };
    DrawZoneGeometry(camera, all);
}

// ---------------------------------------------------------------------------
// Unload
// ---------------------------------------------------------------------------
void OzoneLoader::Unload() {
    ClearLightmap();
    // The resolved-path cache is world-scoped: a path resolved against the old
    // world dir must not be reused by the next world.
    WorldAssetPathCache().clear();
    m_faceFlagCache = -1;
    for (auto& r : m_renderables) {
        // r.customTex is a BORROWED handle owned by m_faceTexCache (freed below,
        // once per path). Unloading it per renderable double-frees a texture
        // shared by many brushes.
        for (int f = 0; f < oz::surface::FACE_COUNT; f++) {
            if (r.faceMesh[f].vaoId > 0) UnloadMesh(r.faceMesh[f]);
            r.faceMesh[f] = Mesh{0};
        }
        r.faceMeshesBuilt = false;
        // Heightmap model is owned by m_hmModel (unloaded in UnloadHeightmap)
        if (r.loaded && r.typeId != (int)OzonePrimitiveType::HEIGHTMAP)
            UnloadModel(r.model);
    }
    m_renderables.clear();
    m_visibleScratch.clear();   // indices into m_renderables, read again by DrawBlendedGeometry
    m_collisionVolumes.clear();
    m_entities.Clear();
    m_zoneCounters.clear();
    m_worldDir.clear();
    m_lastCsgOverflow = 0;
    // Face textures are referenced by path from surface.def, which the
    // renderables just dropped, so nothing can still be using them.
    for (auto& kv : m_faceTexCache)
        if (kv.second.id > 0) UnloadTexture(kv.second);
    m_faceTexCache.clear();
    // The portal shader is a real GL program; release it with the face meshes.
    // `m_skyPortalShaderTried` must reset too, or a later world in the same
    // process would never retry the load after this unload.
    if (m_skyPortalShader.id > 0) {
        UnloadShader(m_skyPortalShader);
        m_skyPortalShader = Shader{0};
    }
    m_skyPortalViewportLoc = -1;
    m_skyPortalShaderTried = false;
    UnloadHeightmap();
    UnloadTextures();
}

// ---------------------------------------------------------------------------
// Get
// ---------------------------------------------------------------------------
OzoneRenderable* OzoneLoader::Get(int index) {
    if (index < 0 || index >= (int)m_renderables.size()) return nullptr;
    return &m_renderables[index];
}

// The ONE post-write step for a renderable. Four derived states hang off a
// renderable and each used to be a separate "every writer must remember to call
// X" rule (AGENTS.md): the legacy surface mirror (DeriveLegacyRenderable), the
// culling AABB (UpdateRenderableBounds - forget it and culling silently dies),
// the per-face texture handles and the world-wide portal/glow/backdrop flag scan.
// A writer that missed one failed silently (stale texture, a portal that did not
// draw until the next edit). All four are cheap, so every writer refreshes all
// four through here instead of picking.
void OzoneLoader::CommitRenderable(OzoneRenderable& r) {
    DeriveLegacyRenderable(r);
    UpdateRenderableBounds(r);
    InvalidateFaceTexCache(r);
    InvalidateFaceFlagCache();
}

void OzoneLoader::RefreshRenderableBounds(int idx) {
    OzoneRenderable* r = Get(idx);
    if (r) UpdateRenderableBounds(*r);
}

// =============================================================================
// Baked ground lightmap - see World/LightmapBaker.hpp for what the channels mean.
//
// Runtime: the texture lives on a FIXED unit (kLightmapUnit) that nothing else
// uses. raylib's DrawMesh binds only material map slots 0..11 and the batch
// system units 1..4, so a texture bound on 13 stays bound across every draw of
// the frame (and the next ones) and each sampling program just points its
// uLightmap uniform at 13. That is why there is no per-draw bind anywhere.
// =============================================================================
static constexpr int kLightmapUnit = 13;

void OzoneLoader::RegisterLightmapShader(Shader s) {
    if (s.id == 0) return;
    for (const Shader& e : m_lightmapShaders) if (e.id == s.id) return;
    m_lightmapShaders.push_back(s);
}

void OzoneLoader::ApplyLightmapUniforms(Shader s) const {
    if (s.id == 0) return;
    const int on = HasLightmap() ? 1 : 0;
    const int locOn = GetShaderLocation(s, "uHasLightmap");
    static int s_logged = 0;
    if (s_logged < 6 && HasLightmap()) {
        ++s_logged;
        OZ_INFO("Lightmap uniforms on program %u: on=%d tex=%d rect=%d", s.id, locOn,
                GetShaderLocation(s, "uLightmap"), GetShaderLocation(s, "uLightmapRect"));
    }
    if (locOn < 0) return;                               // program does not sample it
    SetShaderValue(s, locOn, &on, SHADER_UNIFORM_INT);
    if (!on) return;
    const LightmapInfo& L = m_lightmapInfo;
    const int unit = kLightmapUnit;
    // OZONE (x, y=north, z=up) -> engine (x, z, y)
    const float rect[4] = {L.x0, L.y0, 1.0f / std::max(L.sizeX, 0.001f), 1.0f / std::max(L.sizeY, 0.001f)};
    const float yr[2] = {L.zMin, std::max(L.zRange, 0.001f)};
    float sun[3] = {L.sun[0], L.sun[2], L.sun[1]};
    const float sl = std::sqrt(sun[0] * sun[0] + sun[1] * sun[1] + sun[2] * sun[2]);
    if (sl > 1e-6f) for (float& v : sun) v /= sl;
    SetShaderValue(s, GetShaderLocation(s, "uLightmap"), &unit, SHADER_UNIFORM_INT);
    SetShaderValue(s, GetShaderLocation(s, "uLightmapRect"), rect, SHADER_UNIFORM_VEC4);
    SetShaderValue(s, GetShaderLocation(s, "uLightmapY"), yr, SHADER_UNIFORM_VEC2);
    SetShaderValue(s, GetShaderLocation(s, "uLightmapSun"), sun, SHADER_UNIFORM_VEC3);
}

void OzoneLoader::BindLightmap() {
    rlActiveTextureSlot(kLightmapUnit);
    if (HasLightmap()) rlEnableTexture(m_lightmapTex.id); else rlDisableTexture();
    rlActiveTextureSlot(0);
    // Uniforms every frame: a handful of glUniform calls per program, and it keeps
    // a Lit/Unlit program swap (SetLitFogShader) or a reloaded shader correct
    // without anyone having to remember to re-apply them.
    ApplyLightmapUniforms(s_litFogShader);
    ApplyLightmapUniforms(oz::SurfaceMaterial::Instance().Get());
    for (const Shader& s : m_lightmapShaders) ApplyLightmapUniforms(s);
}

void OzoneLoader::ClearLightmap() {
    if (m_lightmapTex.id > 0) UnloadTexture(m_lightmapTex);
    m_lightmapTex = Texture2D{};
    m_lightmapInfo = LightmapInfo{};
}

void OzoneLoader::LoadLightmap(const OzonePrimitive& prim, const std::string& gameDataWorldDir,
                               const std::string& worldDir) {
    ClearLightmap();
    if (prim.args.size() < 6) {
        OZ_WARN("OZONE line %d: lightmap needs <png> x0 y0 sizeX sizeY zMin zRange [sunX sunY sunZ]", prim.line);
        return;
    }
    LightmapInfo L;
    L.rel = StripQuotes(prim.entityType);
    L.x0 = prim.args[0]; L.y0 = prim.args[1]; L.sizeX = prim.args[2]; L.sizeY = prim.args[3];
    L.zMin = prim.args[4]; L.zRange = prim.args[5];
    if (prim.args.size() >= 9) { L.sun[0] = prim.args[6]; L.sun[1] = prim.args[7]; L.sun[2] = prim.args[8]; }
    const std::string path = ResolveWorldAssetPath(L.rel, gameDataWorldDir, worldDir);
    Texture2D t = LoadTextureWithFallback(path.c_str());
    if (t.id == 0) {
        OZ_WARN("OZONE: lightmap '%s' not found - rebuild it (AngelEd Tools > Build Lightmap)", L.rel.c_str());
        L.active = false; m_lightmapInfo = L;          // keep the line for export
        return;
    }
    SetTextureFilter(t, TEXTURE_FILTER_BILINEAR);
    SetTextureWrap(t, TEXTURE_WRAP_CLAMP);
    m_lightmapTex = t;
    L.active = true;
    m_lightmapInfo = L;
    OZ_INFO("OZONE: lightmap %s (%dx%d) over %.0f x %.0f", L.rel.c_str(), t.width, t.height, L.sizeX, L.sizeY);
}

std::string OzoneLoader::LightmapLine() const {
    const LightmapInfo& L = m_lightmapInfo;
    if (L.rel.empty()) return "";
    char buf[512];
    snprintf(buf, sizeof(buf), "lightmap %s %.2f %.2f %.2f %.2f %.3f %.3f %.4f %.4f %.4f",
             L.rel.c_str(), L.x0, L.y0, L.sizeX, L.sizeY, L.zMin, L.zRange, L.sun[0], L.sun[1], L.sun[2]);
    return buf;
}

bool OzoneLoader::WriteLightmapLine(const std::string& ozonePath, const std::string& line) {
    std::ifstream in(ozonePath, std::ios::binary);
    if (!in) return false;
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    in.close();
    const std::string eol = (text.find("\r\n") != std::string::npos) ? "\r\n" : "\n";
    std::string out; bool done = false;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t e = text.find('\n', pos);
        std::string ln = text.substr(pos, (e == std::string::npos ? text.size() : e) - pos);
        if (!ln.empty() && ln.back() == '\r') ln.pop_back();
        if (ln.rfind("lightmap ", 0) == 0) { if (!done) { out += line + eol; done = true; } }
        else out += ln + eol;
        if (e == std::string::npos) break;
        pos = e + 1;
    }
    if (!done) {
        // A new line goes at the very end, never next to the heightmap: generated
        // worlds keep their heightmap inside a generator's marked block, which the
        // generator rewrites - a line placed there would vanish on the next run.
        if (!out.empty() && out.compare(out.size() - eol.size(), eol.size(), eol) != 0) out += eol;
        out += "# Baked ground lightmap (AngelEd Tools > Build Lightmap, or Angels95 --bake-lightmap)" + eol;
        out += line + eol;
    }
    std::ofstream o(ozonePath, std::ios::binary | std::ios::trunc);
    if (!o) return false;
    o << out;
    return (bool)o;
}

bool OzoneLoader::BakeLightmap(const std::string& pngPath, const std::string& relPath, float texelSize,
                               std::string* lineOut, std::string* log,
                               const std::function<void(float)>& progress) {
    namespace lm = oz::lightmap;
    auto say = [&](const char* fmt, auto... a) {
        char b[512]; snprintf(b, sizeof(b), fmt, a...);
        OZ_INFO("Lightmap: %s", b);
        if (log) { *log += b; *log += "\n"; }
    };
    if (texelSize <= 0.0f) texelSize = 2.0f;
    std::vector<lm::Tri> tris;
    auto addModel = [&](const Model& m, const Matrix& xf, const std::function<float(int)>& opacityOf, bool ground) {
        for (int mi = 0; mi < m.meshCount; ++mi) {
            const ::Mesh& me = m.meshes[mi];
            if (!me.vertices || me.vertexCount < 3) continue;
            const float op = opacityOf ? opacityOf(mi) : 1.0f;
            if (op <= 0.0f) continue;
            const int triCount = me.indices ? me.triangleCount : me.vertexCount / 3;
            for (int t = 0; t < triCount; ++t) {
                lm::Tri T; T.opacity = op; T.ground = ground;
                float* dst[3] = {T.a, T.b, T.c};
                for (int k = 0; k < 3; ++k) {
                    const int vi = me.indices ? me.indices[t * 3 + k] : t * 3 + k;
                    Vector3 v = {me.vertices[vi * 3], me.vertices[vi * 3 + 1], me.vertices[vi * 3 + 2]};
                    v = Vector3Transform(v, xf);
                    dst[k][0] = v.x; dst[k][1] = v.y; dst[k][2] = v.z;
                }
                tris.push_back(T);
            }
        }
    };
    // brushes: solid, drawn geometry only (no collision proxies, water, glass, backdrops, sky room)
    int nBrush = 0;
    const uint32_t skip = SURF_COLLISION_PROXY | SURF_INVISIBLE | SURF_TRANSLUCENT | SURF_ALPHABLEND |
                          SURF_MODULATED | SURF_FAKEBACKDROP | SURF_PORTAL;
    for (const auto& r : m_renderables) {
        if (!r.loaded || r.typeId == (int)OzonePrimitiveType::HEIGHTMAP || r.typeId == (int)OzonePrimitiveType::SKYBOX) continue;
        if ((uint32_t)r.surfaceFlags & skip) continue;
        const Matrix xf = MatrixMultiply(MatrixMultiply(MatrixMultiply(r.model.transform, MatrixScale(r.scale, r.scale, r.scale)),
                                                        MatrixRotateY(r.rotation)), MatrixTranslate(r.position.x, r.position.y, r.position.z));
        addModel(r.model, xf, nullptr, true); ++nBrush;
    }
    const size_t brushTris = tris.size();
    // placed meshes (trees, cliffs, buildings); cut-out materials cast half shade
    int nMesh = 0;
    for (auto& n : PawnSystem::Instance().GetMeshObjects()) {
        if (!n.mesh) {
            n.mesh = n.skeletal ? oz::MeshCache::Instance().GetSkeletalChecked(n.meshPath, n.texturePath, n.baseDir, true)
                                : oz::MeshCache::Instance().GetStatic(n.meshPath, n.texturePath, n.baseDir, true);
        }
        if (!n.mesh || !n.mesh->Valid()) continue;
        const Model& m = n.mesh->GetModel();
        const Matrix xf = MatrixMultiply(MatrixMultiply(MatrixMultiply(m.transform, MatrixScale(n.scale, n.scale, n.scale)),
                                                        MatrixRotateY(n.yaw * DEG2RAD)), MatrixTranslate(n.position.x, n.position.y, n.position.z));
        const oz::Mesh* mesh = n.mesh.get();
        addModel(m, xf, [&](int mi) {
            const int slot = (m.meshMaterial && mi < m.meshCount) ? m.meshMaterial[mi] : 0;
            return mesh->SlotAlphaCutoff(slot) > 0.0f ? 0.7f : 1.0f;   // leaf cards: dappled, mostly shade
        }, false);
        ++nMesh;
    }
    // terrain
    lm::Heightfield hf;
    std::vector<float> hcopy;
    if (m_hmReady && m_hmGridW > 1 && m_hmGridH > 1 && (int)m_hmHeights.size() >= m_hmGridW * m_hmGridH) {
        hcopy = m_hmHeights;
        hf.h = hcopy.data(); hf.w = m_hmGridW; hf.rows = m_hmGridH;
        hf.cx = m_hmPosition.x; hf.cz = m_hmPosition.z;
        hf.sizeX = m_hmSize.x * m_hmScale; hf.sizeZ = m_hmSize.z * m_hmScale;
        hf.y0 = m_hmPosition.y; hf.ySize = m_hmSize.y * m_hmScale;
    }
    // rectangle: the terrain, else everything that was gathered
    lm::Params P;
    if (hf.valid()) {
        P.x0 = hf.cx - hf.sizeX * 0.5f; P.z0 = hf.cz - hf.sizeZ * 0.5f; P.sizeX = hf.sizeX; P.sizeZ = hf.sizeZ;
    } else if (!tris.empty()) {
        float mnx = 1e30f, mnz = 1e30f, mxx = -1e30f, mxz = -1e30f;
        for (const auto& T : tris) for (const float* v : {T.a, T.b, T.c}) {
            mnx = std::min(mnx, v[0]); mxx = std::max(mxx, v[0]); mnz = std::min(mnz, v[2]); mxz = std::max(mxz, v[2]);
        }
        P.x0 = mnx; P.z0 = mnz; P.sizeX = std::max(1.0f, mxx - mnx); P.sizeZ = std::max(1.0f, mxz - mnz);
    } else {
        say("nothing to bake (no terrain, brushes or meshes)");
        return false;
    }
    P.resX = std::clamp((int)std::lround(P.sizeX / texelSize), 16, 4096);
    P.resZ = std::clamp((int)std::lround(P.sizeZ / texelSize), 16, 4096);
    // sun: the strongest directional light (position = towards the light, see the parser)
    const LightNode* sunL = nullptr;
    for (const auto& L : PawnSystem::Instance().GetLights())
        if (L.type == LitLightType::DIRECTIONAL && (!sunL || L.intensity > sunL->intensity)) sunL = &L;
    for (const auto& L : m_entities.lights)
        if (!sunL && L.type == LitLightType::DIRECTIONAL) sunL = &L;
    Vector3 sd = sunL ? Vector3Subtract(sunL->position, sunL->target) : Vector3{0.4f, 1.0f, 0.3f};
    if (Vector3Length(sd) < 1e-4f) sd = {0, 1, 0};
    sd = Vector3Normalize(sd);
    P.sun[0] = sd.x; P.sun[1] = sd.y; P.sun[2] = sd.z;
    say("baking %dx%d (%.1f u/texel): %d brushes (%zu tris), %d meshes (%zu tris), terrain %s, sun (%.2f %.2f %.2f)",
        P.resX, P.resZ, texelSize, nBrush, brushTris, nMesh, tris.size() - brushTris, hf.valid() ? "yes" : "no", sd.x, sd.y, sd.z);
    const double t0 = GetTime();
    lm::Result R = lm::Bake(hf.valid() ? &hf : nullptr, tris, P, progress);
    Image img = {R.rgba.data(), R.resX, R.resZ, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
    {
        std::error_code ec;
        std::filesystem::create_directories(std::filesystem::path(pngPath).parent_path(), ec);
    }
    if (!ExportImage(img, pngPath.c_str())) { say("could not write %s", pngPath.c_str()); return false; }
    say("done in %.1f s -> %s", GetTime() - t0, pngPath.c_str());
    // adopt it as this world's lightmap (OZONE coordinates)
    LightmapInfo L;
    L.rel = relPath; L.x0 = P.x0; L.y0 = P.z0; L.sizeX = P.sizeX; L.sizeY = P.sizeZ;
    L.zMin = R.yMin; L.zRange = R.yRange;
    L.sun[0] = sd.x; L.sun[1] = sd.z; L.sun[2] = sd.y;
    if (m_lightmapTex.id > 0) UnloadTexture(m_lightmapTex);
    m_lightmapTex = LoadTextureFromImage(img);
    SetTextureFilter(m_lightmapTex, TEXTURE_FILTER_BILINEAR);
    SetTextureWrap(m_lightmapTex, TEXTURE_WRAP_CLAMP);
    L.active = m_lightmapTex.id > 0;
    m_lightmapInfo = L;
    if (lineOut) *lineOut = LightmapLine();
    return true;
}
