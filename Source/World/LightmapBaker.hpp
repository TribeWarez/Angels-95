#pragma once
// ---------------------------------------------------------------------------
// World/LightmapBaker - offline sun-shadow + sky-occlusion bake for a world.
//
// Why: the engine has no shadow maps, so an outdoor level renders "unlit" -
// trees, cliffs and buildings never shade the ground. 1998-era engines solved
// that with baked lightmaps; this is that, in the simplest form that fits the
// renderer: ONE top-down texture over the level's ground plane.
//
//   R = sun visibility    (soft shadow: jittered rays inside a small sun cone)
//   G = sky visibility    (ambient occlusion: cosine-weighted hemisphere rays)
//   B = 255 (reserved)
//   A = ground height     ((y - yMin) / yRange), so the shader can fade the
//       lightmap out on things that stand ABOVE the ground (a tree crown is not
//       in the shadow its own trunk's ground texel is in).
//
// Occluders: the heightfield (ray-marched, bilinear exactly like
// OzoneLoader::SampleHeightmapY) plus a triangle soup. A triangle carries an
// opacity: 1 for solid geometry, < 1 for alpha-cut foliage cards, so a forest
// gives dappled shade instead of black squares. "Ground" triangles (brushes)
// also count as a floor when finding the ground height under a texel.
//
// Header-only and raylib-free on purpose: the client (`--bake-lightmap`), the
// editor (Tools > Build Lightmap) and the unit test all compile the same code
// without a build-file change, and the test runs headless.
// Engine space: Y up. Heights in the field are normalised 0..1.
// ---------------------------------------------------------------------------

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <functional>
#include <thread>
#include <vector>

namespace oz::lightmap {

struct Tri {
    float a[3], b[3], c[3];
    float opacity = 1.0f;   // 1 = solid, ~0.5 = foliage card
    bool ground = false;    // may act as the floor under a texel (brush faces)
};

struct Heightfield {
    const float* h = nullptr;   // normalised heights, row-major [row * w + col]
    int w = 0, rows = 0;
    float cx = 0, cz = 0;       // centre of the grid in engine x/z
    float sizeX = 0, sizeZ = 0; // extent (already multiplied by the heightmap scale)
    float y0 = 0, ySize = 0;    // world y = y0 + h * ySize
    bool valid() const { return h && w > 1 && rows > 1 && sizeX > 0 && sizeZ > 0; }
    float sample(float x, float z, bool* inside = nullptr) const {
        const float fx = (x - cx + sizeX * 0.5f) / sizeX * (float)(w - 1);
        const float fz = (z - cz + sizeZ * 0.5f) / sizeZ * (float)(rows - 1);
        const int ix = (int)std::floor(fx), iz = (int)std::floor(fz);
        if (ix < 0 || ix >= w - 1 || iz < 0 || iz >= rows - 1) { if (inside) *inside = false; return y0; }
        if (inside) *inside = true;
        const float tx = fx - ix, tz = fz - iz;
        const float h00 = h[iz * w + ix], h10 = h[iz * w + ix + 1];
        const float h01 = h[(iz + 1) * w + ix], h11 = h[(iz + 1) * w + ix + 1];
        const float ht = h00 * (1 - tx) * (1 - tz) + h10 * tx * (1 - tz) + h01 * (1 - tx) * tz + h11 * tx * tz;
        return y0 + ht * ySize;
    }
};

struct Params {
    float x0 = 0, z0 = 0, sizeX = 100, sizeZ = 100;   // baked rectangle (engine x/z, min corner + size)
    int resX = 256, resZ = 256;
    float sun[3] = {0.5f, 0.7f, 0.3f};                // direction TOWARDS the sun (normalised here)
    int sunSamples = 4;
    float sunConeDeg = 1.5f;
    int skyRays = 8;
    float skyDist = 22.0f;                            // geometry AO reach
    float skyTerrainDist = 90.0f;                     // terrain horizon reach
    int threads = 0;                                  // 0 = hardware_concurrency
};

struct Result {
    std::vector<uint8_t> rgba;   // resX * resZ * 4, row 0 = z0 (image top)
    int resX = 0, resZ = 0;
    float yMin = 0, yRange = 1;
};

namespace detail {

inline float dot3(const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

struct Grid {
    float gx0 = 0, gz0 = 0, cell = 8.0f;
    int nx = 0, nz = 0;
    std::vector<uint32_t> start, items;   // CSR: bin -> triangle indices
    float maxY = -1e30f, minY = 1e30f;

    void build(const std::vector<Tri>& tris, float rx0, float rz0, float rx1, float rz1, float margin) {
        gx0 = rx0 - margin; gz0 = rz0 - margin;
        nx = std::max(1, (int)std::ceil((rx1 - rx0 + 2 * margin) / cell));
        nz = std::max(1, (int)std::ceil((rz1 - rz0 + 2 * margin) / cell));
        std::vector<uint32_t> count((size_t)nx * nz + 1, 0);
        auto range = [&](const Tri& t, int& i0, int& i1, int& j0, int& j1) {
            const float mnx = std::min({t.a[0], t.b[0], t.c[0]}), mxx = std::max({t.a[0], t.b[0], t.c[0]});
            const float mnz = std::min({t.a[2], t.b[2], t.c[2]}), mxz = std::max({t.a[2], t.b[2], t.c[2]});
            i0 = std::max(0, (int)std::floor((mnx - gx0) / cell)); i1 = std::min(nx - 1, (int)std::floor((mxx - gx0) / cell));
            j0 = std::max(0, (int)std::floor((mnz - gz0) / cell)); j1 = std::min(nz - 1, (int)std::floor((mxz - gz0) / cell));
        };
        for (const Tri& t : tris) {
            maxY = std::max({maxY, t.a[1], t.b[1], t.c[1]}); minY = std::min({minY, t.a[1], t.b[1], t.c[1]});
            int i0, i1, j0, j1; range(t, i0, i1, j0, j1);
            for (int j = j0; j <= j1; ++j) for (int i = i0; i <= i1; ++i) count[(size_t)j * nx + i]++;
        }
        start.assign((size_t)nx * nz + 1, 0);
        for (size_t k = 0; k < (size_t)nx * nz; ++k) start[k + 1] = start[k] + count[k];
        items.assign(start.back(), 0);
        std::vector<uint32_t> fill(start.begin(), start.end() - 1);
        for (uint32_t ti = 0; ti < (uint32_t)tris.size(); ++ti) {
            int i0, i1, j0, j1; range(tris[ti], i0, i1, j0, j1);
            for (int j = j0; j <= j1; ++j) for (int i = i0; i <= i1; ++i) items[fill[(size_t)j * nx + i]++] = ti;
        }
    }
};

// Moller-Trumbore, two-sided. Returns t or -1.
inline float hitTri(const Tri& T, const float* o, const float* d, float tmax) {
    const float e1[3] = {T.b[0] - T.a[0], T.b[1] - T.a[1], T.b[2] - T.a[2]};
    const float e2[3] = {T.c[0] - T.a[0], T.c[1] - T.a[1], T.c[2] - T.a[2]};
    const float p[3] = {d[1] * e2[2] - d[2] * e2[1], d[2] * e2[0] - d[0] * e2[2], d[0] * e2[1] - d[1] * e2[0]};
    const float det = dot3(e1, p);
    if (std::fabs(det) < 1e-9f) return -1.0f;
    const float inv = 1.0f / det;
    const float s[3] = {o[0] - T.a[0], o[1] - T.a[1], o[2] - T.a[2]};
    const float u = dot3(s, p) * inv;
    if (u < 0.0f || u > 1.0f) return -1.0f;
    const float q[3] = {s[1] * e1[2] - s[2] * e1[1], s[2] * e1[0] - s[0] * e1[2], s[0] * e1[1] - s[1] * e1[0]};
    const float v = dot3(d, q) * inv;
    if (v < 0.0f || u + v > 1.0f) return -1.0f;
    const float t = dot3(e2, q) * inv;
    return (t > 1e-3f && t < tmax) ? t : -1.0f;
}

struct Tracer {
    const std::vector<Tri>& tris;
    const Grid& g;
    const Heightfield* hf;
    std::vector<uint32_t> stamp;
    uint32_t ray = 0;
    Tracer(const std::vector<Tri>& t, const Grid& gr, const Heightfield* h) : tris(t), g(gr), hf(h), stamp(t.size(), 0) {}

    // Transmittance along o + d*t, t in (0, tmax): 1 = fully lit, 0 = blocked.
    float trans(const float* o, const float* d, float tmax, float terrainMax) {
        float tr = 1.0f;
        // terrain first (cheap, and usually the answer behind ridges)
        if (hf && hf->valid()) {
            const float step = std::min(hf->sizeX / (hf->w - 1), hf->sizeZ / (hf->rows - 1)) * 0.5f;
            const float tm = std::min(tmax, terrainMax);
            for (float t = step; t < tm; t += step) {
                const float x = o[0] + d[0] * t, y = o[1] + d[1] * t, z = o[2] + d[2] * t;
                if (y > hf->y0 + hf->ySize + 0.1f) break;
                bool in = false; const float h = hf->sample(x, z, &in);
                if (!in) break;
                if (y < h - 0.05f) return 0.0f;
            }
        }
        if (tris.empty()) return tr;
        if (++ray == 0) { std::fill(stamp.begin(), stamp.end(), 0); ray = 1; }
        // 2D DDA over the bins, in xz
        float px = (o[0] - g.gx0) / g.cell, pz = (o[2] - g.gz0) / g.cell;
        int i = (int)std::floor(px), j = (int)std::floor(pz);
        const int si = d[0] > 0 ? 1 : -1, sj = d[2] > 0 ? 1 : -1;
        const float dx = std::fabs(d[0]) > 1e-9f ? g.cell / std::fabs(d[0]) : 1e30f;
        const float dz = std::fabs(d[2]) > 1e-9f ? g.cell / std::fabs(d[2]) : 1e30f;
        float tx = std::fabs(d[0]) > 1e-9f ? ((si > 0 ? (i + 1 - px) : (px - i)) * dx) : 1e30f;
        float tz = std::fabs(d[2]) > 1e-9f ? ((sj > 0 ? (j + 1 - pz) : (pz - j)) * dz) : 1e30f;
        float tcur = 0.0f;
        while (tcur < tmax) {
            if (i < 0 || j < 0 || i >= g.nx || j >= g.nz) break;
            if (o[1] + d[1] * tcur > g.maxY && d[1] >= 0) break;
            const size_t b = (size_t)j * g.nx + i;
            for (uint32_t k = g.start[b]; k < g.start[b + 1]; ++k) {
                const uint32_t ti = g.items[k];
                if (stamp[ti] == ray) continue;
                stamp[ti] = ray;
                if (hitTri(tris[ti], o, d, tmax) > 0.0f) {
                    tr *= (1.0f - tris[ti].opacity);
                    if (tr < 0.03f) return 0.0f;
                }
            }
            if (tx < tz) { tcur = tx; tx += dx; i += si; } else { tcur = tz; tz += dz; j += sj; }
        }
        return tr;
    }

    // Highest "ground" triangle crossing the vertical at (x, z), or -1e30.
    float groundTop(float x, float z) {
        const int i = (int)std::floor((x - g.gx0) / g.cell), j = (int)std::floor((z - g.gz0) / g.cell);
        if (i < 0 || j < 0 || i >= g.nx || j >= g.nz) return -1e30f;
        const float o[3] = {x, g.maxY + 1.0f, z}, d[3] = {0.0f, -1.0f, 0.0f};
        float best = -1e30f;
        const size_t b = (size_t)j * g.nx + i;
        for (uint32_t k = g.start[b]; k < g.start[b + 1]; ++k) {
            const Tri& T = tris[g.items[k]];
            if (!T.ground) continue;
            const float t = hitTri(T, o, d, 1e30f);
            if (t > 0.0f) best = std::max(best, o[1] - t);
        }
        return best;
    }
};

inline uint32_t hash32(uint32_t x) { x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16; return x; }
inline float rnd(uint32_t& s) { s = hash32(s + 0x9e3779b9U); return (s & 0xffffff) / 16777216.0f; }

} // namespace detail

// Bake. `progress` (optional) is called with 0..1 from the calling thread only.
inline Result Bake(const Heightfield* hf, const std::vector<Tri>& tris, const Params& prm,
                   const std::function<void(float)>& progress = nullptr) {
    using namespace detail;
    Result R; R.resX = std::max(1, prm.resX); R.resZ = std::max(1, prm.resZ);
    R.rgba.assign((size_t)R.resX * R.resZ * 4, 255);
    float sun[3] = {prm.sun[0], prm.sun[1], prm.sun[2]};
    { const float l = std::sqrt(dot3(sun, sun)); if (l > 1e-6f) for (float& v : sun) v /= l; }
    if (sun[1] < 0.02f) sun[1] = 0.02f;
    Grid g; g.build(tris, prm.x0, prm.z0, prm.x0 + prm.sizeX, prm.z0 + prm.sizeZ, 260.0f);
    float yMin = 1e30f, yMax = -1e30f;
    if (hf && hf->valid()) { yMin = hf->y0; yMax = hf->y0 + hf->ySize; }
    if (!tris.empty()) { yMin = std::min(yMin, g.minY); yMax = std::max(yMax, g.maxY); }
    if (yMin > yMax) { yMin = 0; yMax = 1; }
    R.yMin = yMin; R.yRange = std::max(1.0f, yMax - yMin);
    const float sceneTop = std::max(yMax, g.maxY);

    // orthonormal frame around the sun direction for the cone jitter
    float up[3] = {0, 1, 0}; if (std::fabs(sun[1]) > 0.95f) { up[0] = 1; up[1] = 0; }
    float u[3] = {up[1] * sun[2] - up[2] * sun[1], up[2] * sun[0] - up[0] * sun[2], up[0] * sun[1] - up[1] * sun[0]};
    { const float l = std::sqrt(dot3(u, u)); for (float& v : u) v /= l; }
    const float w[3] = {sun[1] * u[2] - sun[2] * u[1], sun[2] * u[0] - sun[0] * u[2], sun[0] * u[1] - sun[1] * u[0]};
    const float cone = std::tan(prm.sunConeDeg * 3.14159265f / 180.0f);

    std::vector<float> sunVis((size_t)R.resX * R.resZ), skyVis(sunVis.size()), ground(sunVis.size());
    const int nThreads = prm.threads > 0 ? prm.threads : std::max(1u, std::thread::hardware_concurrency());
    std::atomic<int> nextRow{0}, doneRows{0};
    auto worker = [&]() {
        Tracer tr(tris, g, hf);
        for (int row; (row = nextRow.fetch_add(1)) < R.resZ;) {
            for (int col = 0; col < R.resX; ++col) {
                uint32_t seed = hash32((uint32_t)(row * 73856093) ^ (uint32_t)(col * 19349663));
                const float cx = prm.x0 + (col + 0.5f) * prm.sizeX / R.resX;
                const float cz = prm.z0 + (row + 0.5f) * prm.sizeZ / R.resZ;
                bool inHf = false;
                float gy = (hf && hf->valid()) ? hf->sample(cx, cz, &inHf) : -1e30f;
                gy = std::max(gy, tr.groundTop(cx, cz));
                if (gy < -1e29f) gy = yMin;
                const size_t idx = (size_t)row * R.resX + col;
                ground[idx] = gy;
                // sun: jittered origins inside the texel, jittered directions inside the cone
                float s = 0.0f;
                for (int k = 0; k < prm.sunSamples; ++k) {
                    const float jx = (rnd(seed) - 0.5f) * prm.sizeX / R.resX, jz = (rnd(seed) - 0.5f) * prm.sizeZ / R.resZ;
                    const float ox = cx + jx, oz = cz + jz;
                    // start just above whichever surface is higher HERE: a brush floor
                    // laid over sunk terrain must not shadow its own texel
                    float oy = std::max((hf && hf->valid()) ? hf->sample(ox, oz) : -1e30f, tr.groundTop(ox, oz));
                    if (oy < -1e29f) oy = gy;
                    oy += 0.3f;
                    const float a = rnd(seed) * 6.2831853f, r = std::sqrt(rnd(seed)) * cone;
                    float d[3] = {sun[0] + (u[0] * std::cos(a) + w[0] * std::sin(a)) * r,
                                  sun[1] + (u[1] * std::cos(a) + w[1] * std::sin(a)) * r,
                                  sun[2] + (u[2] * std::cos(a) + w[2] * std::sin(a)) * r};
                    const float l = std::sqrt(dot3(d, d)); for (float& v : d) v /= l;
                    const float o[3] = {ox, oy, oz};
                    const float tmax = (sceneTop + 2.0f - oy) / std::max(d[1], 0.02f);
                    s += tr.trans(o, d, tmax, tmax);
                }
                sunVis[idx] = s / std::max(1, prm.sunSamples);
                // sky: cosine-weighted hemisphere, rotated per texel
                float v = 0.0f;
                const float rot = rnd(seed) * 6.2831853f;
                for (int k = 0; k < prm.skyRays; ++k) {
                    const float e = (k + 0.5f) / prm.skyRays;
                    const float r = std::sqrt(e), phi = rot + k * 2.3999632f;
                    float d[3] = {r * std::cos(phi), std::sqrt(std::max(0.0f, 1 - e)), r * std::sin(phi)};
                    const float o[3] = {cx, gy + 0.3f, cz};
                    float t = tr.trans(o, d, prm.skyDist, prm.skyTerrainDist);
                    if (t > 0.0f && prm.skyTerrainDist > prm.skyDist) {
                        // beyond the geometry reach only the terrain horizon counts
                        const float o2[3] = {cx + d[0] * prm.skyDist, gy + 0.3f + d[1] * prm.skyDist, cz + d[2] * prm.skyDist};
                        const Heightfield* h = hf;
                        if (h && h->valid()) {
                            const float step = std::min(h->sizeX / (h->w - 1), h->sizeZ / (h->rows - 1));
                            for (float q = 0; q < prm.skyTerrainDist - prm.skyDist; q += step) {
                                const float x = o2[0] + d[0] * q, y = o2[1] + d[1] * q, z = o2[2] + d[2] * q;
                                if (y > h->y0 + h->ySize) break;
                                bool in = false; const float hh = h->sample(x, z, &in);
                                if (!in) break;
                                if (y < hh) { t = 0.0f; break; }
                            }
                        }
                    }
                    v += t;
                }
                skyVis[idx] = v / std::max(1, prm.skyRays);
            }
            doneRows.fetch_add(1);
        }
    };
    std::vector<std::thread> pool;
    for (int t = 1; t < nThreads; ++t) pool.emplace_back(worker);
    // one more worker; the calling thread only reports progress (callbacks stay on it)
    {
        std::thread self(worker);
        while (doneRows.load() < R.resZ) {
            if (progress) progress((float)doneRows.load() / R.resZ);
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        self.join();
    }
    for (auto& t : pool) t.join();
    if (progress) progress(1.0f);

    // soften: 3x3 tent on the visibilities (texel-sized penumbra smoothing)
    auto blur = [&](std::vector<float>& f) {
        std::vector<float> o(f.size());
        for (int z = 0; z < R.resZ; ++z)
            for (int x = 0; x < R.resX; ++x) {
                float acc = 0, wsum = 0;
                for (int dz = -1; dz <= 1; ++dz) for (int dx = -1; dx <= 1; ++dx) {
                    const int xx = std::clamp(x + dx, 0, R.resX - 1), zz = std::clamp(z + dz, 0, R.resZ - 1);
                    const float wt = (dx == 0 ? 2.f : 1.f) * (dz == 0 ? 2.f : 1.f);
                    acc += f[(size_t)zz * R.resX + xx] * wt; wsum += wt;
                }
                o[(size_t)z * R.resX + x] = acc / wsum;
            }
        f.swap(o);
    };
    blur(sunVis); blur(skyVis);
    for (size_t k = 0; k < sunVis.size(); ++k) {
        R.rgba[k * 4 + 0] = (uint8_t)std::lround(std::clamp(sunVis[k], 0.0f, 1.0f) * 255.0f);
        R.rgba[k * 4 + 1] = (uint8_t)std::lround(std::clamp(skyVis[k], 0.0f, 1.0f) * 255.0f);
        R.rgba[k * 4 + 2] = 255;
        R.rgba[k * 4 + 3] = (uint8_t)std::lround(std::clamp((ground[k] - R.yMin) / R.yRange, 0.0f, 1.0f) * 255.0f);
    }
    return R;
}

} // namespace oz::lightmap
