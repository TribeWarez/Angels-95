#pragma once

// ---------------------------------------------------------------------------
// CombatFX — transient combat visuals: muzzle flashes, impact bursts,
// lingering tracers and surface decals (bullet holes).
//
// Header-only singleton, updated + drawn inside DrawWorld()'s BeginMode3D
// pass. Decals are REAL surface decals: a quad built in the hit surface's own
// plane (not a camera-facing billboard) so it lies flat on the brush, drawn
// alpha-blended with the depth mask off so overlapping splats merge instead of
// painting over one another. A procedural scorch texture is generated on Init
// so no GameData asset is required.
//
// Usage:
//   CombatFX::Instance().ArmMuzzleFlash(origin);          // on weapon fire
//   CombatFX::Instance().SpawnImpact(hitPos, normal, ..); // on hit
//   CombatFX::Instance().AddDecal(hitPos, normal);        // wall hit
//   // per frame inside BeginMode3D:
//   CombatFX::Instance().Update(dt);
//   CombatFX::Instance().Draw3D(camera);
// ---------------------------------------------------------------------------

#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"      // rlBegin/rlSetTexture/rlDisableDepthMask for surface decals
#include "LitLightning.hpp"
#include "SpellElement.hpp"
#include "../GameplayFlags.hpp"
#include "../Particle/OzParticleSimulationManager.hpp"
#include "../Package/PackageAssetLoader.hpp"
#include "../Log.hpp"
#include <vector>

// Swept segment vs AABB slab test.
// Returns true if the segment p0->p1 intersects box; outputs hit distance as
// a parametric t in [0,1] along the segment and the entry face normal.
// Segments starting fully inside report no hit (axis < 0).
inline bool SegmentVsAABB(Vector3 p0, Vector3 p1, const BoundingBox& box,
                          float& outT, Vector3& outNormal) {
    float d[3] = {p1.x - p0.x, p1.y - p0.y, p1.z - p0.z};
    float p[3] = {p0.x, p0.y, p0.z};
    float bmin[3] = {box.min.x, box.min.y, box.min.z};
    float bmax[3] = {box.max.x, box.max.y, box.max.z};

    float tmin = 0.0f, tmax = 1.0f;
    int hitAxis = -1;
    float hitSign = 0.0f;

    for (int i = 0; i < 3; i++) {
        if (fabsf(d[i]) < 1e-8f) {
            if (p[i] < bmin[i] || p[i] > bmax[i]) return false;
        } else {
            float inv = 1.0f / d[i];
            float t1 = (bmin[i] - p[i]) * inv;
            float t2 = (bmax[i] - p[i]) * inv;
            float sign = -1.0f;
            if (t1 > t2) {
                float tt = t1; t1 = t2; t2 = tt;
                sign = 1.0f;
            }
            if (t1 > tmin) { tmin = t1; hitAxis = i; hitSign = sign; }
            if (t2 < tmax) tmax = t2;
            if (tmin > tmax) return false;
        }
    }

    if (hitAxis < 0) return false;
    outT = tmin;
    outNormal = {0.0f, 0.0f, 0.0f};
    if (hitAxis == 0) outNormal.x = hitSign;
    else if (hitAxis == 1) outNormal.y = hitSign;
    else outNormal.z = hitSign;
    return true;
}

class CombatFX {
public:
    static CombatFX& Instance() {
        static CombatFX fx;
        return fx;
    }

    void Init() {
        if (m_decalTex.id != 0) return;

        Image img = GenImageColor(64, 64, BLANK);
        Color* px = (Color*)img.data;
        for (int y = 0; y < 64; y++) {
            for (int x = 0; x < 64; x++) {
                float dx = (x - 31.5f) / 31.5f;
                float dy = (y - 31.5f) / 31.5f;
                float r = sqrtf(dx * dx + dy * dy);
                float alpha = 0.0f, bright = 30.0f;
                if (r < 0.55f) {
                    alpha = 225.0f;
                    bright = 25.0f + 45.0f * (r / 0.55f);
                } else if (r < 0.82f) {
                    float f = 1.0f - (r - 0.55f) / 0.27f;
                    alpha = 225.0f * f;
                    bright = 70.0f + 40.0f * f;
                }
                unsigned char b = (unsigned char)bright;
                px[y * 64 + x] = {b, b, b, (unsigned char)alpha};
            }
        }
        m_decalTex = LoadTextureFromImage(img);
        UnloadImage(img);

        // Soft glows, one per spell element. They are generated rather than
        // authored: a 64x64 alpha falloff is cheap, deterministic, needs no
        // build-data/package wiring, and a missing PNG cannot silently turn a
        // spell into a square. The shape is what makes frost read as frost
        // independently of its tint - see SpellElement.hpp.
        for (int i = 0; i < kGlowShapeCount; i++)
            m_glowTex[i] = LoadTextureFromImage(MakeGlowImage((SpellElement)i));
        Image star = MakeMuzzleImage();
        m_muzzleTex = LoadTextureFromImage(star);
        UnloadImage(star);
        SetTextureFilter(m_muzzleTex, TEXTURE_FILTER_BILINEAR);

        // Blood splat decals. The authored art is JPG (no alpha) painted on a
        // black background; raylib's decoder rejects the shipped JPGs, so they
        // are converted to PNG (tools/convert_gibs.ps1) and loaded here.
        // LoadBloodTexture derives alpha from brightness either way, so a decal
        // does not draw as an opaque black square.
        static const char* kBlood[] = {
            "GameData/Global/Gibs/blood_1.png",
            "GameData/Global/Gibs/blood_2.png",
            "GameData/Global/Gibs/blood_3.png",
        };
        for (const char* p : kBlood) {
            Texture2D t = LoadBloodTexture(p);
            if (t.id > 0) m_bloodTex[m_bloodCount++] = t;
        }
        if (m_bloodCount == 0)
            OZ_WARN("CombatFX: no blood decal textures loaded from GameData/Global/Gibs");

        m_flashes.reserve(8);
        m_decals.resize(kMaxDecals);
    }

    void Shutdown() {
        if (m_decalTex.id != 0) { UnloadTexture(m_decalTex); m_decalTex = {0}; }
        if (m_muzzleTex.id != 0) { UnloadTexture(m_muzzleTex); m_muzzleTex = {0}; }
        for (auto& t : m_glowTex) {
            if (t.id != 0) UnloadTexture(t);
            t = Texture2D{0};
        }
        for (int i = 0; i < m_bloodCount; i++) {
            if (m_bloodTex[i].id != 0) UnloadTexture(m_bloodTex[i]);
            m_bloodTex[i] = Texture2D{0};
        }
        m_bloodCount = 0;
        m_flashes.clear();
        m_charges.clear();
        m_tracers.clear();
        m_decals.clear();
    }

    void ClearAll() {
        m_flashes.clear();
        m_charges.clear();
        m_tracers.clear();
        m_nextDecal = 0;
        for (auto& d : m_decals) d.age = -1.0f;
        // Transient lights belong to the world that fired them; carrying one
        // across a map change would leave a glow in empty space.
        LitLightning_ClearTransientLights();
    }

    // Muzzle anchoring. The client calls SetMuzzleAnchor() once per frame, just
    // before Draw3D(), with the point ViewModel::MuzzleWorldPos() reports - the
    // same point the barrel is rasterised at. Clearing it (no weapon) makes the
    // flashes fall back to the position they were armed with.
    void SetMuzzleAnchor(const Vector3& pos) {
        m_muzzleAnchor = pos;
        m_muzzleAnchorValid = true;
    }
    void ClearMuzzleAnchor() { m_muzzleAnchorValid = false; }

    void ArmMuzzleFlash(Vector3 pos, float duration = 0.12f,
                        Color color = {255, 200, 120, 255},
                        SpellElement element = SpellElement::Arcane) {        // Reject a non-positive duration at ARM time, not at draw time. Draw3D
        // computes `f.timer / f.duration`; a zero duration there is 0/0 -> NaN,
        // which feeds a NaN radius into DrawSphere and a NaN into the colour
        // channels. ArmTransientLight, two functions down, already guarded this;
        // ArmMuzzleFlash did not.
        if (duration <= 0.0f) return;
        EnsureInit();
        Flash f{pos, duration, duration, color, element};
        // Swap-and-pop, not erase(begin()): additive billboards have no order,
        // and the ring is capped at 8, so shifting the whole vector to drop the
        // oldest buys nothing.
        if (m_flashes.size() >= 8) {
            m_flashes.front() = m_flashes.back();
            m_flashes.pop_back();
        }
        m_flashes.push_back(f);
        // Also cast real light. The visible flash was an unlit DrawSphere, so it
        // ignored the room entirely: a shot in an unlit corridor lit nothing.
        // Transient lights take priority over world lights in the shader budget,
        // so this cannot be evicted by a busy level.
        ArmTransientLight(pos, color, duration * 1.4f, 7.0f);
    }

    // One gunshot: star-shaped flash, sparks, hot gas, smoke and an ejected
    // case. `size` and `smoke` are multipliers authored per weapon (.ozls
    // muzzle_size / muzzle_smoke). `energy` is for beam-style weapons.
    void FireMuzzle(Vector3 muzzle, Vector3 forward, Vector3 right,
                    float size, int sparks, float smoke, bool shell, bool energy) {
        const Color flash = energy ? Color{120, 215, 255, 255}
                                   : Color{255, 205, 115, 255};
        ArmMuzzleFlash(muzzle, 0.09f, flash);
        if (!m_flashes.empty()) {
            Flash& f = m_flashes.back();
            f.muzzle = true;
            f.size = size;
            f.spin = (float)GetRandomValue(0, 359);
        }
        auto& fx = OzParticleSimulationManager::Instance();
        fx.Burst(muzzle, forward, sparks, 11.0f, 18.0f,
                 energy ? Color{190, 245, 255, 255} : Color{255, 240, 180, 255},
                 energy ? Color{40, 110, 255, 0} : Color{255, 100, 15, 0},
                 0.028f, 0.008f, 0.16f, -4.0f);
        fx.Burst(muzzle, forward, 3, 1.6f, 25.0f,
                 Fade(flash, 0.65f), Color{120, 90, 70, 0},
                 0.05f * size, 0.17f * size, 0.10f, 0.0f);
        const float a = 80.0f * (smoke > 1.6f ? 1.6f : smoke);
        fx.Burst(muzzle, forward, (int)(3.0f * smoke + 0.5f), 0.9f, 32.0f,
                 Color{175, 170, 165, (unsigned char)a}, Color{90, 90, 100, 0},
                 0.03f, 0.24f * size, 0.75f, -0.6f);
        if (shell) {
            const Vector3 port = Vector3Subtract(muzzle, Vector3Scale(forward, 0.3f));
            const Vector3 out = Vector3Normalize(Vector3Add(right, {0.0f, 0.9f, 0.0f}));
            fx.Burst(port, out, 1, 2.0f, 9.0f,
                     Color{230, 185, 90, 255}, Color{160, 120, 55, 255},
                     0.035f, 0.035f, 0.5f, -9.8f);
        }
    }

    // A bullet striking the world: sparks, a dust puff, chips and a scorch.
    void SpawnBulletImpact(Vector3 pos, Vector3 normal) {
        auto& fx = OzParticleSimulationManager::Instance();
        fx.Burst(pos, normal, 8, 8.0f, 55.0f,
                 Color{255, 232, 160, 255}, Color{255, 90, 0, 0},
                 0.05f, 0.012f, 0.2f, -9.0f);
        fx.Burst(pos, normal, 4, 1.3f, 40.0f,
                 Color{160, 150, 138, 150}, Color{110, 105, 100, 0},
                 0.08f, 0.45f, 0.6f, -0.3f);
        fx.Burst(pos, normal, 5, 4.0f, 60.0f,
                 Color{95, 85, 75, 255}, Color{60, 55, 50, 0},
                 0.05f, 0.03f, 0.55f, -12.0f);
        AddDecal(pos, normal, 0.22f, WHITE);
    }

    // A soft additive glow drawn AT a world position right now, for something
    // that moves (a spell projectile's core). The flash list is deliberately not
    // used: a flash is a one-shot at a fixed point, so a moving round would trail
    // a string of them behind it. Must be called inside the 3D pass; a missing
    // glow texture (headless / Init failed) is a no-op rather than a crash.
    void DrawGlow(const Camera3D& camera, Vector3 pos, Color color, float size,
                  SpellElement element = SpellElement::Arcane) {
        const Texture2D tex = m_glowTex[GlowIndex(element)];
        if (tex.id == 0 || size <= 0.0f) return;
        BeginBlendMode(BLEND_ADDITIVE);
        // Additive, NOT a depth stencil: the billboard's transparent corner
        // texels still rasterise, so with depth writes on the quad punches a
        // square hole in every mesh drawn later in the frame. That is why the
        // view-model and the props behind the muzzle flickered out while the
        // flash was up. Depth TEST stays on, so a flash behind a wall is still
        // hidden by the wall.
        rlDisableDepthMask();
        DrawBillboard(camera, tex, pos, size, color);
        rlEnableDepthMask();
        EndBlendMode();
    }

    // --- Charge-up telegraph -------------------------------------------------
    // A wind-up is a fixed duration, so this is a plain timed entry rather than
    // a particle system: one growing glow at the caster's hand plus a ground
    // ring. `BeginCharge` is called when the cast key starts the wind-up and the
    // entry removes itself when the timer expires; `ClearCharge` is the explicit
    // cancel path (the resolve was refused, e.g. mana ran out mid-wind-up).
    //
    // Reduced motion (`g_reducedMotion`, pushed from the HeadBob setting) holds
    // the glow at a fixed size and skips the ring - the telegraph must still say
    // "something is charging", just without the expansion.
    void BeginCharge(Vector3 camPos, Color color, float duration,
                     SpellElement element = SpellElement::Arcane) {
        if (duration <= 0.0f) return;
        EnsureInit();
        if (m_charges.size() >= 2) m_charges.erase(m_charges.begin());
        Charge c;
        c.pos = camPos;
        c.color = color;
        c.elapsed = 0.0f;
        c.duration = duration;
        c.element = element;
        m_charges.push_back(c);
    }

    // Keep the telegraph on the caster while they move during the wind-up.
    void UpdateChargePosition(Vector3 camPos) {
        for (auto& c : m_charges) c.pos = camPos;
    }

    void ClearCharge() { m_charges.clear(); }

    bool HasCharge() const { return !m_charges.empty(); }

    // Add a short-lived effect light to the transient pool. Reuses an inactive
    // slot when one is available, otherwise drops the request (MAX_TRANSIENT_LIGHTS).
    void ArmTransientLight(Vector3 pos, Color color, float duration, float radius) {
        if (duration <= 0.0f) return;
        auto& pool = LitLightning_TransientLights();
        for (auto& n : pool) {
            if (n.active) continue;
            n.active = true;
            n.type = LitLightType::POINT;
            n.position = pos;
            n.target = pos;
            n.color = color;
            n.intensity = 1.0f;
            n.radius = radius;
            n.isStatic = false;
            n.effect = LitLightEffect::NONE;
            n.timer = duration;
            return;
        }
        OZ_WARN("CombatFX: transient light pool full, dropping light at %.2f,%.2f,%.2f",
                pos.x, pos.y, pos.z);
    }

    // A tracer streak. Deliberately does not call EnsureInit(): tracers are drawn
    // with DrawLine3D and need no texture, and every projectile step emits one,
    // so this must stay allocation-and-GL-free. Decals are what need Init().
    //
    // Capped because Update() is only reached from the draw path: a frame that
    // ticks projectiles without drawing (tests, a paused world) would otherwise
    // grow this vector without bound.
    void AddTracer(Vector3 start, Vector3 end, Color color, float life = 0.05f) {
        if (life <= 0.0f) return;
        if (m_tracers.size() >= kMaxTracers) m_tracers.erase(m_tracers.begin());
        Tracer t{start, end, color, life, life};
        m_tracers.push_back(t);
    }

    void SpawnImpact(Vector3 pos, Vector3 normal, Color color,
                     int count = 10, float speed = 6.0f) {
        // Sparks go through the shared particle pool instead of a private list.
        // They used to be drawn here with DrawBillboard, which is unlit, so a
        // spark burst lit by a muzzle flash or a torch just glowed at full
        // brightness. Pool particles are lit (see
        // OzParticleSimulationManager::ApplyLighting) and fade out on their own.
        Color end = Fade(color, 0.0f);
        end.r = (unsigned char)(end.r / 2);
        end.g = (unsigned char)(end.g / 3);
        end.b = (unsigned char)(end.b / 3);
        OzParticleSimulationManager::Instance().Burst(
            pos, normal, count, speed, /*spread*/ 55.0f,
            color, end,
            /*sizeStart*/ 0.07f, /*sizeEnd*/ 0.015f,
            /*lifetime*/ 0.30f, /*gravity*/ -9.0f);
    }

    // tex {0} means the procedural scorch decal (bullet holes); pass a blood
    // texture for gore. Deliberately does NOT call EnsureInit: AddDecal runs on
    // gameplay/update paths (projectile hit, death) that a headless test also
    // drives, and uploading textures there needs a GL context. The decal array
    // is CPU-only, so it is sized here and the textures are loaded in Draw3D.
    void AddDecal(Vector3 pos, Vector3 normal, float size = 0.35f,
                  Color color = WHITE, Texture2D tex = {0}) {
        if (m_decals.empty()) m_decals.resize(kMaxDecals);
        Decal& d = m_decals[m_nextDecal];
        m_nextDecal = (m_nextDecal + 1) % m_decals.size();
        d.pos = Vector3Add(pos, Vector3Scale(normal, 0.03f));
        d.normal = normal;
        d.size = size;
        d.color = color;
        d.tex = tex;
        d.age = 0.0f;
    }

    // --- Gore ---------------------------------------------------------------
    // Blood on a non-fatal hit and gibs on death. Both go through the shared
    // particle pool (lit + faded) so they sit in the same lighting as the room.
    // Gated by the caller on the "Gore" setting (GameplayFlags.hpp).
    //
    // A hit on an ACTOR must not leave a surface decal. It used to call
    // AddDecal(hitPos, dir, 0.55) here, and since every caller is a pawn hit that
    // painted a 0.55-unit blood card in the plane of the shot - i.e. flat against
    // the camera, centred on the enemy, for the decal's whole lifetime. That is
    // the "bullets are hiding the entity's mesh" report: the card is drawn after
    // the pawn and its texture is mostly opaque red. Only world surfaces get
    // decals; actors get particles.
    void SpawnBlood(Vector3 pos, Vector3 dir, int count = 16, float scale = 1.0f) {
        // The particles use the authored blood art directly (white tint so the
        // texture's own colour shows) - a soft grey disc tinted dark red was
        // nearly invisible against a dark scene.
        Texture2D tex = RandomBloodTex();
        Color start = {255, 255, 255, 255};
        Color end = {170, 0, 0, 0};
        OzParticleSimulationManager::Instance().Burst(
            pos, dir, count, 6.0f * scale, /*spread*/ 80.0f,
            start, end,
            /*sizeStart*/ 0.35f * scale, /*sizeEnd*/ 0.12f * scale,
            /*lifetime*/ 0.7f, /*gravity*/ -10.0f, tex);
    }

    // `feet` must be the pawn's FEET (Pawn::position is feet-anchored), because
    // the ground pool is placed on the floor at that height. Callers used to pass
    // the body centre and this function subtracted 0.9, which put the pool 0.3
    // units UNDER the floor (invisible) when the pawn died standing, or floating
    // in mid-air over anything raised.
    void SpawnGibs(Vector3 feet) {
        Texture2D tex = RandomBloodTex();
        Color start = {255, 255, 255, 255};
        Color end = {150, 0, 0, 0};
        OzParticleSimulationManager::Instance().Burst(
            {feet.x, feet.y + 0.8f, feet.z}, {0.0f, 1.0f, 0.0f}, 30, 9.0f, /*spread*/ 90.0f,
            start, end, /*sizeStart*/ 0.5f, /*sizeEnd*/ 0.15f,
            /*lifetime*/ 1.0f, /*gravity*/ -12.0f, tex);
        // A ground splat under the body: horizontal (normal +Y) and just above
        // the floor so the depth test does not eat it.
        AddDecal({feet.x, feet.y + 0.02f, feet.z}, {0.0f, 1.0f, 0.0f}, 1.3f,
                 WHITE, RandomBloodTex());
    }

    void Update(float dt) {
        // Age out transient effect lights; intensity ramps down with the timer so
        // a muzzle flash fades rather than popping off.
        for (auto& n : LitLightning_TransientLights()) {
            if (!n.active) continue;
            n.timer -= dt;
            if (n.timer <= 0.0f) {
                n.active = false;
            } else if (n.timer < 0.05f) {
                n.intensity = n.timer / 0.05f;
            }
        }
        for (size_t i = 0; i < m_flashes.size();) {
            m_flashes[i].timer -= dt;
            if (m_flashes[i].timer <= 0.0f)
                m_flashes.erase(m_flashes.begin() + i);
            else
                i++;
        }
        // A charge expires on its own timer: the resolve clears it explicitly, so
        // this only reaps an abandoned wind-up (a cancelled/never-resolved cast).
        for (size_t i = 0; i < m_charges.size();) {
            m_charges[i].elapsed += dt;
            if (m_charges[i].duration <= 0.0f ||
                m_charges[i].elapsed >= m_charges[i].duration)
                m_charges.erase(m_charges.begin() + i);
            else
                i++;
        }
        for (size_t i = 0; i < m_tracers.size();) {
            m_tracers[i].life -= dt;
            if (m_tracers[i].life <= 0.0f)
                m_tracers.erase(m_tracers.begin() + i);
            else
                i++;
        }
        for (auto& d : m_decals)
            if (d.age >= 0.0f) d.age += dt;
    }

    void Draw3D(Camera3D& camera) {
        EnsureInit();

        // Charge telegraph: a glow at the caster's hand plus a ground ring. Drawn
        // before the muzzle flashes so an impact on the same frame covers it.
        if (!m_charges.empty()) {
            BeginBlendMode(BLEND_ADDITIVE);
            rlDisableDepthMask();   // see the muzzle flash below
            for (const auto& c : m_charges) {
                const float dur = c.duration > 0.0f ? c.duration : 1.0f;
                float t = c.elapsed / dur;
                if (t < 0.0f) t = 0.0f;
                if (t > 1.0f) t = 1.0f;
                const Texture2D tex = m_glowTex[GlowIndex(c.element)];
                const float size = g_reducedMotion ? 0.95f : (0.45f + 1.15f * t);
                const unsigned char a = g_reducedMotion
                    ? (unsigned char)190 : (unsigned char)(110.0f + 145.0f * t);
                const Color col = {c.color.r, c.color.g, c.color.b, a};
                if (tex.id != 0) DrawBillboard(camera, tex, c.pos, size, col);
                // Ground ring, at the caster's feet. The charge is anchored to the
                // camera origin, which sits PLAYER_EYE_HEIGHT (2.0) above them.
                if (!g_reducedMotion) {
                    const float r = 0.40f + 0.85f * t;
                    const Vector3 feet = {c.pos.x, c.pos.y - 2.0f, c.pos.z};
                    const Color ring = {c.color.r, c.color.g, c.color.b,
                                        (unsigned char)(90.0f + 120.0f * t)};
                    DrawCircle3D(feet, r, {1.0f, 0.0f, 0.0f}, 90.0f, ring);
                }
            }
            rlEnableDepthMask();
            EndBlendMode();
        }

        // Muzzle flash: an additive camera-facing glow, not a solid sphere. The
        // old DrawSphere read as a debug ball sitting on the muzzle every shot.
        if (!m_flashes.empty()) {
            BeginBlendMode(BLEND_ADDITIVE);
            // NO DEPTH WRITES. The glow quad has transparent corners that still
            // rasterise; writing depth for them occluded every mesh drawn after
            // this pass (pawns, props, particles, the view-model), which read as
            // "the gun goes transparent/hidden on every shot". The depth TEST
            // stays on so a flash behind a wall is still hidden by the wall.
            rlDisableDepthMask();
            for (const auto& f : m_flashes) {
                float t = f.timer / f.duration;   // 1 -> 0 over the flash
                Color c = {(unsigned char)(f.color.r > 0 ? f.color.r : 255),
                           (unsigned char)(f.color.g * (0.55f + 0.45f * t)),
                           (unsigned char)(f.color.b * t),
                           (unsigned char)(f.color.a * t)};
                const Texture2D tex = m_glowTex[GlowIndex(f.element)];
                if (f.muzzle && m_muzzleTex.id != 0) {
                    // Gunfire follows the barrel: a spun star plus a hot core.
                    const Vector3 at = m_muzzleAnchorValid ? m_muzzleAnchor : f.pos;
                    const float s = (0.30f + 0.18f * t) * f.size;
                    DrawBillboardPro(camera, m_muzzleTex,
                        {0, 0, (float)m_muzzleTex.width, (float)m_muzzleTex.height},
                        at, camera.up, {s, s}, {s * 0.5f, s * 0.5f}, f.spin, c);
                    if (tex.id != 0)
                        DrawBillboard(camera, tex, at, 0.18f * f.size,
                                      {255, 250, 225, c.a});
                } else if (tex.id != 0) {
                    // Impact and cast flashes stay where they happened.
                    DrawBillboard(camera, tex, f.pos, 0.55f + 0.35f * t, c);
                }
            }
            rlEnableDepthMask();
            EndBlendMode();
        }

        for (const auto& tr : m_tracers) {
            float a = tr.life / tr.maxLife;
            DrawLine3D(tr.a, tr.b, Fade(tr.color, a));
        }

        // Surface decals. These used to be DrawBillboardPro, which makes the
        // quad FACE THE CAMERA - so a splat on a wall turned to face the player
        // and its whole opaque square painted over every decal behind it instead
        // of lying on the brush. Build the quad in the decal's own plane (the
        // hit normal) and draw it through rlgl, alpha-blended with the depth
        // mask OFF: decals then merge on the surface (a second splat darkens the
        // first rather than replacing it) while the depth TEST still hides a
        // decal whose surface is behind other geometry.
        BeginBlendMode(BLEND_ALPHA);
        rlDisableDepthMask();
        for (const auto& d : m_decals) {
            if (d.age < 0.0f) continue;
            Texture2D tex = (d.tex.id > 0) ? d.tex : m_decalTex;
            if (tex.id == 0) continue;

            const Vector3 n = Vector3Normalize(d.normal);
            const Vector3 ref = (fabsf(n.y) > 0.9f) ? Vector3{0, 0, 1} : Vector3{0, 1, 0};
            const Vector3 t1 = Vector3Normalize(Vector3CrossProduct(ref, n));
            const Vector3 t2 = Vector3Normalize(Vector3CrossProduct(n, t1));
            const float h = d.size * 0.5f;
            const Vector3 p0 = Vector3Add(d.pos, Vector3Add(Vector3Scale(t1, -h), Vector3Scale(t2, -h)));
            const Vector3 p1 = Vector3Add(d.pos, Vector3Add(Vector3Scale(t1,  h), Vector3Scale(t2, -h)));
            const Vector3 p2 = Vector3Add(d.pos, Vector3Add(Vector3Scale(t1,  h), Vector3Scale(t2,  h)));
            const Vector3 p3 = Vector3Add(d.pos, Vector3Add(Vector3Scale(t1, -h), Vector3Scale(t2,  h)));

            rlSetTexture(tex.id);
            rlBegin(RL_QUADS);
                rlColor4ub(d.color.r, d.color.g, d.color.b, d.color.a);
                rlNormal3f(n.x, n.y, n.z);
                rlTexCoord2f(0.0f, 0.0f); rlVertex3f(p0.x, p0.y, p0.z);
                rlTexCoord2f(1.0f, 0.0f); rlVertex3f(p1.x, p1.y, p1.z);
                rlTexCoord2f(1.0f, 1.0f); rlVertex3f(p2.x, p2.y, p2.z);
                rlTexCoord2f(0.0f, 1.0f); rlVertex3f(p3.x, p3.y, p3.z);
            rlEnd();
            rlSetTexture(0);
        }
        rlEnableDepthMask();
        EndBlendMode();
    }

// Live tracer count. Exposed so the projectile tick's tracer emission can be
    // asserted without reaching into the private vector.
    size_t TracerCount() const { return m_tracers.size(); }

    // Live flash count. Same purpose as TracerCount: lets a headless test assert
    // that a zero-duration ArmMuzzleFlash is rejected and that Update() reaps.
    size_t FlashCount() const { return m_flashes.size(); }

private:
    static constexpr int kGlowShapeCount = 6;   // one per SpellElement value

    static int GlowIndex(SpellElement e) {
        const int i = (int)e;
        return (i >= 0 && i < kGlowShapeCount) ? i : 0;
    }

    // A 64x64 white alpha sprite. The SHAPE is the element's identity: a soft
    // radial for arcane/holy, a teardrop for fire, a six-arm shard for frost and
    // a four-point star for shock. Generated at Init so there is no art to lose
    // and no package entry to keep in sync.
    static Image MakeGlowImage(SpellElement e) {
        Image img = GenImageColor(64, 64, BLANK);
        Color* px = (Color*)img.data;
        for (int y = 0; y < 64; y++) {
            for (int x = 0; x < 64; x++) {
                float dx = (x - 31.5f) / 31.5f;
                float dy = (y - 31.5f) / 31.5f;
                float r = sqrtf(dx * dx + dy * dy);
                if (r > 1.0f) r = 1.0f;
                float core = (1.0f - r) * (1.0f - r);
                float a = core;
                switch (e) {
                    case SpellElement::Fire: {
                        // Teardrop: brighter above the centre, tail below.
                        a = core * (0.55f + 0.45f * (1.0f - (dy + 1.0f) * 0.5f));
                        break;
                    }
                    case SpellElement::Frost: {
                        // Six-arm shard: cos(6*theta) sharpened into spikes.
                        float th = atan2f(dy, dx);
                        float arms = 0.5f + 0.5f * cosf(6.0f * th);
                        arms = powf(arms, 6.0f);
                        a = core * (0.25f + 0.95f * arms);
                        break;
                    }
                    case SpellElement::Shock: {
                        // Four-point star, sharper and shorter than frost.
                        float th = atan2f(dy, dx);
                        float arms = 0.5f + 0.5f * cosf(4.0f * th);
                        arms = powf(arms, 10.0f);
                        a = core * (0.20f + 1.10f * arms);
                        break;
                    }
                    case SpellElement::Psychic: {
                        // Concentric ring: a mind-effect, not a flame.
                        float ring = expf(-powf((r - 0.55f) / 0.16f, 2.0f));
                        a = core * (0.30f + 0.85f * ring);
                        break;
                    }
                    case SpellElement::Holy:
                    case SpellElement::Arcane:
                        break;   // plain radial
                }
                if (a > 1.0f) a = 1.0f;
                if (a < 0.0f) a = 0.0f;
                px[y * 64 + x] = {255, 255, 255, (unsigned char)(255.0f * a)};
            }
        }
        return img;
    }

    struct Flash { Vector3 pos; float timer; float duration; Color color;
                   SpellElement element;
                   bool muzzle = false; float size = 1.0f; float spin = 0.0f; };

    // Ragged star of flame tongues around a bright core.
    static Image MakeMuzzleImage() {
        Image img = GenImageColor(64, 64, BLANK);
        Color* px = (Color*)img.data;
        for (int y = 0; y < 64; y++) {
            for (int x = 0; x < 64; x++) {
                const float dx = (x - 31.5f) / 31.5f;
                const float dy = (y - 31.5f) / 31.5f;
                const float r = sqrtf(dx * dx + dy * dy);
                if (r >= 1.0f) continue;
                const float th = atan2f(dy, dx);
                const float longArm = powf(0.5f + 0.5f * cosf(5.0f * th), 7.0f);
                const float shortArm = powf(0.5f + 0.5f * cosf(8.0f * th + 1.9f), 10.0f);
                float a = powf(1.0f - r, 3.0f) * 1.6f +
                          longArm * (1.0f - r) * 1.1f +
                          shortArm * fmaxf(0.0f, 1.0f - r * 1.6f);
                if (a > 1.0f) a = 1.0f;
                px[y * 64 + x] = {255, 255, 255, (unsigned char)(255.0f * a)};
            }
        }
        return img;
    }
    Texture2D m_muzzleTex{0};
    struct Charge { Vector3 pos{0, 0, 0}; Color color{255, 255, 255, 255};
                    float elapsed = 0.0f; float duration = 0.0f;
                    SpellElement element = SpellElement::Arcane; };
    struct Decal { Vector3 pos{0, 0, 0}; Vector3 normal{0, 1, 0}; float size = 0.35f;
                   Color color{255, 255, 255, 255}; Texture2D tex{0}; float age = -1.0f; };
    struct Tracer { Vector3 a, b; Color color; float life, maxLife; };

    // Load a blood splat JPG and derive alpha from brightness (the art has a
    // black background and no alpha channel). Package-aware.
    static Texture2D LoadBloodTexture(const char* path) {
        Image img = LoadImageWithFallback(path);
        if (img.data == nullptr || img.width <= 0 || img.height <= 0)
            return Texture2D{0};
        ImageFormat(&img, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
        Color* px = (Color*)img.data;
        const int n = img.width * img.height;
        for (int i = 0; i < n; i++) {
            unsigned char a = px[i].r;
            if (px[i].g > a) a = px[i].g;
            if (px[i].b > a) a = px[i].b;
            // The dense centre of the splat is dark red (low brightness), so a
            // raw brightness alpha leaves it half-transparent. Boost so the
            // splat is solid where the art is dense.
            int aa = (int)a * 3 / 2;
            if (aa > 255) aa = 255;
            px[i].a = (unsigned char)aa;
        }
        Texture2D t = LoadTextureFromImage(img);
        UnloadImage(img);
        return t;
    }

    Texture2D RandomBloodTex() const {
        if (m_bloodCount <= 0) return Texture2D{0};
        return m_bloodTex[GetRandomValue(0, m_bloodCount - 1)];
    }

    bool EnsureInit() {
        if (m_decalTex.id == 0) Init();
        return m_decalTex.id != 0;
    }

    static constexpr size_t kMaxDecals = 64;
    static constexpr size_t kMaxTracers = 256;
    static constexpr int kMaxBloodTex = 4;

    std::vector<Flash> m_flashes;
    // Where the muzzle currently IS, refreshed once per frame by the client.
    // A flash lives ~0.12 s (7+ frames) while the weapon recoils, bobs and
    // reloads, so drawing it at the position captured when the trigger was
    // pulled leaves the glow hanging in the air behind the barrel.
    Vector3 m_muzzleAnchor{0.0f, 0.0f, 0.0f};
    bool m_muzzleAnchorValid = false;
    std::vector<Charge> m_charges;
    std::vector<Tracer> m_tracers;
    std::vector<Decal> m_decals;
    size_t m_nextDecal = 0;
    Texture2D m_glowTex[kGlowShapeCount]{};

    Texture2D m_decalTex{0};
    Texture2D m_bloodTex[kMaxBloodTex]{};
    int m_bloodCount = 0;
};
