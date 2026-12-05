#include "FbxLoader.hpp"

#include "../../miniz/miniz.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <unordered_map>

namespace oz::fbx {
namespace {

// ---------------------------------------------------------------------------
// BinFBX node tree
// ---------------------------------------------------------------------------
struct Prop {
    char type = 0;
    std::vector<double> nums;    // scalars and numeric arrays, as doubles
    std::vector<int64_t> ints;   // integer arrays kept exact (indices)
    std::string str;             // 'S' / 'R'
};

struct Node {
    std::string name;
    std::vector<Prop> props;
    std::vector<Node> children;

    const Node* find(const char* n) const {
        for (const auto& c : children)
            if (c.name == n) return &c;
        return nullptr;
    }
    // First numeric value of a child node, or `def`.
    double num(const char* n, double def = 0.0) const {
        const Node* c = find(n);
        if (!c || c->props.empty() || c->props[0].nums.empty()) return def;
        return c->props[0].nums[0];
    }
};

struct Reader {
    const uint8_t* d = nullptr;
    size_t size = 0;
    bool big = false;            // FBX >= 7500 uses 64-bit node header fields
    std::string err;

    bool fail(const char* msg) {
        if (err.empty()) err = msg;
        return false;
    }
    bool u8(size_t& o, uint8_t& v) {
        if (o + 1 > size) return fail("truncated byte");
        v = d[o++];
        return true;
    }
    bool u32(size_t& o, uint32_t& v) {
        if (o + 4 > size) return fail("truncated u32");
        std::memcpy(&v, d + o, 4);
        o += 4;
        return true;
    }
    bool u64(size_t& o, uint64_t& v) {
        if (o + 8 > size) return fail("truncated u64");
        std::memcpy(&v, d + o, 8);
        o += 8;
        return true;
    }
    bool bytes(size_t& o, size_t n, const uint8_t*& p) {
        if (o + n > size) return fail("truncated blob");
        p = d + o;
        o += n;
        return true;
    }

    bool prop(size_t& o, Prop& p) {
        uint8_t t = 0;
        if (!u8(o, t)) return false;
        p.type = (char)t;
        switch (p.type) {
            case 'Y': { uint16_t v; if (o + 2 > size) return fail("truncated i16");
                        std::memcpy(&v, d + o, 2); o += 2; p.nums.push_back((int16_t)v); return true; }
            case 'C': { uint8_t v; if (!u8(o, v)) return false; p.nums.push_back(v); return true; }
            case 'I': { uint32_t v; if (!u32(o, v)) return false; p.nums.push_back((int32_t)v); return true; }
            case 'F': { uint32_t v; if (!u32(o, v)) return false; float f; std::memcpy(&f, &v, 4);
                        p.nums.push_back(f); return true; }
            case 'D': { uint64_t v; if (!u64(o, v)) return false; double f; std::memcpy(&f, &v, 8);
                        p.nums.push_back(f); return true; }
            case 'L': { uint64_t v; if (!u64(o, v)) return false; p.nums.push_back((double)(int64_t)v);
                        p.ints.push_back((int64_t)v); return true; }
            case 'S':
            case 'R': {
                uint32_t n = 0;
                if (!u32(o, n)) return false;
                const uint8_t* p8 = nullptr;
                if (!bytes(o, n, p8)) return false;
                if (p.type == 'S') p.str.assign((const char*)p8, n);
                return true;
            }
            case 'f': case 'd': case 'l': case 'i': case 'b': {
                uint32_t n = 0, enc = 0, clen = 0;
                if (!u32(o, n) || !u32(o, enc) || !u32(o, clen)) return false;
                const uint8_t* src = nullptr;
                if (!bytes(o, clen, src)) return false;
                // Element size per type: 'i' is int32 (4), NOT 1. Getting this
                // wrong shrinks the output buffer and mz_uncompress fails with
                // MZ_BUF_ERROR on every index array.
                const size_t elem = (p.type == 'f' || p.type == 'i') ? 4
                                  : (p.type == 'd' || p.type == 'l') ? 8
                                                                     : 1;   // 'b'
                std::vector<uint8_t> plain((size_t)n * elem);
                if (enc == 1) {
                    mz_ulong dstLen = (mz_ulong)plain.size();
                    if (mz_uncompress(plain.data(), &dstLen, src, clen) != MZ_OK)
                        return fail("deflate failed on an array property");
                    if (dstLen != plain.size()) return fail("deflate size mismatch");
                } else {
                    if (clen < plain.size()) return fail("short raw array");
                    std::memcpy(plain.data(), src, plain.size());
                }
                p.nums.reserve(n);
                if (p.type == 'i' || p.type == 'l') p.ints.reserve(n);
                for (uint32_t k = 0; k < n; k++) {
                    if (p.type == 'f') { float v; std::memcpy(&v, plain.data() + k * 4, 4); p.nums.push_back(v); }
                    else if (p.type == 'd') { double v; std::memcpy(&v, plain.data() + k * 8, 8); p.nums.push_back(v); }
                    else if (p.type == 'b') { p.nums.push_back(plain[k]); }
                    else if (p.type == 'i') { int32_t v; std::memcpy(&v, plain.data() + k * 4, 4);
                                              p.nums.push_back(v); p.ints.push_back(v); }
                    else { int64_t v; std::memcpy(&v, plain.data() + k * 8, 8);
                           p.nums.push_back((double)v); p.ints.push_back(v); }
                }
                return true;
            }
            default:
                return fail("unknown property type");
        }
    }

    // Consumes one node record. `isNull` is set when this was the sentinel that
    // terminates a child list; the caller stops there.
    bool node(size_t& o, Node& n, bool& isNull, int depth) {
        if (depth > 64) return fail("node nesting too deep");
        uint64_t endOff = 0, nprops = 0, plen = 0;
        if (big) { if (!u64(o, endOff) || !u64(o, nprops) || !u64(o, plen)) return false; }
        else { uint32_t a = 0, b = 0, c = 0;
               if (!u32(o, a) || !u32(o, b) || !u32(o, c)) return false;
               endOff = a; nprops = b; plen = c; }
        uint8_t nameLen = 0;
        if (!u8(o, nameLen)) return false;
        if (endOff == 0 || nameLen == 0) { isNull = true; return true; }
        isNull = false;
        const uint8_t* np = nullptr;
        if (!bytes(o, nameLen, np)) return false;
        n.name.assign((const char*)np, nameLen);
        n.props.resize((size_t)nprops);
        for (uint64_t i = 0; i < nprops; i++)
            if (!prop(o, n.props[(size_t)i])) return false;
        const size_t end = (size_t)endOff;
        if (end > size) return fail("node end past EOF");
        while (o < end) {
            Node c;
            bool isNullChild = false;
            if (!node(o, c, isNullChild, depth + 1)) return false;
            if (isNullChild) break;
            if (o > end) return fail("child overran parent");
            n.children.push_back(std::move(c));
        }
        o = end;
        return true;
    }
};

// ---------------------------------------------------------------------------
// Minimal double-precision transforms
// ---------------------------------------------------------------------------
struct Mat4 {
    double m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

    static Mat4 translate(const double t[3]) {
        Mat4 r;
        // Row-major, COLUMN-vector convention: translation lives in the 4th
        // column (indices 3, 7, 11). Writing it to 12..14 is the row-vector form
        // and silently drops the translation for every point() call.
        r.m[3] = t[0]; r.m[7] = t[1]; r.m[11] = t[2];
        return r;
    }
    static Mat4 scale(const double s[3]) {
        Mat4 r;
        r.m[0] = s[0]; r.m[5] = s[1]; r.m[10] = s[2];
        return r;
    }
    // Euler degrees. FBX's default order is XYZ, i.e. X applied first, so for
    // column vectors R = Rz * Ry * Rx. Every shipped pack uses a single-axis
    // rotation, where all orders agree - the order only matters for content we
    // have not seen, and this is stated rather than silently assumed.
    static Mat4 rotateDeg(const double e[3]) {
        const double k = 3.14159265358979323846 / 180.0;
        const double cx = std::cos(e[0] * k), sx = std::sin(e[0] * k);
        const double cy = std::cos(e[1] * k), sy = std::sin(e[1] * k);
        const double cz = std::cos(e[2] * k), sz = std::sin(e[2] * k);
        Mat4 rx, ry, rz;
        rx.m[5] = cx; rx.m[6] = -sx; rx.m[9] = sx; rx.m[10] = cx;
        ry.m[0] = cy; ry.m[2] = sy; ry.m[8] = -sy; ry.m[10] = cy;
        rz.m[0] = cz; rz.m[1] = -sz; rz.m[4] = sz; rz.m[5] = cz;
        return mul(rz, mul(ry, rx));
    }
    static Mat4 mul(const Mat4& a, const Mat4& b) {
        Mat4 r;
        for (int i = 0; i < 4; i++)
            for (int j = 0; j < 4; j++) {
                double s = 0;
                for (int k = 0; k < 4; k++) s += a.m[i * 4 + k] * b.m[k * 4 + j];
                r.m[i * 4 + j] = s;
            }
        return r;
    }
    void point(const double v[3], double out[3]) const {
        out[0] = m[0] * v[0] + m[1] * v[1] + m[2]  * v[2] + m[3];
        out[1] = m[4] * v[0] + m[5] * v[1] + m[6]  * v[2] + m[7];
        out[2] = m[8] * v[0] + m[9] * v[1] + m[10] * v[2] + m[11];
    }
    void dir(const double v[3], double out[3]) const {
        out[0] = m[0] * v[0] + m[1] * v[1] + m[2]  * v[2];
        out[1] = m[4] * v[0] + m[5] * v[1] + m[6]  * v[2];
        out[2] = m[8] * v[0] + m[9] * v[1] + m[10] * v[2];
    }
};

struct Vec3d {
    double v[3] = {0, 0, 0};
};
struct Vec3f {
    float v[3] = {0, 0, 0};
};

bool readVec3(const Node* n, double out[3]) {
    if (!n || n->props.empty()) return false;
    const auto& nums = n->props[0].nums;
    if (nums.size() < 3) return false;
    out[0] = nums[0]; out[1] = nums[1]; out[2] = nums[2];
    return true;
}

// Properties70 entry, e.g. P: "Lcl Rotation", "Lcl Rotation", "", "A", -90,0,0
bool prop70(const Node* props70, const char* key, std::vector<double>& out) {
    if (!props70) return false;
    for (const auto& p : props70->children) {
        if (p.name != "P" || p.props.size() < 5) continue;
        if (p.props[0].str != key) continue;
        out.clear();
        // props[1..3] are type/label/flags; the value starts at props[4].
        for (size_t i = 4; i < p.props.size(); i++)
            for (double d : p.props[i].nums) out.push_back(d);
        return !out.empty();
    }
    return false;
}

std::string cleanName(const std::string& s) {
    // FBX names carry "\x00\x01<Class>" suffixes ("tree\x00\x01Model").
    const size_t z = s.find('\0');
    return z == std::string::npos ? s : s.substr(0, z);
}

std::string lowerExt(const std::string& s) {
    std::string o = s;
    for (char& c : o)
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    return o;
}

}  // namespace

std::string ResolveTextureFilename(const std::string& authored,
                                   const std::string& baseDir) {
    if (authored.empty()) return {};
    // Both separators: FBX from Windows keeps '\\' even when opened on POSIX.
    size_t cut = authored.find_last_of("\\/");
    std::string file = (cut == std::string::npos) ? authored : authored.substr(cut + 1);
    if (file.empty()) return {};
    // Plain fopen, not raylib's IsPathFile: this file must stay raylib-free so
    // the parser is unit-testable headlessly.
    auto exists = [](const std::string& p) {
        FILE* f = std::fopen(p.c_str(), "rb");
        if (!f) return false;
        std::fclose(f);
        return true;
    };
    if (!baseDir.empty()) {
        std::string dir = baseDir;
        if (dir.back() != '/' && dir.back() != '\\') dir += '/';
        std::string candidate = dir + file;
        if (exists(candidate)) return candidate;
        // Case-insensitive fallback: packs authored on Windows.
        std::string lowerFile = lowerExt(file);
        std::string lowerCand = dir + lowerFile;
        if (lowerCand != candidate && exists(lowerCand)) return lowerCand;
    }
    return file;
}

namespace {

struct Geom {
    int64_t id = 0;
    std::string name;
    const Node* node = nullptr;
};

struct Model {
    int64_t id = 0;
    std::string name;
    int64_t parent = 0;
    Mat4 local;                 // Lcl T*R*S
    bool hasLocal = false;
    std::vector<int64_t> materials;   // in connection order
};

}  // namespace

bool LoadFromMemory(const uint8_t* data, size_t size, const std::string& baseDir,
                    MeshData& out, std::string* err) {
    out = MeshData{};
    auto setErr = [&](const std::string& m) { if (err) *err = m; return false; };

    static const char kMagic[] = "Kaydara FBX Binary  ";
    if (size < 27 || std::memcmp(data, kMagic, 20) != 0)
        return setErr("not a binary FBX (raylib cannot read FBX either; this loader "
                      "handles the binary 7.x form only)");

    Reader r;
    r.d = data;
    r.size = size;
    uint32_t version = 0;
    std::memcpy(&version, data + 23, 4);
    if (version < 7000 || version >= 8000)
        return setErr("unsupported FBX version " + std::to_string(version));
    r.big = (version >= 7500);

    std::vector<Node> roots;
    size_t o = 27;
    while (o + (r.big ? 25u : 13u) <= size) {
        Node n;
        bool isNull = false;
        if (!r.node(o, n, isNull, 0)) return setErr("parse error: " + r.err);
        if (isNull) break;
        roots.push_back(std::move(n));
    }
    if (roots.empty()) return setErr("no top-level nodes");

    Node root;
    root.children = std::move(roots);
    const Node* objects = root.find("Objects");
    const Node* conns = root.find("Connections");
    if (!objects) return setErr("no Objects section");

    // ---- units and axis ------------------------------------------------
    double unitScale = 1.0;      // FBX: 1.0 == centimetres
    int upAxis = 1;              // 1 = Y, 2 = Z
    if (const Node* gs = root.find("GlobalSettings")) {
        const Node* p70 = gs->find("Properties70");
        std::vector<double> v;
        if (prop70(p70, "UnitScaleFactor", v) && v[0] > 0.0) unitScale = v[0];
        if (prop70(p70, "UpAxis", v)) upAxis = (int)v[0];
    }
    const double unitToMetres = unitScale / 100.0;   // 1 cm == 0.01 m

    // ---- objects -------------------------------------------------------
    std::vector<Geom> geoms;
    std::unordered_map<int64_t, Model> models;
    std::unordered_map<int64_t, std::string> materialName;
    std::unordered_map<int64_t, bool> materialTwoSided;
    std::unordered_map<int64_t, std::string> texturePath;   // id -> resolved
    for (const auto& obj : objects->children) {
        if (obj.props.empty()) continue;
        const int64_t id = obj.props[0].ints.empty()
                               ? (int64_t)obj.props[0].nums[0]
                               : obj.props[0].ints[0];
        const std::string name = obj.props.size() > 1 ? cleanName(obj.props[1].str) : "";
        if (obj.name == "Geometry") {
            Geom g;
            g.id = id;
            g.name = name;
            g.node = &obj;
            geoms.push_back(g);
        } else if (obj.name == "Model") {
            Model m;
            m.id = id;
            m.name = name;
            const Node* p70 = obj.find("Properties70");
            std::vector<double> v;
            double t[3] = {0, 0, 0}, rot[3] = {0, 0, 0}, s[3] = {1, 1, 1};
            if (prop70(p70, "Lcl Translation", v) && v.size() >= 3) { t[0] = v[0]; t[1] = v[1]; t[2] = v[2]; }
            if (prop70(p70, "Lcl Rotation", v) && v.size() >= 3) { rot[0] = v[0]; rot[1] = v[1]; rot[2] = v[2]; }
            if (prop70(p70, "Lcl Scaling", v) && v.size() >= 3) { s[0] = v[0]; s[1] = v[1]; s[2] = v[2]; }
            m.local = Mat4::mul(Mat4::translate(t),
                                Mat4::mul(Mat4::rotateDeg(rot), Mat4::scale(s)));
            m.hasLocal = true;
            models[id] = m;
        } else if (obj.name == "Material") {
            materialName[id] = name;
            // Two-sided flag, when the file states one. FBX spells it
            // `DoubleSided` (a bool property in Properties70); a few exporters
            // use `TwoSided`. A material that does not declare it is still
            // treated as two-sided when it is alpha-cutout - see materialFor.
            std::vector<double> v;
            const Node* p70 = obj.find("Properties70");
            if ((prop70(p70, "DoubleSided", v) || prop70(p70, "TwoSided", v)) &&
                !v.empty() && v[0] != 0.0)
                materialTwoSided[id] = true;
        } else if (obj.name == "Texture") {
            std::string authored;
            if (const Node* rel = obj.find("RelativeFilename"); rel && !rel->props.empty())
                authored = rel->props[0].str;
            if (authored.empty())
                if (const Node* fn = obj.find("FileName"); fn && !fn->props.empty())
                    authored = fn->props[0].str;
            texturePath[id] = ResolveTextureFilename(authored, baseDir);
        } else if (obj.name == "NodeAttribute") {
            // not used: no skinning
        }
    }
    if (geoms.empty()) return setErr("no Geometry objects");

    // Material -> texture, by connection property name.
    struct MatTex { std::string diffuse, emissive, normal; double emissiveScale = 1.0;
                    bool transparent = false; };
    std::unordered_map<int64_t, MatTex> matTex;
    std::unordered_map<int64_t, int64_t> geomModel;   // geom -> owning model
    std::unordered_map<int64_t, int64_t> modelParent;

    if (conns) {
        for (const auto& c : conns->children) {
            if (c.name != "C" || c.props.size() < 3) continue;
            const std::string kind = c.props[0].str;
            auto asId = [](const Prop& p) -> int64_t {
                if (!p.ints.empty()) return p.ints[0];
                return p.nums.empty() ? 0 : (int64_t)p.nums[0];
            };
            const int64_t child = asId(c.props[1]);
            const int64_t parent = asId(c.props[2]);
            const std::string prop = c.props.size() > 3 ? c.props[3].str : "";
            if (kind == "OO") {
                if (models.count(parent)) {
                    if (geoms.end() != std::find_if(geoms.begin(), geoms.end(),
                                                    [&](const Geom& g) { return g.id == child; }))
                        geomModel[child] = parent;
                    else if (materialName.count(child))
                        models[parent].materials.push_back(child);
                    else if (models.count(child))
                        modelParent[child] = parent;
                } else if (models.count(child) && parent != 0) {
                    modelParent[child] = parent;
                }
            } else if (kind == "OP" && materialName.count(parent)) {
                // `TransparencyFactor`/`TransparentColor` names the alpha, usually
                // against the SAME file as the diffuse. Mark it before the path
                // lookup, because those connections carry a texture id too.
                if (prop == "TransparencyFactor" || prop == "TransparentColor")
                    matTex[parent].transparent = true;
                auto tit = texturePath.find(child);
                if (tit == texturePath.end() || tit->second.empty()) continue;
                MatTex& mt = matTex[parent];
                if (prop == "DiffuseColor") mt.diffuse = tit->second;
                else if (prop == "EmissiveColor") mt.emissive = tit->second;
                else if (prop == "NormalMap") mt.normal = tit->second;
            }
        }
    }

    // EmissiveFactor, when the file authors one (the lights material does).
    for (const auto& obj : objects->children) {
        if (obj.name != "Material" || obj.props.empty()) continue;
        const int64_t id = obj.props[0].ints.empty() ? (int64_t)obj.props[0].nums[0]
                                                     : obj.props[0].ints[0];
        std::vector<double> v;
        if (prop70(obj.find("Properties70"), "EmissiveFactor", v) && !v.empty()) {
            double best = 0.0;
            for (double d : v) best = std::max(best, d);
            if (best > 0.0) matTex[id].emissiveScale = best;
        }
    }

    auto worldOf = [&](int64_t modelId) {
        Mat4 world;
        int guard = 0;
        for (int64_t cur = modelId; cur != 0 && guard++ < 64;) {
            auto it = models.find(cur);
            if (it == models.end()) break;
            world = Mat4::mul(it->second.local, world);
            auto pit = modelParent.find(cur);
            cur = (pit == modelParent.end()) ? 0 : pit->second;
        }
        return world;
    };

    // ---- emit ----------------------------------------------------------
    // One output material per FBX material id, created on first use so the
    // order follows the geometry.
    std::unordered_map<int64_t, int> outMat;
    auto materialFor = [&](int64_t fbId) {
        auto it = outMat.find(fbId);
        if (it != outMat.end()) return it->second;
        Material m;
        auto nit = materialName.find(fbId);
        m.name = (nit == materialName.end()) ? "" : nit->second;
        auto tit = matTex.find(fbId);
        if (tit != matTex.end()) {
            m.diffuse = tit->second.diffuse;
            m.emissive = tit->second.emissive;
            m.normal = tit->second.normal;
            m.emissiveScale = (float)tit->second.emissiveScale;
            // FBX's TransparencyFactor means "the diffuse alpha is a mask".
            if (tit->second.transparent) m.alphaCutoff = 0.5f;
        }
        // A declared DoubleSided wins; otherwise a cut-out mask implies it,
        // because a masked material is a foliage/decoration CARD - one plane,
        // no back geometry - and culling it makes the object disappear from
        // whichever side the author did not model.
        auto ts = materialTwoSided.find(fbId);
        m.doubleSided = (ts != materialTwoSided.end() && ts->second) || m.alphaCutoff > 0.0f;
        const int idx = (int)out.materials.size();
        out.materials.push_back(std::move(m));
        outMat[fbId] = idx;
        return idx;
    };
    auto defaultMaterial = [&]() {
        auto it = outMat.find(0);
        if (it != outMat.end()) return it->second;
        Material m;
        m.name = "default";
        const int idx = (int)out.materials.size();
        out.materials.push_back(std::move(m));
        outMat[0] = idx;
        return idx;
    };

    // Accumulate triangles per output material, then concatenate so every group
    // is one contiguous index range.
    std::vector<std::vector<float>> mtPos, mtNrm, mtUv;
    std::vector<uint32_t> mtCount;

    double lo[3] = {1e30, 1e30, 1e30}, hi[3] = {-1e30, -1e30, -1e30};
    int totalTris = 0;

    for (const Geom& g : geoms) {
        const Node* gn = g.node;
        const Node* vnode = gn->find("Vertices");
        const Node* pnode = gn->find("PolygonVertexIndex");
        if (!vnode || !pnode || vnode->props.empty() || pnode->props.empty()) continue;
        const std::vector<double>& vraw = vnode->props[0].nums;
        const std::vector<double>* praw = nullptr;
        if (!pnode->props[0].ints.empty()) {
            // copy into a double view once
            static thread_local std::vector<double> tmp;
            tmp.assign(pnode->props[0].ints.begin(), pnode->props[0].ints.end());
            praw = &tmp;
        } else {
            praw = &pnode->props[0].nums;
        }
        const std::vector<double>& poly = *praw;
        if (vraw.size() < 3 || poly.empty()) continue;
        const size_t vcount = vraw.size() / 3;

        // UV layer
        const std::vector<double>* uv = nullptr;
        const std::vector<double>* uvIdx = nullptr;
        const Node* uvLayer = gn->find("LayerElementUV");
        std::string uvMap = "ByPolygonVertex";
        std::string uvRef = "IndexToDirect";
        if (uvLayer) {
            if (const Node* u = uvLayer->find("UV"); u && !u->props.empty()) uv = &u->props[0].nums;
            if (const Node* ui = uvLayer->find("UVIndex"); ui && !ui->props.empty()) uvIdx = &ui->props[0].nums;
            if (const Node* m = uvLayer->find("MappingInformationType"); m && !m->props.empty()) uvMap = m->props[0].str;
            if (const Node* rf = uvLayer->find("ReferenceInformationType"); rf && !rf->props.empty()) uvRef = rf->props[0].str;
        }

        // Normal layer
        const std::vector<double>* nrm = nullptr;
        const std::vector<double>* nrmIdx = nullptr;
        std::string nrmMap = "ByPolygonVertex";
        if (const Node* nl = gn->find("LayerElementNormal")) {
            if (const Node* n = nl->find("Normals"); n && !n->props.empty()) nrm = &n->props[0].nums;
            if (const Node* ni = nl->find("NormalsIndex"); ni && !ni->props.empty()) nrmIdx = &ni->props[0].nums;
            if (const Node* m = nl->find("MappingInformationType"); m && !m->props.empty()) nrmMap = m->props[0].str;
        }

        // Material layer (local slot per polygon)
        std::vector<double> localMat;
        std::string matMap = "AllSame";
        if (const Node* ml = gn->find("LayerElementMaterial")) {
            if (const Node* md = ml->find("Materials"); md && !md->props.empty()) localMat = md->props[0].nums;
            if (const Node* m = ml->find("MappingInformationType"); m && !m->props.empty()) matMap = m->props[0].str;
        }

        auto mid = geomModel.find(g.id);
        const int64_t modelId = (mid == geomModel.end()) ? 0 : mid->second;
        const Mat4 world = modelId ? worldOf(modelId) : Mat4{};
        const std::vector<int64_t>* modelMats = nullptr;
        if (modelId) {
            auto mit = models.find(modelId);
            if (mit != models.end()) modelMats = &mit->second.materials;
        }

        const double unit = unitToMetres;
        size_t pv = 0;          // polygon-vertex cursor
        int polyIndex = 0;
        while (pv < poly.size()) {
            // One polygon: vertices until a negative index (bitwise NOT = last).
            size_t cornerStart = pv;
            size_t corners = 0;
            while (pv < poly.size()) {
                const double raw = poly[pv++];
                corners++;
                if (raw < 0) break;
            }
            if (corners < 3) { polyIndex++; continue; }

            int slot = 0;
            if (matMap == "ByPolygon" && polyIndex < (int)localMat.size())
                slot = (int)localMat[(size_t)polyIndex];
            else if (!localMat.empty())
                slot = (int)localMat[0];
            int64_t fbMatId = 0;
            if (modelMats && slot >= 0 && slot < (int)modelMats->size())
                fbMatId = (*modelMats)[(size_t)slot];
            const int om = fbMatId ? materialFor(fbMatId) : defaultMaterial();
            if ((size_t)om >= mtPos.size()) {
                mtPos.resize((size_t)om + 1);
                mtNrm.resize((size_t)om + 1);
                mtUv.resize((size_t)om + 1);
                mtCount.resize((size_t)om + 1, 0);
            }

            auto corner = [&](size_t c, double outPos[3], double outNrm[3], double outUv[2]) {
                const size_t pvi = cornerStart + c;
                const double raw = poly[pvi];
                const int64_t vi = (raw < 0) ? (int64_t)(-raw - 1.0) : (int64_t)raw;
                double p[3] = {0, 0, 0};
                if (vi >= 0 && (size_t)vi < vcount) {
                    p[0] = vraw[(size_t)vi * 3 + 0];
                    p[1] = vraw[(size_t)vi * 3 + 1];
                    p[2] = vraw[(size_t)vi * 3 + 2];
                }
                world.point(p, outPos);
                outPos[0] *= unit; outPos[1] *= unit; outPos[2] *= unit;

                outNrm[0] = outNrm[1] = outNrm[2] = 0.0;
                if (nrm && nrmMap == "ByPolygonVertex") {
                    size_t ni = pvi;
                    if (nrmIdx && pvi < nrmIdx->size()) ni = (size_t)(*nrmIdx)[pvi];
                    if (ni * 3 + 2 < nrm->size()) {
                        double n[3] = {(*nrm)[ni * 3], (*nrm)[ni * 3 + 1], (*nrm)[ni * 3 + 2]};
                        world.dir(n, outNrm);
                        // The object carries scale 100 (cm), so the rotated normal
                        // is 100 long: normalise or the lit shader sees a length
                        // that no longer means "unit".
                        double len = std::sqrt(outNrm[0]*outNrm[0] + outNrm[1]*outNrm[1] +
                                                outNrm[2]*outNrm[2]);
                        if (len > 1e-9) { outNrm[0] /= len; outNrm[1] /= len; outNrm[2] /= len; }
                        else { outNrm[0] = outNrm[1] = outNrm[2] = 0.0; }
                    }
                }

                outUv[0] = outUv[1] = 0.0;
                if (uv) {
                    size_t ui = pvi;
                    if (uvMap == "ByPolygonVertex") {
                        if (uvRef != "Direct" && uvIdx && pvi < uvIdx->size())
                            ui = (size_t)(*uvIdx)[pvi];
                    } else if (uvMap == "ByControlPoint") {
                        ui = (size_t)vi;
                        if (uvRef != "Direct" && uvIdx && ui < uvIdx->size())
                            ui = (size_t)(*uvIdx)[ui];
                    }
                    if (ui * 2 + 1 < uv->size()) {
                        outUv[0] = (float)(*uv)[ui * 2];
                        // FBX (and every DCC that exports it) puts V=0 at the
                        // BOTTOM of the texture; raylib samples with V=0 at the
                        // TOP. Without this flip every material samples the
                        // mirrored row - for the Christmas tree the bough sprite
                        // (top-right quadrant) landed on the red bauble field
                        // (bottom-right), so the whole tree came out red.
                        outUv[1] = 1.0f - (float)(*uv)[ui * 2 + 1];
                    }
                }
            };

            // Fan-triangulate (polygons in these packs are tris/quads).
            double p0[3], n0[3], u0[2];
            corner(0, p0, n0, u0);
            for (size_t c = 1; c + 1 < corners; c++) {
                double p1[3], n1[3], u1[2], p2[3], n2[3], u2[2];
                corner(c, p1, n1, u1);
                corner(c + 1, p2, n2, u2);
                if (n0[0] == 0 && n0[1] == 0 && n0[2] == 0) {
                    // Derive a face normal when the layer is absent.
                    double ax = p1[0] - p0[0], ay = p1[1] - p0[1], az = p1[2] - p0[2];
                    double bx = p2[0] - p0[0], by = p2[1] - p0[1], bz = p2[2] - p0[2];
                    double nx = ay * bz - az * by, ny = az * bx - ax * bz, nz = ax * by - ay * bx;
                    double len = std::sqrt(nx * nx + ny * ny + nz * nz);
                    if (len > 1e-9) { nx /= len; ny /= len; nz /= len; }
                    n0[0] = (float)nx; n0[1] = (float)ny; n0[2] = (float)nz;
                }
                const double pts[3][3] = {{p0[0], p0[1], p0[2]}, {p1[0], p1[1], p1[2]},
                                          {p2[0], p2[1], p2[2]}};
                const double nrs[3][3] = {{n0[0], n0[1], n0[2]}, {n1[0], n1[1], n1[2]},
                                          {n2[0], n2[1], n2[2]}};
                const double uvs[3][2] = {{u0[0], u0[1]}, {u1[0], u1[1]}, {u2[0], u2[1]}};
                for (int k = 0; k < 3; k++) {
                    mtPos[(size_t)om].insert(mtPos[(size_t)om].end(), pts[k], pts[k] + 3);
                    mtNrm[(size_t)om].insert(mtNrm[(size_t)om].end(), nrs[k], nrs[k] + 3);
                    mtUv[(size_t)om].insert(mtUv[(size_t)om].end(), uvs[k], uvs[k] + 2);
                    for (int a = 0; a < 3; a++) {
                        lo[a] = std::min(lo[a], pts[k][a]);
                        hi[a] = std::max(hi[a], pts[k][a]);
                    }
                }
                mtCount[(size_t)om] += 3;
                totalTris++;
            }
            polyIndex++;
        }
    }

    if (totalTris == 0) return setErr("geometry produced no triangles");

    // Concatenate the per-material runs.
    for (size_t m = 0; m < mtPos.size(); m++) {
        const uint32_t first = (uint32_t)(out.indices.size() / 1);
        const size_t baseVertex = out.positions.size() / 3;
        out.positions.insert(out.positions.end(), mtPos[m].begin(), mtPos[m].end());
        out.normals.insert(out.normals.end(), mtNrm[m].begin(), mtNrm[m].end());
        out.uvs.insert(out.uvs.end(), mtUv[m].begin(), mtUv[m].end());
        const uint32_t vn = (uint32_t)(mtPos[m].size() / 3);
        for (uint32_t i = 0; i < vn; i++) out.indices.push_back((uint32_t)baseVertex + i);
        if (vn == 0) continue;

        // The groups must cover every material slot in `materials`, because the
        // raylib model is built with one mesh per slot; an empty slot still
        // needs a (zero-length) group so indices line up.
        Group grp;
        grp.first = first;
        grp.count = vn;
        grp.material = (int)m;
        out.groups.push_back(grp);
    }

    // Axis conversion LAST: GlobalSettings describes the scene, and these files
    // already carry the Z-up->Y-up rotation on their object.
    if (upAxis == 2) {
        for (size_t i = 0; i + 2 < out.positions.size(); i += 3) {
            const float y = out.positions[i + 1], z = out.positions[i + 2];
            out.positions[i + 1] = z;
            out.positions[i + 2] = -y;
        }
        for (size_t i = 0; i + 2 < out.normals.size(); i += 3) {
            const float y = out.normals[i + 1], z = out.normals[i + 2];
            out.normals[i + 1] = z;
            out.normals[i + 2] = -y;
        }
        const float t0 = lo[1], t1 = lo[2];
        lo[1] = t1; lo[2] = -t0;
        const float t2 = hi[1], t3 = hi[2];
        hi[1] = t3; hi[2] = -t2;
    }

    out.vertexCount = (int)(out.positions.size() / 3);
    out.triangleCount = totalTris;
    out.geometryCount = (int)geoms.size();
    for (int a = 0; a < 3; a++) {
        out.boundsMin[a] = (float)lo[a];
        out.boundsMax[a] = (float)hi[a];
    }
    return true;
}

bool Load(const std::string& path, MeshData& out, std::string* err) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        if (err) *err = "cannot open '" + path + "'";
        return false;
    }
    std::vector<uint8_t> buf((std::istreambuf_iterator<char>(f)),
                             std::istreambuf_iterator<char>());
    if (buf.empty()) {
        if (err) *err = "empty file '" + path + "'";
        return false;
    }
    std::string dir;
    const size_t slash = path.find_last_of("/\\");
    if (slash != std::string::npos) dir = path.substr(0, slash);
    if (!LoadFromMemory(buf.data(), buf.size(), dir, out, err)) return false;
    out.sourcePath = path;
    return true;
}

}  // namespace oz::fbx
