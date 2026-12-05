// FBX import tests — the binary 7.x static-geometry loader.
// No raylib dependency (the loader is deliberately raylib-free so it can run
// headlessly); compile with SERVER_CXX and link build/miniz.o.
//
// g++ -O0 -g --std=c++20 -I Source -DOMEGA_TEST_ENV \
//   Source/Renderer/Mesh/FbxLoader.cpp build/miniz.o \
//   tests/Fbx.test.cpp -o test_fbx -lm
//
// The fixtures are the SHIPPED assets in GameData/Models/Xmas, so this pins the
// four things that were actually in question when the pack was added: are the
// UVs read, are the per-polygon MATERIAL groups read, is the cm->m/Z-up->Y-up
// object transform applied, and are the per-material textures resolved.

#include "../Source/Renderer/Mesh/FbxLoader.hpp"
#include <cmath>
#include <cstdio>
#include <string>

static int tests_total = 0, tests_passed = 0;
#define TEST(name) do { tests_total++; fprintf(stdout, "  TEST: %s ... ", name);
#define PASS() do { tests_passed++; fprintf(stdout, "PASS\n"); } while(0)
#define FAIL(msg) do { fprintf(stdout, "FAIL: %s\n", msg); return 1; } while(0)
#define CHECK(cond) do { if (!(cond)) { fprintf(stdout, "FAIL: %s\n", #cond); return 1; } } while(0)
#define CHECK_NEAR(a, b, eps) do { if (std::fabs((double)(a) - (double)(b)) > (eps)) { \
    fprintf(stdout, "FAIL: %s=%.3f, expected %.3f +/- %.3f\n", #a, (double)(a), (double)(b), (double)(eps)); \
    return 1; } } while(0)
// TEST() opens a `do {` scope; END_TEST() closes it (same convention as the other
// suites). A `return` inside the scope is legal, so early failures need no close.
#define END_TEST() } while(0)

static const char* kTree = "GameData/Worlds/Northwind_Refinery/Models/xmas/xmastree.fbx";
static const char* kSanta = "GameData/Worlds/Northwind_Refinery/Models/xmas/santa.fbx";

// ---------------------------------------------------------------------------
static int test_tree_imports_geometry_and_uvs() {
    TEST("xmastree.fbx: geometry, UVs and per-vertex normals import");
    oz::fbx::MeshData md;
    std::string err;
    if (!oz::fbx::Load(kTree, md, &err)) { fprintf(stdout, "FAIL: %s\n", err.c_str()); return 1; }

    CHECK(md.triangleCount > 200);            // the pack's tree is ~344 tris
    CHECK(md.vertexCount == md.triangleCount * 3);   // expanded, one vertex per corner
    CHECK(md.uvs.size() == (size_t)md.vertexCount * 2);
    CHECK(md.normals.size() == (size_t)md.vertexCount * 3);
    CHECK(md.positions.size() == (size_t)md.vertexCount * 3);
    CHECK(md.indices.size() == (size_t)md.vertexCount);

    // UVs must actually VARY, or the mapping was not read (all-zero would pass a
    // size check).
    float umin = 1e9f, umax = -1e9f, vmin = 1e9f, vmax = -1e9f;
    for (size_t i = 0; i + 1 < md.uvs.size(); i += 2) {
        umin = std::fmin(umin, md.uvs[i]);     umax = std::fmax(umax, md.uvs[i]);
        vmin = std::fmin(vmin, md.uvs[i + 1]); vmax = std::fmax(vmax, md.uvs[i + 1]);
    }
    if (umax - umin < 0.05f || vmax - vmin < 0.05f) {
        fprintf(stdout, "FAIL: UVs do not span the atlas (u %.2f..%.2f, v %.2f..%.2f)\n",
                umin, umax, vmin, vmax);
        return 1;
    }

    // Normals are unit length (transformed by the object rotation, not scaled).
    for (int i = 0; i < md.vertexCount; i += 17) {
        const float* n = &md.normals[(size_t)i * 3];
        const float len = std::sqrt(n[0]*n[0] + n[1]*n[1] + n[2]*n[2]);
        CHECK_NEAR(len, 1.0f, 0.02);
    }
    PASS(); return 0; END_TEST();
}

static int test_tree_transform_and_units() {
    TEST("xmastree.fbx: Lcl -90 X + scale 100 lands it Y-up, metres, on the floor");
    oz::fbx::MeshData md;
    std::string err;
    if (!oz::fbx::Load(kTree, md, &err)) { fprintf(stdout, "FAIL: %s\n", err.c_str()); return 1; }

    // The authored geometry is Z-up centimetres with the correction on the
    // object. If either half is dropped the model is either 100x too big or
    // lying on its side, so all three axes of the bounds are checked.
    const float hx = md.boundsMax[0] - md.boundsMin[0];
    const float hy = md.boundsMax[1] - md.boundsMin[1];
    const float hz = md.boundsMax[2] - md.boundsMin[2];
    if (hy < 1.5f || hy > 3.0f) {         // Y is UP: the tree is ~2.03 m tall
        fprintf(stdout, "FAIL: height %.2f, expected ~2 m (units or up-axis wrong)\n", hy);
        return 1;
    }
    if (hx < 0.8f || hx > 3.0f || hz < 0.8f || hz > 3.0f) {
        fprintf(stdout, "FAIL: footprint %.2f x %.2f, expected ~1.6 (up-axis wrong)\n", hx, hz);
        return 1;
    }
    // It stands ON the floor: the rotate maps authored z 0..2.03 to y, and the
    // tier bases are at the trunk's foot.
    CHECK_NEAR(md.boundsMin[1], 0.0f, 0.15);
    PASS(); return 0; END_TEST();
}

static int test_tree_material_groups() {
    TEST("xmastree.fbx: per-polygon material groups + resolved per-material textures");
    oz::fbx::MeshData md;
    std::string err;
    if (!oz::fbx::Load(kTree, md, &err)) { fprintf(stdout, "FAIL: %s\n", err.c_str()); return 1; }

    // The pack has 7 materials (treebark/base/leaves/leavestop/lights/baubelred/
    // baubelgreen); at least the leaves, the lights and a bauble must survive the
    // connection walk.
    CHECK(md.materials.size() >= 3);

    // Groups must tile the index buffer exactly: no gap, no overlap, no
    // duplicated triangle.
    uint32_t covered = 0;
    for (const auto& g : md.groups) {
        CHECK(g.first == covered);
        CHECK(g.count > 0);
        CHECK(g.count % 3 == 0);
        covered += g.count;
    }
    CHECK(covered == (uint32_t)md.indices.size());

    // The lights material is the multi-TEXTURE case: a separate 256x128 atlas
    // plus its emission map. Losing it means every submesh fell back to one
    // texture, which is what "multi texture mapping" had to fix.
    bool haveDiffuse = false, haveEmissive = false, haveLights = false;
    for (const auto& m : md.materials) {
        if (!m.diffuse.empty()) haveDiffuse = true;
        if (!m.emissive.empty()) haveEmissive = true;
        if (m.emissive.find("lights_emission") != std::string::npos) haveLights = true;
    }
    CHECK(haveDiffuse);
    if (!haveEmissive || !haveLights) {
        fprintf(stdout, "FAIL: no lights emission material\n");
        return 1;
    }
    // CUT-OUT MATERIALS ARE TWO-SIDED. The tree's branch cards are single
    // planes; with back-face culling on, the tree lost half its branches when
    // seen from the other side (reported in-game, invisible in the loader log).
    // This pack authors no `DoubleSided` property, so the rule is: an
    // alpha-cutout material is a card by construction and must not be culled.
    // The bark is opaque and closed, and stays culled - two-sided-everything
    // would double the overdraw of the trunk for nothing.
    int cutouts = 0, twoSided = 0;
    for (const auto& m : md.materials) {
        if (m.alphaCutoff > 0.0f) { cutouts++; CHECK(m.doubleSided); }
        if (m.doubleSided) twoSided++;
    }
    CHECK(cutouts > 0);
    CHECK(twoSided == cutouts);
    CHECK(twoSided < (int)md.materials.size());
    PASS(); return 0; END_TEST();
}

static int test_rigged_fbx_imports_bind_pose() {
    TEST("santa.fbx: a rigged file still yields static geometry (bind pose)");
    oz::fbx::MeshData md;
    std::string err;
    if (!oz::fbx::Load(kSanta, md, &err)) { fprintf(stdout, "FAIL: %s\n", err.c_str()); return 1; }
    CHECK(md.triangleCount > 500);
    CHECK(!md.materials.empty());
    CHECK(!md.materials[0].diffuse.empty());
    // A T-posed character is about as wide as it is tall; the point of the check
    // is that the axes are sane, not the pose.
    const float hx = md.boundsMax[0] - md.boundsMin[0];
    const float hy = md.boundsMax[1] - md.boundsMin[1];
    if (hy < 1.0f || hy > 4.0f) { fprintf(stdout, "FAIL: height %.2f\n", hy); return 1; }
    if (hx < 0.3f || hx > 5.0f) { fprintf(stdout, "FAIL: width %.2f\n", hx); return 1; }
    PASS(); return 0; END_TEST();
}

static int test_rejects_non_fbx() {
    TEST("a non-FBX file is refused with an error, not a partial model");
    oz::fbx::MeshData md;
    std::string err;
    CHECK(!oz::fbx::Load("GameData/Worlds/Northwind_Refinery/Models/xmas/xmastree.png", md, &err));
    CHECK(!err.empty());
    CHECK(md.triangleCount == 0);
    // Also: a missing file.
    CHECK(!oz::fbx::Load("GameData/Worlds/Northwind_Refinery/Models/xmas/nope.fbx", md, &err));
    PASS(); return 0; END_TEST();
}

static int test_uv_origin_is_flipped() {
    TEST("FBX V is flipped to raylib's top-left origin (the atlas quadrants land right)");
    oz::fbx::MeshData md;
    std::string err;
    if (!oz::fbx::Load(kTree, md, &err)) { fprintf(stdout, "FAIL: %s\n", err.c_str()); return 1; }

    // The shipped atlas is 4 quadrants: bark top-left, bough sprite with alpha
    // top-right, a dark sheet bottom-left, red/green bauble fields bottom-right.
    // raylib samples with V=0 at the TOP; FBX stores V=0 at the BOTTOM. Without
    // the flip the bough sprite (v 0.5..1 in FBX) lands on the red baubles
    // (v 0..0.5 in the image) and the whole tree renders red - which is exactly
    // what shipped in b137. This asserts the quadrant mapping, not a raw number.
    struct Acc { double u = 0, v = 0; int n = 0; };
    auto meanUv = [&](const char* material) {
        Acc a;
        for (const auto& g : md.groups) {
            if (g.material < 0 || (size_t)g.material >= md.materials.size()) continue;
            if (md.materials[(size_t)g.material].name != material) continue;
            for (uint32_t i = 0; i < g.count; i++) {
                const size_t v = (size_t)g.first + i;
                a.u += md.uvs[v * 2];
                a.v += md.uvs[v * 2 + 1];
                a.n++;
            }
        }
        if (a.n) { a.u /= a.n; a.v /= a.n; }
        return a;
    };

    const Acc bark = meanUv("treebark");
    const Acc bough = meanUv("leaves");
    if (!bark.n || !bough.n) { printf("FAIL: expected treebark + leaves groups\n"); return 1; }

    // Bark is the atlas's TOP-LEFT quadrant.
    if (bark.u > 0.5 || bark.v > 0.5) {
        printf("FAIL: bark mean uv (%.2f,%.2f), expected top-left (u<0.5, v<0.5)\n",
               bark.u, bark.v);
        return 1;
    }
    // The bough sprite is TOP-RIGHT: same V half, other U half. A missing V flip
    // moves it to the red field, which shares its U half but not its V half.
    if (bough.u < 0.5 || bough.v > 0.5) {
        printf("FAIL: bough mean uv (%.2f,%.2f), expected top-right (u>0.5, v<0.5)\n",
               bough.u, bough.v);
        return 1;
    }
    PASS(); return 0; END_TEST();
}

int main() {
    fprintf(stdout, "=== FBX import tests ===\n");
    int failures = 0;
    failures += test_tree_imports_geometry_and_uvs();
    failures += test_tree_transform_and_units();
    failures += test_tree_material_groups();
    failures += test_uv_origin_is_flipped();
    failures += test_rigged_fbx_imports_bind_pose();
    failures += test_rejects_non_fbx();
    fprintf(stdout, "\n%d/%d passed, %d failed\n", tests_passed, tests_total, failures);
    return failures ? 1 : 0;
}
