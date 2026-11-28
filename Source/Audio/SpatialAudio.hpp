#pragma once
// ---------------------------------------------------------------------------
// Audio/SpatialAudio.hpp - the maths behind a "3D" one-shot
//
// raylib's `Sound` is non-positional, so 3D here is synthesised from exactly two
// numbers: a distance gain and a stereo pan. The rules live in this header,
// raylib-free, so they can be unit-tested without an audio device and so there is
// one place that owns them:
//
//   * inaudible at or beyond `maxDistance` - no long tail of near-silent voices
//     to mix every frame for a shot fired across the map,
//   * QUADRATIC fade to zero, so a sound never pops out at the edge of its range,
//   * pan from the source direction projected on the listener's right vector,
//   * pan faded in over the first `kPanFadeUnits`, so a source at the listener's
//     feet does not slam into one ear (the "inside your head" artefact).
//
// The caller keeps the result in `[0,1]` units - SoundManager multiplies it by
// the authored volume and the user's SFX gain and hands it to raylib.
// ---------------------------------------------------------------------------

#include <cmath>

namespace oz::audio {

// A source closer than this is panned by proportionally less, reaching a full
// pan at this distance.
inline constexpr float kPanFadeUnits = 4.0f;

// Below this gain the sound is treated as silent and the caller skips the voice
// entirely (it would be inaudible anyway, and mixing it costs a voice slot).
inline constexpr float kSilentGain = 0.001f;

struct SpatialGain {
    float gain = 0.0f;   // 0..1 linear; 0 means "do not play"
    float pan = 0.0f;    // -1 left .. 0 centre .. +1 right
};

// `right` is the listener's right vector; it need not be normalised (a degenerate
// one centres the pan instead of dividing by zero). Returns {0, 0} when the source
// is out of range or the inputs are unusable - NaN included, which is deliberate:
// a non-finite position must never reach SetSoundPan.
inline SpatialGain ComputeSpatialGain(float sx, float sy, float sz,
                                      float lx, float ly, float lz,
                                      float rx, float ry, float rz,
                                      float maxDistance) {
    SpatialGain out{};
    if (!(maxDistance > 0.0f)) return out;

    const float dx = sx - lx;
    const float dy = sy - ly;
    const float dz = sz - lz;
    const float dist2 = dx * dx + dy * dy + dz * dz;
    // `!(dist2 < r2)` rather than `dist2 >= r2` so a NaN dist2 takes this exit.
    if (!(dist2 < maxDistance * maxDistance)) return out;

    const float dist = std::sqrt(dist2);
    const float t = dist / maxDistance;
    const float gain = (1.0f - t) * (1.0f - t);
    if (!(gain > kSilentGain)) return out;
    out.gain = gain;

    const float rlen = std::sqrt(rx * rx + ry * ry + rz * rz);
    if (rlen > 1e-4f && dist > 1e-4f) {
        float pan = (dx * rx + dy * ry + dz * rz) / (dist * rlen);
        if (pan >  1.0f) pan =  1.0f;
        if (pan < -1.0f) pan = -1.0f;
        out.pan = (dist < kPanFadeUnits)
                ? pan * (dist / kPanFadeUnits)
                : pan;
    }
    return out;
}

}  // namespace oz::audio
