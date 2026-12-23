#pragma once
// Hand-authored view-model motion for things the model files do not animate:
// a melee slash and the gun body's reaction to a pump stroke. Pure math.
#include <raylib.h>
#include <cmath>

namespace oz {

struct VmMotion {
    float pitch = 0.0f;              // degrees, + tips the weapon toward the viewer
    float roll = 0.0f;               // degrees, + tips the weapon to the left
    Vector3 move{0.0f, 0.0f, 0.0f};  // camera space: +x right, +y up, -z forward
};

inline float VmSmooth(float u) {
    u = u < 0.0f ? 0.0f : (u > 1.0f ? 1.0f : u);
    return u * u * (3.0f - 2.0f * u);
}

inline VmMotion VmLerp(const VmMotion& a, const VmMotion& b, float u) {
    VmMotion r;
    r.pitch = a.pitch + (b.pitch - a.pitch) * u;
    r.roll = a.roll + (b.roll - a.roll) * u;
    r.move = {a.move.x + (b.move.x - a.move.x) * u, a.move.y + (b.move.y - a.move.y) * u,
              a.move.z + (b.move.z - a.move.z) * u};
    return r;
}

// Diagonal cut from upper right to lower left. p = 0..1 over the whole swing:
// wind up, cut (fast, accelerating), then ease back to the held pose.
inline VmMotion SlashMotion(float p) {
    const VmMotion rest;
    const VmMotion windup{22.0f, -38.0f, {0.05f, 0.09f, 0.03f}};
    const VmMotion cut{-20.0f, 92.0f, {-0.40f, 0.04f, -0.05f}};
    if (p <= 0.0f || p >= 1.0f) return rest;
    if (p < 0.22f) return VmLerp(rest, windup, VmSmooth(p / 0.22f));
    if (p < 0.50f) {
        const float u = (p - 0.22f) / 0.28f;
        return VmLerp(windup, cut, u * u);
    }
    return VmLerp(cut, rest, VmSmooth((p - 0.50f) / 0.50f));
}

// How far a pump is pulled (0..1) over one stroke, u = 0..1: back, hold, forward.
inline float StrokeCurve(float u) {
    if (u <= 0.0f || u >= 1.0f) return 0.0f;
    if (u < 0.35f) return VmSmooth(u / 0.35f);
    if (u < 0.55f) return 1.0f;
    return 1.0f - VmSmooth((u - 0.55f) / 0.45f);
}

// The gun body jolts back, dips and cants while the pump is worked.
inline VmMotion PumpMotion(float a) {
    return VmMotion{5.0f * a, -13.0f * a, {0.0f, -0.035f * a, 0.065f * a}};
}

} // namespace oz
