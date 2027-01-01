#version 330

// Portal.fs - animated magic-portal sigil on the portal trigger quad.
//
// The EFX rune texture (GameData/Global/EFX/cas_win_black#.png, transparent
// RGBA) is sampled through two counter-rotating, radius-twisted UV transforms:
//   * a fast clockwise main sigil whose inner rings lag the hub (vortex twist),
//   * a slower counter-rotating halo sampled slightly larger for depth,
//   * a breathing zoom and a pulsing blue-white core.
// It is a pure function of uTime: one draw call per portal, no texture uploads,
// no extra geometry. The C++ side (PawnSystem::DrawTransparentEntities) uploads
// uTime from GetTime() and falls back to the static lit sigil if this shader is
// missing.

in vec2 fragTexCoord;
in vec4 fragColor;

uniform sampler2D texture0;
uniform vec4 colDiffuse;
uniform float uTime;

out vec4 finalColor;

vec4 swirl(vec2 uv, float angle, float zoom)
{
    vec2 p = uv - 0.5;
    float c = cos(angle), s = sin(angle);
    // rotate the sampling position around the sigil centre and apply the breathing zoom
    vec2 q = vec2(p.x * c - p.y * s, p.x * s + p.y * c) / zoom + 0.5;
    // the texture has transparent borders; reject samples outside it instead of wrapping
    if (q.x < 0.0 || q.x > 1.0 || q.y < 0.0 || q.y > 1.0) return vec4(0.0);
    return texture(texture0, q);
}

void main()
{
    vec2 p = fragTexCoord - 0.5;
    float r = length(p) * 2.0;                       // 0 centre .. 1 edge midpoint

    // The inner rings turn ahead of the outer ring and the twist slowly oscillates, so the
    // sigil reads as a swirling vortex instead of a flat decal being rotated.
    float twist = (1.0 - clamp(r, 0.0, 1.0)) * 0.55 * sin(uTime * 1.6);
    float spin  = uTime * 1.15;
    float breath = 1.0 + 0.03 * sin(uTime * 2.3);

    vec4 a = swirl(fragTexCoord, spin + twist, breath);                                 // main rune
    vec4 b = swirl(fragTexCoord, -spin * 0.62 + 1.7 - twist * 0.7, breath * 1.16);      // halo

    // combine straight (non-premultiplied) colours weighted by their coverage
    float wa = a.a;
    float wb = b.a * 0.45;
    float al = clamp(wa + wb * (1.0 - wa), 0.0, 1.0);
    vec3 rgb = (wa + wb > 1e-4) ? (a.rgb * wa + b.rgb * wb) / (wa + wb) : vec3(0.0);

    // radial energy pulse travelling outwards + hot core shimmer
    float pulse = 0.86 + 0.14 * sin(uTime * 2.8 - r * 4.0);
    float core  = exp(-r * r * 10.0) * 0.35 * (0.6 + 0.4 * sin(uTime * 3.7));
    rgb = rgb * (0.95 + 0.30 * pulse) + vec3(0.58, 0.86, 1.0) * core * smoothstep(0.0, 0.25, al);
    al = clamp(al * 1.14, 0.0, 1.0);

    // feather the quad edge so the square boundary never shows while the layers rotate
    al *= 1.0 - smoothstep(0.84, 1.0, r);

    finalColor = vec4(rgb, al);
}
