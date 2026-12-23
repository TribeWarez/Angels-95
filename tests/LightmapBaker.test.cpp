// tests/LightmapBaker.test.cpp - headless checks for Source/World/LightmapBaker.hpp.
//
// The bake is shared by the client (--bake-lightmap) and the editor (Tools >
// Build Lightmap), so its conventions are pinned here: which way a shadow falls,
// that foliage cards only part-shade, that brush floors count as ground, the
// ground-height channel, and that terrain ridges cast shadows.
#include "../Source/World/LightmapBaker.hpp"
#include <cstdio>
#include <vector>

static int test_count = 0, pass_count = 0;
static void check(bool ok, const char* what) {
    ++test_count;
    if (ok) { ++pass_count; printf("  PASS  %s\n", what); }
    else printf("  FAIL  %s\n", what);
}

using namespace oz::lightmap;

static void quad(std::vector<Tri>& t, float x0, float z0, float x1, float z1, float y, float op, bool ground) {
    Tri a; a.opacity = op; a.ground = ground;
    a.a[0] = x0; a.a[1] = y; a.a[2] = z0; a.b[0] = x1; a.b[1] = y; a.b[2] = z0; a.c[0] = x1; a.c[1] = y; a.c[2] = z1;
    Tri b = a;
    b.b[0] = x1; b.b[1] = y; b.b[2] = z1; b.c[0] = x0; b.c[1] = y; b.c[2] = z1;
    t.push_back(a); t.push_back(b);
}

static float R(const Result& r, int x, int z) { return r.rgba[((size_t)z * r.resX + x) * 4 + 0] / 255.0f; }
static float G(const Result& r, int x, int z) { return r.rgba[((size_t)z * r.resX + x) * 4 + 1] / 255.0f; }
static float A(const Result& r, int x, int z) { return r.rgba[((size_t)z * r.resX + x) * 4 + 3] / 255.0f; }

int main() {
    printf("LightmapBaker\n");
    // flat 64x64 field at y=0 (heights normalised; ySize 10 -> all zero)
    std::vector<float> flat(17 * 17, 0.0f);
    Heightfield hf; hf.h = flat.data(); hf.w = 17; hf.rows = 17; hf.cx = 32; hf.cz = 32; hf.sizeX = 64; hf.sizeZ = 64; hf.y0 = 0; hf.ySize = 10;
    Params P; P.x0 = 0; P.z0 = 0; P.sizeX = 64; P.sizeZ = 64; P.resX = 64; P.resZ = 64; P.threads = 2;
    P.sun[0] = 0; P.sun[1] = 1; P.sun[2] = 0;   // straight overhead
    P.sunSamples = 4; P.sunConeDeg = 0.5f; P.skyRays = 8;

    {   // a solid roof at y=6 over x,z in [24,40]: its texels are dark, open ground is lit
        std::vector<Tri> t; quad(t, 24, 24, 40, 40, 6.0f, 1.0f, false);
        Result r = Bake(&hf, t, P);
        check(R(r, 32, 32) < 0.1f, "solid roof shades the ground under it");
        check(R(r, 4, 4) > 0.95f, "open ground is fully sunlit");
        check(G(r, 32, 32) < G(r, 4, 4), "sky visibility is lower under a roof than in the open");
    }
    {   // tilted sun towards +x: the shadow of a roof over [24,40] moves to -x
        std::vector<Tri> t; quad(t, 24, 24, 40, 40, 8.0f, 1.0f, false);
        Params Q = P; Q.sun[0] = 1; Q.sun[1] = 1; Q.sun[2] = 0;          // 45 deg, from +x
        Result r = Bake(&hf, t, Q);
        check(R(r, 20, 32) < 0.1f, "shadow falls AWAY from the sun (sun +x, shadow -x)");
        check(R(r, 44, 32) > 0.9f, "the sun side of the roof stays lit");
    }
    {   // foliage card (opacity 0.5) gives half shade, two stacked give a quarter
        std::vector<Tri> one; quad(one, 24, 24, 40, 40, 6.0f, 0.5f, false);
        std::vector<Tri> two = one; quad(two, 24, 24, 40, 40, 7.0f, 0.5f, false);
        Result r1 = Bake(&hf, one, P), r2 = Bake(&hf, two, P);
        check(R(r1, 32, 32) > 0.4f && R(r1, 32, 32) < 0.6f, "one foliage card lets about half the sun through");
        check(R(r2, 32, 32) > 0.15f && R(r2, 32, 32) < 0.35f, "two foliage cards let about a quarter through");
    }
    {   // a brush floor (ground=true) at y=3 is the ground: lit, and the height channel says 3
        std::vector<Tri> t; quad(t, 10, 10, 54, 54, 3.0f, 1.0f, true);
        Params Q = P; Result r = Bake(&hf, t, Q);
        check(R(r, 32, 32) > 0.95f, "a brush floor does not shadow its own texels");
        const float y = r.yMin + A(r, 32, 32) * r.yRange;
        check(y > 2.5f && y < 3.5f, "ground-height channel reads the brush floor height");
    }
    {   // terrain ridge: a wall of height along x=32 shades the -x side for a sun from +x, low
        std::vector<float> ridge(17 * 17, 0.0f);
        for (int z = 0; z < 17; ++z) ridge[z * 17 + 8] = 1.0f;            // column at x = 32, 10 high
        Heightfield h2 = hf; h2.h = ridge.data();
        Params Q = P; Q.sun[0] = 1; Q.sun[1] = 0.5f; Q.sun[2] = 0;         // ~27 deg from +x
        Result r = Bake(&h2, {}, Q);
        check(R(r, 22, 32) < 0.2f, "a terrain ridge casts a shadow on its lee side");
        check(R(r, 44, 32) > 0.9f, "the sun-facing side of a ridge is lit");
    }
    printf("\nResults: %d/%d passed\n", pass_count, test_count);
    return pass_count == test_count ? 0 : 1;
}
