#pragma once
#include "raylib.h"
#include "raymath.h"
#include "Mesh/Mesh.hpp"
#include "Mesh/SkeletalMesh.hpp"
#include <cmath>
#include <memory>
#include <string>

struct EntityDef;

namespace oz {

// The muzzle point in MODEL space, given the model's bounds and the camera-space
// transform Draw() rasterises. Header-only so a headless test can pin the rule.
//
// The fallback is "the box FACE CENTRE farthest from the eye, in view space".
// Two rules were wrong before:
//   * "the largest fitted extent, at its `b.max` side" assumes the asset points
//     along +X/+Y/+Z. glTF/Blender exports commonly point along -Z, where
//     `b.max.z` is the STOCK, so the flash appeared at the butt in front of the
//     player's face;
//   * "the deepest face" (smallest view z) is not orientation agnostic either:
//     for a gun whose long axis is X, the -Z face is the deepest and that is a
//     side of the box, not the barrel.
// Distance from the eye picks the end that is actually furthest away - the
// muzzle of any weapon held pointing forward - and a face centre keeps the
// point on the weapon's axis instead of on a corner. It still cannot know about
// a scope or an ejection port; `viewmodel_muzzle` is the exact answer for those.
inline Vector3 PickMuzzleLocal(const BoundingBox& b, const Vector3& center,
                               const Matrix& local) {
    const Vector3 faceCentres[6] = {
        {b.max.x, center.y, center.z}, {b.min.x, center.y, center.z},
        {center.x, b.max.y, center.z}, {center.x, b.min.y, center.z},
        {center.x, center.y, b.max.z}, {center.x, center.y, b.min.z},
    };
    Vector3 best = center;
    float farthest = -1.0f;
    for (const Vector3& p : faceCentres) {
        // Row-vector convention: p * local.
        const float x = p.x * local.m0 + p.y * local.m4 + p.z * local.m8  + local.m12;
        const float y = p.x * local.m1 + p.y * local.m5 + p.z * local.m9  + local.m13;
        const float z = p.x * local.m2 + p.y * local.m6 + p.z * local.m10 + local.m14;
        const float d2 = x * x + y * y + z * z;
        if (d2 > farthest) {
            farthest = d2;
            best = p;
        }
    }
    return best;
}

// Reproject a muzzle point from VIEW space into WORLD space so that a flash
// drawn with the world camera lands on the same pixel the gun is rasterised at.
//
// The view-model is drawn with its own `viewmodel_fov`, so the world camera's
// projection of the barrel's 3D position is NOT where the barrel appears: the
// bigger the fov difference, the further off-screen the flash drifts. Keep the
// SCREEN position from the view-model projection, rebuild the equivalent ray for
// the world camera, and place the point at the barrel's view-space distance.
// Header-only so a headless test can round-trip it.
inline Vector3 ReprojectMuzzleToWorld(const Vector3& muzzleView, float vmFov,
                                      float worldFov, float aspect,
                                      const Matrix& camWorld) {
    const float depth = -muzzleView.z;          // view space looks down -Z
    if (depth <= 1e-4f) return muzzleView;      // behind the eye: nothing sane to do

    const float tanVM = std::tan(vmFov * 0.5f * DEG2RAD);
    const float ndcX = (muzzleView.x / depth) / (tanVM * aspect);
    const float ndcY = (muzzleView.y / depth) / tanVM;

    const float tanWorld = std::tan(worldFov * 0.5f * DEG2RAD);
    Vector3 dirView = {ndcX * tanWorld * aspect, ndcY * tanWorld, -1.0f};
    dirView = Vector3Normalize(dirView);

    const Vector3 camPos = {camWorld.m12, camWorld.m13, camWorld.m14};
    // Vector3Transform adds the translation, so subtract it for a DIRECTION.
    Vector3 dirWorld = Vector3Subtract(Vector3Transform(dirView, camWorld), camPos);
    dirWorld = Vector3Normalize(dirWorld);
    return Vector3Add(camPos, Vector3Scale(dirWorld, Vector3Length(muzzleView)));
}

// ---------------------------------------------------------------------------
// ViewModel — first-person weapon model drawn attached to the camera.
//
// The weapon mesh/clip files and the camera-space transform come from the
// selected weapon EntityDef's `stats`:
//   viewmodel_mesh / viewmodel_texture        (strings, default to mesh/texture)
//   viewmodel_offset / viewmodel_rot          (vec3, camera space: x right, y up, z forward)
//   viewmodel_scale / recip                   (floats)
//   viewmodel_fov / viewmodel_depth            (floats, separate HUD projection;
//                                               defaults follow Sauerbraten's
//                                               avatarfov=65 / avatardepth=0.5)
//   recoil                                     (float, kick amount)
//   viewmodel_skeletal                         (float: absent/0 = auto,
//                                               1 = force skeletal playback,
//                                               -1 = force static + procedural)
// Clips are named Idle/Fire/Reload inside the (merged) model GLB; play_clip
// may request any clip by name (PlayClip, routed from Core.hpp).
//
// Skeletal playback is AUTO-ENABLED when the asset carries clips and its
// skinning data fits the one skeleton raylib loaded (BoneIdsFitSkeleton).
// The multi-skin FBX2glTF weapon exports fail that scan — raylib keeps only
// the first skin and animating them can index past the pose array — which is
// why playback used to be hard-disabled for every weapon.
//
// Client-only. Draw() refreshes the weapon from the currently selected entity.
// ---------------------------------------------------------------------------
class ViewModel {
public:
    static ViewModel& Instance();

    void Update(float dt);
    void Draw(Camera3D& camera, Shader litShader);

    void TriggerFire();
    void TriggerReload();
    void Clear();

    // Play a named clip on the CURRENT weapon (one-shot; returns to Idle when
    // it ends; "Idle" itself loops). Driven by the `play_clip` opcode via
    // Core.hpp — the same opcode reaches world pawns through
    // PawnSystem::PlayPawnClip, so one script call animates both copies.
    // Returns false when the held weapon has no skeletal mesh or no clip
    // matches; the caller decides whether that is worth warning about.
    bool PlayClip(const std::string& name);

    // Head-bob sync. The camera bob is computed in Core.hpp; the view-model
    // reads the same phase/amount so the weapon sways with the walk instead of
    // staying rigidly locked to a bobbing camera.
    void SetViewBob(float phase, float amount) { m_bobPhase = phase; m_bobAmount = amount; }

    // World-space point at the weapon's muzzle, derived from the same transform
    // the model is drawn with. Used to anchor the muzzle flash / light to the
    // gun rather than to the camera, which previously put the flash inside the
    // view-model. Returns false when no weapon is loaded.
    //
    // The returned point is REPROJECTED: the gun is rasterised with its own
    // `viewmodel_fov`, so the main camera's projection of the barrel's 3D
    // position lands on a different pixel than the barrel is drawn at. This
    // keeps the barrel's SCREEN position and places the point at the barrel's
    // view-space distance, so a flash drawn with the world camera sits exactly
    // on the muzzle.
    bool MuzzleWorldPos(Camera3D camera, Vector3* out) const;

    // The transform Draw() rasterises, built once and shared with
    // MuzzleWorldPos(). One copy, so a change to recoil / bob / reload motion /
    // hand mirroring cannot move the drawn gun without moving the muzzle.
    struct Frame {
        Matrix local{};      // model -> camera space
        Matrix world{};      // model -> world
        Matrix camWorld{};   // camera space -> world
        Vector3 off{};       // camera-space translation (after mirror/bob/kick)
        Vector3 rotDeg{};    // rotation, degrees, after recoil/mirror/dip
        float fitScale = 1.0f;
        Matrix extra{};      // slash / pump motion, applied after `local`
    };
    Frame ComputeFrame(const Camera3D& camera) const;

private:
    ViewModel() = default;

    void SetWeapon(const EntityDef* def, int variantIndex = -1);

    std::shared_ptr<Mesh> m_mesh;
    SkeletalMesh* m_skel = nullptr; // alias into m_mesh when it has clips
    int m_clipIdle = -1, m_clipFire = -1, m_clipReload = -1, m_active = -1;
    float m_time = 0.0f;
    float m_loop = true;
    // One-shot playback rate. A reload clip is stretched/squeezed to the
    // authored `reload_time`, so the animation ends exactly when ammo returns.
    float m_clipRate = 1.0f;
    // Sample rate for the clips. raylib has no fps field, so this is the only
    // way to turn keyframe counts into seconds; `viewmodel_anim_fps` overrides
    // the 30 default for assets exported at another rate.
    float m_clipFps = 30.0f;

    // Rigid attachment (the detachable magazine). The shipped weapon GLBs are
    // flattened to single-skin static meshes, so real skinned clips cannot play
    // on them; the magazine lives in a sibling `_AdditionalMeshes.glb` and is
    // drawn with the weapon transform, then moved for the reload.
    std::shared_ptr<Mesh> m_attach;
    int m_magMesh = -1;
    Vector3 m_attachCenter{0.0f, 0.0f, 0.0f};
    float m_magDrop = 0.0f;          // 0..1 drop/reinsert phase from the reload timer

    float m_recoil = 0.0f;       // 0..1 impulse
    float m_recoilMax = 1.0f;
    float m_swingSeconds = 0.0f; // > 0: melee weapon, fire plays a slash
    float m_swingT = -1.0f;      // seconds into the slash, -1 when idle
    float m_pumpStroke = 0.0f;   // > 0: stroke multiplier for the "Forearm" bone
    float m_reloadT = 0.0f;      // reload motion timer (s)
    float m_reloadSeconds = 1.2f;

    Vector3 m_offset{0.22f, -0.18f, 0.45f};
    Vector3 m_rot{0.0f, 0.0f, 0.0f};
    float m_scale = 1.0f;
    // Explicit muzzle point: `viewmodel_muzzle`, an offset from the model's
    // bounds centre in the MODEL's own units (the space Bounds() reports). Unset
    // = derive it from the box (MuzzleWorldPos picks the forward-most face
    // centre in view space). An explicit point is the only reliable answer for
    // an asymmetrical weapon: a scope or an ejection port makes the box centre
    // the wrong place, and "largest extent, max side" assumes +X/+Y/+Z forward.
    Vector3 m_muzzle{0.0f, 0.0f, 0.0f};
    bool m_muzzleExplicit = false;
    // Separate HUD projection, as Sauerbraten's drawhudmodel -> project(
    // curavatarfov, ..., avatardepth). See the constants in ViewModel.cpp.
    float m_fov = 65.0f;
    float m_depth = 0.5f;

    // Head-bob phase/amount fed from Core.hpp. Sway is a fraction of the camera
    // bob so the weapon lags the view rather than sliding in lockstep.
    float m_bobPhase = 0.0f;
    float m_bobAmount = 0.0f;
    // Midpoint of the loaded mesh's bounds, subtracted before rotation so the
    // weapon spins about its middle. Recomputed on every (re)load.
    Vector3 m_center{0.0f, 0.0f, 0.0f};

    std::string m_key; // def+mesh+tex, to avoid reloading each frame
};

} // namespace oz
