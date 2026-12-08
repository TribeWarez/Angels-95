#pragma once
// ---------------------------------------------------------------------------
// Physics/HitVolume.hpp — the one "did this shot hit that body" test.
//
// WHY THIS EXISTS
// ---------------
// The server hit-tested players with a 2.0-unit SPHERE centred on the player's
// CAMERA position (the eye), while the body is drawn from the feet. Two visible
// consequences:
//
//   * shots at the drawn torso and legs MISSED, and shots at the air around the
//     eye (where the remote-player aim line starts) HIT - reported as "the arrow
//     is the hitbox, not the model";
//   * the test was a point sample once per tick, so a fast round could step
//     straight over a body between two ticks and never register.
//
// The volume is a VERTICAL CAPSULE from the feet to the top of the head, which is
// what a humanoid model actually occupies, and the test is a SWEPT segment against
// it (closest distance between the shot segment and the body axis), so neither
// tunnelling nor the eye offset can happen.
//
// RAYLIB-FREE ON PURPOSE: the dedicated server links no raylib, and this header is
// compiled into it. Plain floats, no Vector3.
// ---------------------------------------------------------------------------

#include <cmath>

namespace oz::hit {

// Body proportions, matched to PlayerMovement's defaults (Height 2.8, Width 1.5,
// PLAYER_EYE_HEIGHT 2.0). The client sends its CAMERA position, so a body's feet
// are `eyeY - kEyeHeight`. Keep these equal to PlayerMovement.hpp; the client
// passes its own live values where it can.
inline constexpr float kEyeHeight  = 2.0f;   // camera above the feet
inline constexpr float kBodyHeight = 2.8f;   // feet -> top of head
inline constexpr float kBodyRadius = 0.75f;  // half of Width 1.5

struct Body {
    float x = 0.0f, y = 0.0f, z = 0.0f;   // FEET position
    float height = kBodyHeight;
    float radius = kBodyRadius;
};

// Build a body from a transmitted EYE position (what PLAYER_UPDATE carries).
inline Body BodyFromEye(float eyeX, float eyeY, float eyeZ) {
    Body b;
    b.x = eyeX;
    b.y = eyeY - kEyeHeight;
    b.z = eyeZ;
    return b;
}

// Closest points between two 3D segments (Ericson, Real-Time Collision
// Detection, 5.1.9). Degenerate (zero-length) segments are handled, which matters
// because a projectile's start == end is a valid single-tick step.
inline void ClosestPointsSegmentSegment(const float p1[3], const float q1[3],
                                        const float p2[3], const float q2[3],
                                        float c1[3], float c2[3]) {
    const float d1[3] = {q1[0] - p1[0], q1[1] - p1[1], q1[2] - p1[2]};
    const float d2[3] = {q2[0] - p2[0], q2[1] - p2[1], q2[2] - p2[2]};
    const float r[3]  = {p1[0] - p2[0], p1[1] - p2[1], p1[2] - p2[2]};

    const float a = d1[0]*d1[0] + d1[1]*d1[1] + d1[2]*d1[2];
    const float e = d2[0]*d2[0] + d2[1]*d2[1] + d2[2]*d2[2];
    const float f = d2[0]*r[0]  + d2[1]*r[1]  + d2[2]*r[2];

    constexpr float kEps = 1e-8f;
    float s = 0.0f, t = 0.0f;

    if (a <= kEps && e <= kEps) {
        s = t = 0.0f;
    } else if (a <= kEps) {
        s = 0.0f;
        t = f / e;
        t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    } else {
        const float c = d1[0]*r[0] + d1[1]*r[1] + d1[2]*r[2];
        if (e <= kEps) {
            t = 0.0f;
            s = -c / a;
            s = s < 0.0f ? 0.0f : (s > 1.0f ? 1.0f : s);
        } else {
            const float b = d1[0]*d2[0] + d1[1]*d2[1] + d1[2]*d2[2];
            const float denom = a * e - b * b;
            s = (denom > kEps) ? ((b * f - c * e) / denom) : 0.0f;
            s = s < 0.0f ? 0.0f : (s > 1.0f ? 1.0f : s);
            t = (b * s + f) / e;
            if (t < 0.0f) {
                t = 0.0f;
                s = -c / a;
                s = s < 0.0f ? 0.0f : (s > 1.0f ? 1.0f : s);
            } else if (t > 1.0f) {
                t = 1.0f;
                s = (b - c) / a;
                s = s < 0.0f ? 0.0f : (s > 1.0f ? 1.0f : s);
            }
        }
    }

    c1[0] = p1[0] + d1[0] * s; c1[1] = p1[1] + d1[1] * s; c1[2] = p1[2] + d1[2] * s;
    c2[0] = p2[0] + d2[0] * t; c2[1] = p2[1] + d2[1] * t; c2[2] = p2[2] + d2[2] * t;
}

// True when the segment [a, b] passes within `body.radius` of the body's vertical
// axis. `a` is typically the projectile's previous position and `b` its position
// after this tick, which is what makes the test swept.
inline bool SegmentHitsBody(const float a[3], const float b[3], const Body& body) {
    const float feet[3] = {body.x, body.y, body.z};
    const float head[3] = {body.x, body.y + body.height, body.z};
    float c1[3], c2[3];
    ClosestPointsSegmentSegment(a, b, feet, head, c1, c2);
    const float dx = c1[0] - c2[0];
    const float dy = c1[1] - c2[1];
    const float dz = c1[2] - c2[2];
    return (dx * dx + dy * dy + dz * dz) <= (body.radius * body.radius);
}

} // namespace oz::hit
