#version 330

// Sky.fs - horizon fog for the skybox cube.
//
// WHY THIS EXISTS
//
// World geometry fogs, the skybox did not. The two programs disagree where the
// world's most distant geometry ends and the sky begins, so there was a hard
// horizontal line across every outdoor view: crisp, fully-hazed geometry below
// it and an untouched sky above it. With a painted backdrop behind that line the
// result read as cardboard scenery pasted onto the sky, which is the specific
// look the FAKEBACKDROP flag exists to avoid.
//
// THE FIX
//
// Two terms, multiplied:
//
//   1. HOW MUCH fog there is at this fragment's distance. This is fogFactorAt(),
//      copied VERBATIM from LitFog.fs / Surface.fs. Reusing the real function is
//      what makes the seam close by construction: at the horizon the sky and the
//      geometry behind it evaluate the same formula at the same distance, so they
//      agree on the colour no matter what fogStart/fogEnd/fogDensity a level
//      authors. A flat "blend fully at the horizon" would only agree for levels
//      whose fog is already near-opaque at 700 units - and would over-haze a clear
//      day's sky, replacing one mismatch with a different one.
//
//   2. WHERE on the sky we are. The sky cube's side faces are vertical planes
//      through the camera's own height, so the true horizon is always at
//      dir.y == 0 and the quantity that distinguishes "overhead sky" from "haze
//      at the skyline" is the view ray's elevation. Above kSkyHorizonBlend the
//      artwork is untouched; below it the fog term wins.
//
// The product is what closes the seam: term 1 alone would fog the whole sky
// uniformly (it is a distance term, and the cube is at a fixed distance), and term
// 2 alone would be wrong at any fog density other than "maximal".
//
// With fogDensity 0, term 1 is 0, so the sky renders EXACTLY as it did before
// this file existed. That is the fallback path, not a special case.
//
// GAMMA
//
// Deliberately NOT gamma-corrected, which is pre-existing behaviour and is
// preserved: the surrounding world geometry IS gamma-corrected (LitFog.fs applies
// pow(1/2.2)) and the fog colour is mixed in after gamma on both sides. Changing
// the sky's transfer function here would MOVE the horizon rather than remove it,
// because the entire point is to meet that post-gamma fog colour.
//
// Uniform names match LitFog.fs / Surface.fs so OzoneLoader can publish the same
// world state to all three programs. Keep fogFactorAt() in sync with both copies.

in vec2 fragTexCoord;
in vec3 fragWorldPos;

uniform sampler2D texture0;
uniform vec4 colDiffuse;
uniform vec3 uCamPos;

uniform vec3  fogColor;
uniform float fogStart;
uniform float fogEnd;
uniform float fogDensity;
uniform float fogIntensity;
// Sine of the elevation at which the sky is clear again; ~0.10 is about 6 degrees,
// which is roughly how high a haze layer actually sits.
uniform float uSkyHorizonBlend;

// 1 = the TOP face samples the cap texture as a FLAT image (fragTexCoord),
// 0 = it samples by the view ray like the four walls do. Set per face by
// Skybox::Draw from the level's `skycap=planar`; see the CAP PROJECTION block in
// main() for why a level would want the first.
uniform int uPlanarCap;

out vec4 finalColor;

// Verbatim from LitFog.fs / Surface.fs. Do not diverge - see the header.
float fogFactorAt(float dist) {
    float d = max(dist - fogStart, 0.0);
    float expo = 1.0 - exp(-d * fogDensity);
    float ramp = clamp(d / max(fogEnd - fogStart, 0.001), 0.0, 1.0);
    return min(expo, ramp);
}

void main()
{
    // V COMES FROM WORLD ELEVATION, NOT FROM THE QUAD'S TEXCOORD.
    //
    // The six skybox quads do NOT agree on their V mapping. Measured in-client:
    // at a cube corner the two adjacent walls differ by 33-40 colour levels at the
    // same screen row, and the outer panels ramp horizontally within a single row
    // while the wall facing the camera is flat. That is a per-face V offset, which
    // no texture can fix - a vertically symmetric texture only cancels a flip, not
    // an offset (tried; it took the step from 41 to 33 levels).
    //
    // Elevation is a property of the VIEW RAY, not of any face, so every face (and
    // the cap) samples the same V for the same direction. That removes the corner
    // steps and the cap/wall tonal step together, by construction.
    //
    // The gradient textures are authored for this: row 0 and row 255 are the
    // zenith colour, row h/2 is the horizon colour (tools/gen_sky_textures.ps1).
    // up = +1 (zenith) -> V = 1 -> last row; up = 0 (eye line) -> V = 0.5.
    vec3 toFrag = fragWorldPos - uCamPos;
    float dist = length(toFrag);
    vec3 dirW = toFrag / max(dist, 0.0001);

    float elevV = clamp(dirW.y * 0.5 + 0.5, 0.0, 1.0);

    // U COMES FROM AZIMUTH, for exactly the same reason V comes from elevation.
    //
    // It used to be `fragTexCoord.x`, i.e. each quad stretched the ENTIRE image
    // across itself. That repeats the panorama on all four walls (a painted sun
    // or a distinctive cloud mass appeared four times around the player) and
    // smears it radially over the cap, so a star field read as arcs converging
    // on the zenith - the "messy sky" of every outdoor screenshot. Azimuth is a
    // property of the ray, so the six faces agree in U as well as V, the panorama
    // wraps as a real 360-degree sky dome, and the cap/wall seam disappears.
    // The generated gradients are horizontally periodic with integer harmonics
    // (tools/gen_sky_textures.ps1), so wrapping U is seamless for them too.
    // `abs`, not `fabs`: GLSL has no `fabs`, and a fragment-shader compile error
    // is reported by raylib as a WARNING and then silently falls back to the
    // default material shader - the sky keeps drawing, just with the quads'
    // own texcoords and no fog, which reads as "the cap is a different sky from
    // the sides" rather than as a broken shader. An `fabs()` here did exactly
    // that for three builds.
    float azimU = (abs(dirW.x) + abs(dirW.z) > 1e-6)
                      ? atan(dirW.x, dirW.z) * 0.15915494 + 0.5
                      : 0.5;   // atan(0,0) is undefined at the poles

    // Equirectangular data pinches at the pole: every column converges on one
    // point, so cloud or star detail that differs between them becomes a hard
    // starburst exactly where the player looks when they look straight up. Fade
    // the sampled column toward a single one as the ray approaches the zenith;
    // the pole then reads as the smooth disc a sky dome gives. Kept to the last
    // few degrees: a wider fade pins the WHOLE cap to one texture column, which
    // samples a smooth stripe of sky and drops every star that is not on it.
    float poleFade = smoothstep(0.995, 0.9999, dirW.y);
    float u = mix(azimU, 0.5, poleFade);

    // CAP PROJECTION - which texcoord the TOP face uses.
    //
    // The ray-based mapping above is right for an equirect sky (a gradient whose
    // top rows ARE the zenith colour): it makes the cap geometrically continuous
    // with the walls and the seam disappears. It is wrong for a PANORAMA used as
    // the lid, because equirect data has a SINGULAR POLE: every column of the top
    // rows converges on one point, so a star a few pixels tall in the texture is
    // drawn as a 5-10 degree radial streak and looking up reads as a hyperspace
    // jump (reported on Northwind's starfield). No fade fixes that - the detail
    // has to come from somewhere else.
    //
    // A level that authors `skycap=planar` says its cap texture is a FLAT image
    // of the whole lid. Sampling it with the quad's own texcoord has no pole at
    // all: the texture is simply projected onto the horizontal plane, so stars
    // stay stars. The cost is that the cap stops being an extension of the walls
    // (its content is the texture's middle, not its zenith rows), which is why
    // this is opt-in per level and never the default.
    //
    // Walls are NEVER planar: they have no pole to run away from, and stretching
    // an equirect panorama across each wall is the "painted sun four times"
    // failure this file already fixed once.
    vec2 skyUV = vec2(u, elevV);
    if (uPlanarCap != 0) skyUV = fragTexCoord;

    vec4 sky = texture(texture0, skyUV) * colDiffuse;

    // Term 1: the world's own fog, at this fragment, on the same curve the
    // geometry around it uses. This is the half that guarantees the seam closes.
    float fog = clamp(fogFactorAt(dist) * fogIntensity, 0.0, 1.0);
    // The sky is drawn FIRST with the depth mask off, so it is the background:
    // nothing is ever blended through it and it must be opaque. The shipped sky
    // panoramas are RGBA with alpha 0 across their LOWER HALF (the artist's way
    // of saying "the sky is the top part"), so forwarding sky.a made the whole
    // box transparent below the horizon and the clear colour - black - showed in
    // every gap between the world's silhouette and the horizon. That read as
    // "the world is visible through the walls" and "the sky has holes in it".
    // Keep the RGB, force the alpha.
    if (fog <= 0.0) {
        finalColor = vec4(sky.rgb, 1.0);
        return;
    }

    // Term 2: elevation falloff. 1.0 straight up, 0.0 at the horizon, negative
    // below it (where the fog is total, since you are looking through the most
    // atmosphere). clamp() floors it at 0 rather than letting blend exceed 1.
    float up = dirW.y;
    float clear = clamp(up / max(uSkyHorizonBlend, 0.001), 0.0, 1.0);

    finalColor = vec4(mix(sky.rgb, fogColor, fog * (1.0 - clear)), 1.0);
}
