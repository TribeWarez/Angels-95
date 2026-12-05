#include "PlayerPhysics.hpp"
#include "../Input/Keybinds.hpp"

namespace oz {
namespace physics {

// ---------------------------------------------------------------------------
// Along-up helpers (Phase 7.1b)
//
// Every integrator used to read/write cam.position.y and restore `savedCamY`.
// The general form of "restore the vertical coordinate, keep the horizontal one"
// is to restore the coordinate ALONG `up` and leave the tangential part alone.
// At up == +Y these are bit-for-bit the old operations, which is what lets the
// ordinary Y-up path stay untouched.
// ---------------------------------------------------------------------------
static inline float AlongUp(const Vector3& p, const Vector3& up) {
    return p.x * up.x + p.y * up.y + p.z * up.z;
}

// Reset the position's along-up coordinate to `saved`'s, keeping the tangential
// part. The caller moves the body tangentially BEFORE this (walk input), so this
// is "undo last step's vertical integration", exactly what `cam.position.y =
// savedCamY` meant in a Y-up world.
static inline void RestoreAlongUp(Camera3D& cam, const Vector3& saved, const Vector3& up) {
    const float delta = AlongUp(saved, up) - AlongUp(cam.position, up);
    cam.position.x += up.x * delta;
    cam.position.y += up.y * delta;
    cam.position.z += up.z * delta;
}

bool PlayerPhysics::TestObstacleOverlap(const BoundingBox& player, Vector3 feetPoint,
                                        const Vector3& up, CollisionQuery& q) {
    return q.OverlapsObstacle(player, feetPoint, up);
}

void PlayerPhysics::ClampToGround(Camera3D& cam, Motion& motion, float eyeHeight,
                                  const Vector3& up, CollisionQuery& q) {
    // Two paths on purpose. With up == +Y the column query is used verbatim, so
    // every ordinary world keeps the exact behaviour and cost it had; only a
    // tilted gravity zone pays for the (unaccelerated) along-up ray.
    const float eyeUp = AlongUp(cam.position, up);
    float supportUp = 0.0f;
    bool valid = false;

    if (up.y > 0.999f) {
        GroundSample ground = q.SampleGround(cam.position.x, cam.position.z,
                                             cam.position.y - eyeHeight);
        valid = ground.valid;
        supportUp = ground.y;
    } else {
        // Probe far enough to reach the ground from standing height plus a jump.
        GroundSample ground = q.SampleGroundAlong(cam.position, up, eyeHeight + 6.0f);
        valid = ground.valid;
        supportUp = ground.y;   // already a coordinate along `up`
    }

    if (!valid) {
        motion.onGround = false;
        return;
    }
    if (eyeUp <= supportUp + eyeHeight + kGroundEpsilon) {
        const float snap = (supportUp + eyeHeight) - eyeUp;
        cam.position.x += up.x * snap;
        cam.position.y += up.y * snap;
        cam.position.z += up.z * snap;
        motion.velocityUp = 0.0f;
        motion.onGround = true;
    } else {
        motion.onGround = false;
    }
}

void PlayerPhysics::UpdateFlyVertical(Camera3D& cam, float baseSpeed, const PhysicsInfo& phys,
                                      const Vector3& up, float dt, bool allowUp, bool allowDown) {
    // Honour the gates. They were both `(void)`-discarded, so the signature
    // modelled a vertical-flight restriction that was never wired: any caller
    // could pass false and still fly. The current caller (noclip / flying) passes
    // (true, true), so this is behaviour-preserving today and gives a future
    // restricted-flight caller (spectate, dead, a zone that disables ascent)
    // something that actually works.
    float vu = 0.0f;
    if (allowUp && Keybinds::Down(GameAction::Jump)) vu += 1.0f;
    if (allowDown && Keybinds::Down(GameAction::Crouch)) vu -= 1.0f;
    const float step = vu * baseSpeed * phys.flySpeedMult * dt;
    cam.position.x += up.x * step;
    cam.position.y += up.y * step;
    cam.position.z += up.z * step;
}

void PlayerPhysics::UpdateWaterVertical(Camera3D& cam, Motion& motion, Vector3 savedCamPos,
                                        float eyeHeight, bool swimBlocked,
                                        const PhysicsInfo& phys, const Vector3& up, float dt) {
    (void)eyeHeight;
    RestoreAlongUp(cam, savedCamPos, up);

    if (Keybinds::Pressed(GameAction::Jump) && !swimBlocked)
        motion.velocityUp = phys.swimUpSpeed;

    if (!motion.onGround) {
        motion.velocityUp += -phys.waterGravity * dt; // reduced gravity, along up
        motion.velocityUp *= phys.waterDrag;          // water drag
        const float step = motion.velocityUp * dt;
        cam.position.x += up.x * step;
        cam.position.y += up.y * step;
        cam.position.z += up.z * step;
    }
}

void PlayerPhysics::UpdateLadderVertical(Camera3D& cam, Motion& motion, Vector3 savedCamPos,
                                         bool uiBlocked, const PhysicsInfo& phys,
                                         const Vector3& up, float dt) {
    // Neutralise gravity first: the ladder is the only thing that moves you.
    RestoreAlongUp(cam, savedCamPos, up);
    motion.velocityUp = 0.0f;
    motion.onGround = false;

    if (uiBlocked)
        return;

    float dir = 0.0f;
    if (Keybinds::Down(GameAction::MoveForward)) dir += 1.0f;
    if (Keybinds::Down(GameAction::MoveBack))    dir -= 1.0f;
    const float step = dir * phys.ladderSpeed * dt;
    cam.position.x += up.x * step;
    cam.position.y += up.y * step;
    cam.position.z += up.z * step;
}

void PlayerPhysics::UpdateGroundVertical(Camera3D& cam, Motion& motion, Vector3 savedCamPos,
                                         bool jumpBlocked, const PhysicsInfo& phys,
                                         const Vector3& up, float dt) {
    RestoreAlongUp(cam, savedCamPos, up);

    if (Keybinds::Pressed(GameAction::Jump) && motion.onGround && !jumpBlocked) {
        motion.velocityUp = phys.jumpSpeed;
        motion.onGround = false;
    }

    if (!motion.onGround) {
        // Gravity, projected onto the up axis. For an aligned zone (up ==
        // -normalize(gravityVector)) this is exactly -|g|; during a blend it is
        // the component that still points down the current up, which is what keeps
        // the transition smooth instead of popping when the axis rotates.
        //
        // Gravity has no component perpendicular to `up` by construction, so a
        // scalar along-up velocity remains the whole story even sideways.
        const float gUp = phys.gravityVector.x * up.x +
                          phys.gravityVector.y * up.y +
                          phys.gravityVector.z * up.z;
        motion.velocityUp += gUp * dt;
        // Terminal velocity clamp (bounds the free-fall speed)
        if (motion.velocityUp < -phys.terminalVelocity)
            motion.velocityUp = -phys.terminalVelocity;
        const float step = motion.velocityUp * dt;
        cam.position.x += up.x * step;
        cam.position.y += up.y * step;
        cam.position.z += up.z * step;
    }
}

// ---------------------------------------------------------------------------
// Collide-and-slide (see the header for the why).
// ---------------------------------------------------------------------------
namespace {

struct HullProbe {
    PlayerPhysics::CollisionQuery& q;
    Vector3 up;
    float width, height, eyeHeight;

    bool Blocked(Vector3 eye) const {
        const BoundingBox b = BodyBoundsAt(eye, up, width, height, eyeHeight);
        const Vector3 feet = {eye.x - up.x * eyeHeight, eye.y - up.y * eyeHeight,
                              eye.z - up.z * eyeHeight};
        return q.OverlapsObstacle(b, feet, up);
    }
};

inline float& Axis(Vector3& v, int k) { return k == 0 ? v.x : (k == 1 ? v.y : v.z); }

// Nearest free spot around an embedded body: sideways first (out of a wall),
// then along +up (out of a floor lip), then -up (out from under a ceiling the
// step snap or a stand-up pushed the head into). Smallest distance wins.
bool FindFreeSpot(const HullProbe& probe, Vector3& pos) {
    static const float kDist[] = {0.05f, 0.1f, 0.2f, 0.35f, 0.5f, 0.75f, 1.0f, 1.5f};
    // Tangent basis of the plane perpendicular to `up`, so "sideways" stays
    // sideways in a tilted gravity zone.
    const Vector3 up = probe.up;
    Vector3 ref = fabsf(up.y) < 0.9f ? Vector3{0, 1, 0} : Vector3{1, 0, 0};
    Vector3 t1 = {up.y * ref.z - up.z * ref.y, up.z * ref.x - up.x * ref.z,
                  up.x * ref.y - up.y * ref.x};
    const float l1 = sqrtf(t1.x * t1.x + t1.y * t1.y + t1.z * t1.z);
    t1 = {t1.x / l1, t1.y / l1, t1.z / l1};
    const Vector3 t2 = {up.y * t1.z - up.z * t1.y, up.z * t1.x - up.x * t1.z,
                        up.x * t1.y - up.y * t1.x};
    const float d = 0.70710678f;
    const Vector3 dirs[] = {
        t1, {-t1.x, -t1.y, -t1.z}, t2, {-t2.x, -t2.y, -t2.z},
        {(t1.x + t2.x) * d, (t1.y + t2.y) * d, (t1.z + t2.z) * d},
        {(t1.x - t2.x) * d, (t1.y - t2.y) * d, (t1.z - t2.z) * d},
        {(-t1.x + t2.x) * d, (-t1.y + t2.y) * d, (-t1.z + t2.z) * d},
        {(-t1.x - t2.x) * d, (-t1.y - t2.y) * d, (-t1.z - t2.z) * d},
        up, {-up.x, -up.y, -up.z}};
    for (float dist : kDist) {
        for (const Vector3& dir : dirs) {
            const Vector3 c = {pos.x + dir.x * dist, pos.y + dir.y * dist,
                               pos.z + dir.z * dist};
            if (!probe.Blocked(c)) { pos = c; return true; }
        }
    }
    return false;
}

} // namespace

PlayerPhysics::SlideResult PlayerPhysics::ResolveSlide(Camera3D& cam, Vector3 from,
                                                       Motion& motion, float width,
                                                       float height, float eyeHeight,
                                                       const Vector3& up,
                                                       CollisionQuery& q, bool isNoClip) {
    SlideResult r;
    if (isNoClip)
        return r;

    const HullProbe probe{q, up, width, height, eyeHeight};
    const Vector3 to = cam.position;
    Vector3 delta = {to.x - from.x, to.y - from.y, to.z - from.z};
    const float len = sqrtf(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z);

    Vector3 pos = from;
    if (len > kTeleportDistance) {
        // Teleport: check the destination only.
        pos = to;
        delta = {0, 0, 0};
    }

    if (probe.Blocked(pos)) {
        if (FindFreeSpot(probe, pos)) {
            r.unstuck = true;
        } else {
            // Nothing free within reach. Freezing here is the old lock, so let
            // the move through and try again next frame.
            r.embedded = true;
            return r;
        }
    }

    // Order: the dominant up axis first, so a rising jump gains height before the
    // horizontal test - which is what lets a jump carry the body over a ledge
    // whose top it has cleared (the step rule then stops counting it as a wall).
    int order[3] = {0, 1, 2};
    {
        const float a[3] = {fabsf(up.x), fabsf(up.y), fabsf(up.z)};
        int k = (a[1] >= a[0] && a[1] >= a[2]) ? 1 : (a[0] >= a[2] ? 0 : 2);
        order[0] = k;
        order[1] = (k + 1) % 3;
        order[2] = (k + 2) % 3;
    }

    int n = (int)ceilf(len / kSlideStep);
    if (n < 1) n = 1;
    if (n > 256) n = 256;
    Vector3 step = {delta.x / n, delta.y / n, delta.z / n};
    bool stopped[3] = {false, false, false};

    for (int i = 0; i < n; ++i) {
        for (int oi = 0; oi < 3; ++oi) {
            const int k = order[oi];
            if (stopped[k]) continue;
            const float s = Axis(step, k);
            if (s == 0.0f) continue;
            Vector3 c = pos;
            Axis(c, k) += s;
            if (!probe.Blocked(c)) { pos = c; continue; }

            // Blocked: close the gap so the body rests flush against the face
            // (a 0.25 step would otherwise leave a visible invisible-wall gap).
            float lo = 0.0f, hi = 1.0f;
            for (int it = 0; it < 6; ++it) {
                const float mid = 0.5f * (lo + hi);
                Vector3 m = pos;
                Axis(m, k) += s * mid;
                if (probe.Blocked(m)) hi = mid; else lo = mid;
            }
            Axis(pos, k) += s * lo;
            stopped[k] = true;
            r.blocked = true;
        }
    }

    // Head bump: motion along +up that was cut short ends the jump, otherwise
    // velocityUp keeps pushing the head into the ceiling for the rest of the arc
    // and the player hangs there.
    const float wantUp = delta.x * up.x + delta.y * up.y + delta.z * up.z;
    const float gotUp = (pos.x - from.x) * up.x + (pos.y - from.y) * up.y +
                        (pos.z - from.z) * up.z;
    if (wantUp > 1e-5f && gotUp < wantUp - 1e-4f && motion.velocityUp > 0.0f) {
        motion.velocityUp = 0.0f;
        r.hitCeiling = true;
    }

    const Vector3 corr = {pos.x - to.x, pos.y - to.y, pos.z - to.z};
    cam.position = pos;
    cam.target = {cam.target.x + corr.x, cam.target.y + corr.y, cam.target.z + corr.z};
    return r;
}

void PlayerPhysics::RestorePosition(Camera3D& cam, float oldX, float oldY, float oldZ,
                                    bool isNoClip) {
    if (!isNoClip) {
        cam.position.x = oldX;
        cam.position.y = oldY;
        cam.position.z = oldZ;
    }
}

} // namespace physics
} // namespace oz
