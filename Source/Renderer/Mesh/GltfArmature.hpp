#pragma once
// raylib 5.5 builds a model's bind pose from each joint's WORLD transform, but
// builds animation frames from the joint chain only: whatever sits above the
// skeleton root (the "Armature" node a Blender/FBX2glTF export adds, usually
// -90 degrees about X) is dropped. A posed model then rolls by that amount the
// moment a clip plays - the view-model guns lay on their side. This reads that
// missing parent transform out of the glTF so the frames can be re-based.
#include <raylib.h>
#include <raymath.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace oz {
namespace gltfarm {

// Minimal JSON reader - just enough for the glTF node graph.
struct Json {
    double num = 0.0;
    std::string str;
    std::vector<Json> arr;
    std::map<std::string, Json> obj;
    const Json* Get(const char* k) const {
        auto it = obj.find(k);
        return it == obj.end() ? nullptr : &it->second;
    }
};

inline void Skip(const char*& p, const char* e) {
    while (p < e && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t' || *p == ',' || *p == ':')) ++p;
}
inline std::string ReadString(const char*& p, const char* e) {
    std::string s;
    ++p;
    while (p < e && *p != '"') {
        if (*p == '\\' && p + 1 < e) ++p;   // names only; exact escapes do not matter
        s += *p++;
    }
    if (p < e) ++p;
    return s;
}
inline Json Parse(const char*& p, const char* e, int depth = 0) {
    Json j;
    Skip(p, e);
    if (p >= e || depth > 64) { p = e; return j; }
    if (*p == '{') {
        ++p;
        for (Skip(p, e); p < e && *p != '}'; Skip(p, e)) {
            if (*p != '"') { p = e; return j; }
            std::string k = ReadString(p, e);
            j.obj[k] = Parse(p, e, depth + 1);
        }
        if (p < e) ++p;
    } else if (*p == '[') {
        ++p;
        for (Skip(p, e); p < e && *p != ']'; Skip(p, e)) j.arr.push_back(Parse(p, e, depth + 1));
        if (p < e) ++p;
    } else if (*p == '"') {
        j.str = ReadString(p, e);
    } else {
        const char* b = p;
        while (p < e && !std::strchr(",]} \n\r\t", *p)) ++p;
        j.num = std::atof(std::string(b, p).c_str());
    }
    return j;
}

inline Transform Identity() {
    return Transform{{0, 0, 0}, {0, 0, 0, 1}, {1, 1, 1}};
}

// parent applied on top of child.
inline Transform Combine(const Transform& parent, const Transform& child) {
    Transform r;
    r.translation = Vector3Add(parent.translation,
        Vector3RotateByQuaternion(Vector3Multiply(child.translation, parent.scale), parent.rotation));
    r.rotation = QuaternionMultiply(parent.rotation, child.rotation);
    r.scale = Vector3Multiply(parent.scale, child.scale);
    return r;
}

inline float At(const Json* a, size_t i, float fallback) {
    return (a && i < a->arr.size()) ? (float)a->arr[i].num : fallback;
}

inline Transform NodeLocal(const Json& node) {
    Transform t = Identity();
    if (const Json* m = node.Get("matrix")) {   // column-major, no shear assumed
        Vector3 c0 = {At(m, 0, 1), At(m, 1, 0), At(m, 2, 0)};
        Vector3 c1 = {At(m, 4, 0), At(m, 5, 1), At(m, 6, 0)};
        Vector3 c2 = {At(m, 8, 0), At(m, 9, 0), At(m, 10, 1)};
        t.translation = {At(m, 12, 0), At(m, 13, 0), At(m, 14, 0)};
        t.scale = {Vector3Length(c0), Vector3Length(c1), Vector3Length(c2)};
        c0 = Vector3Normalize(c0); c1 = Vector3Normalize(c1); c2 = Vector3Normalize(c2);
        Matrix rm = MatrixIdentity();
        rm.m0 = c0.x; rm.m1 = c0.y; rm.m2 = c0.z;
        rm.m4 = c1.x; rm.m5 = c1.y; rm.m6 = c1.z;
        rm.m8 = c2.x; rm.m9 = c2.y; rm.m10 = c2.z;
        t.rotation = QuaternionFromMatrix(rm);
        return t;
    }
    const Json* tr = node.Get("translation");
    const Json* ro = node.Get("rotation");
    const Json* sc = node.Get("scale");
    t.translation = {At(tr, 0, 0), At(tr, 1, 0), At(tr, 2, 0)};
    t.rotation = {At(ro, 0, 0), At(ro, 1, 0), At(ro, 2, 0), At(ro, 3, 1)};
    t.scale = {At(sc, 0, 1), At(sc, 1, 1), At(sc, 2, 1)};
    return t;
}

// World transform of everything above the first skin's root joint.
inline bool ParentOfSkeleton(const std::string& json, Transform* out) {
    const char* p = json.data();
    Json doc = Parse(p, p + json.size());
    const Json* nodes = doc.Get("nodes");
    const Json* skins = doc.Get("skins");
    if (!nodes || !skins || skins->arr.empty()) return false;
    const Json* joints = skins->arr[0].Get("joints");
    if (!joints || joints->arr.empty()) return false;

    const int n = (int)nodes->arr.size();
    std::vector<int> parent(n, -1);
    for (int i = 0; i < n; ++i)
        if (const Json* c = nodes->arr[i].Get("children"))
            for (const Json& k : c->arr)
                if (k.num >= 0 && k.num < n) parent[(int)k.num] = i;
    std::vector<bool> isJoint(n, false);
    for (const Json& j : joints->arr)
        if (j.num >= 0 && j.num < n) isJoint[(int)j.num] = true;

    int root = (int)joints->arr[0].num;
    if (root < 0 || root >= n) return false;
    for (int guard = 0; guard < n && parent[root] >= 0 && isJoint[parent[root]]; ++guard)
        root = parent[root];

    Transform acc = Identity();
    int guard = 0;
    for (int i = parent[root]; i >= 0 && guard < n; i = parent[i], ++guard)
        acc = Combine(NodeLocal(nodes->arr[i]), acc);
    *out = acc;
    return true;
}

// Model-space position of the node called `name` (e.g. a weapon's "Magazine" joint).
inline bool NodePosition(const std::string& json, const char* name, Vector3* out) {
    const char* p = json.data();
    Json doc = Parse(p, p + json.size());
    const Json* nodes = doc.Get("nodes");
    if (!nodes) return false;
    const int n = (int)nodes->arr.size();
    std::vector<int> parent(n, -1);
    int found = -1;
    for (int i = 0; i < n; ++i) {
        const Json& node = nodes->arr[i];
        if (const Json* nm = node.Get("name")) if (nm->str == name) found = i;
        if (const Json* c = node.Get("children"))
            for (const Json& k : c->arr)
                if (k.num >= 0 && k.num < n) parent[(int)k.num] = i;
    }
    if (found < 0) return false;
    Transform acc = Identity();
    for (int i = found, guard = 0; i >= 0 && guard < n; i = parent[i], ++guard)
        acc = Combine(NodeLocal(nodes->arr[i]), acc);
    *out = acc.translation;
    return true;
}

// The JSON part of a .gltf or .glb on disk.
inline std::string ReadGltfJson(const std::string& path) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return {};
    std::string out;
    unsigned char head[20];
    const size_t got = std::fread(head, 1, sizeof(head), f);
    if (got == sizeof(head) && std::memcmp(head, "glTF", 4) == 0) {
        const uint32_t len = head[12] | (head[13] << 8) | (head[14] << 16) | ((uint32_t)head[15] << 24);
        if (len > 0 && len < (64u << 20)) {
            out.resize(len);
            if (std::fread(&out[0], 1, len, f) != len) out.clear();
        }
    } else if (got > 0 && head[0] == '{') {
        std::fseek(f, 0, SEEK_SET);
        char buf[4096];
        for (size_t r; (r = std::fread(buf, 1, sizeof(buf), f)) > 0;) out.append(buf, r);
    }
    std::fclose(f);
    return out;
}

} // namespace gltfarm

// Re-base model-space animation poses (one array per frame) under `parent`.
inline void ApplyArmature(const Transform& parent, Transform** framePoses, int frames, int bones) {
    for (int f = 0; f < frames; ++f)
        for (int b = 0; b < bones; ++b)
            framePoses[f][b] = gltfarm::Combine(parent, framePoses[f][b]);
}

} // namespace oz
