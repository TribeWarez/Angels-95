#include "Mesh.hpp"
#include "FbxLoader.hpp"
#include "../CullState.hpp"
#include "../../Package/PackageAssetLoader.hpp"
#include "../../Diagnostics/FrameProfiler.hpp"
#include "raymath.h"
#include <cstddef>
#include <cstring>
#include <cstdlib>
#include <vector>
#include <unordered_map>

namespace oz {

std::string ResolveMeshAsset(const std::string& baseDir, const std::string& rel) {
    if (rel.empty()) return rel;
    if (rel.rfind("GameData/", 0) == 0 || rel.rfind("GameData\\", 0) == 0) return rel;
    bool absolute = (rel.size() > 1 && rel[1] == ':') || rel[0] == '/' || rel[0] == '\\';
    if (absolute) return rel;
    if (!baseDir.empty()) {
        std::string dir = baseDir;
        if (dir.back() != '/' && dir.back() != '\\') dir += '/';
        std::string candidate = dir + rel;
        if (IsPathFile(candidate.c_str())) return candidate;
    }
    return rel;
}

Mesh::~Mesh() {
    Unload();
}

namespace {
// Textures shared between GLBs (`"oz_tex"` in a material's extras): loaded ONCE
// per path for the whole process and never owned by a single Mesh. A batched
// world used to embed the same 256 px textures in every cell file, which cost
// both disk (each file carried PNG copies) and VRAM (each file uploaded its own).
std::unordered_map<std::string, Texture2D>& SharedTextureCache() {
    static std::unordered_map<std::string, Texture2D> cache;
    return cache;
}
bool IsSharedTexture(unsigned id) {
    if (id == 0) return false;
    for (const auto& kv : SharedTextureCache()) if (kv.second.id == id) return true;
    return false;
}
Texture2D SharedTexture(const std::string& path, bool smooth) {
    auto& cache = SharedTextureCache();
    const std::string key = path + (smooth ? "#s" : "#p");
    auto it = cache.find(key);
    if (it != cache.end()) return it->second;
    Texture2D t = LoadTextureWithFallback(path.c_str());
    if (t.id > 0) {
        if (smooth) { GenTextureMipmaps(&t); SetTextureFilter(t, TEXTURE_FILTER_TRILINEAR); }
        else SetTextureFilter(t, TEXTURE_FILTER_POINT);
        cache[key] = t;
    }
    return t;
}
} // namespace

void Mesh::Unload() {
    if (m_model.meshCount > 0 || m_model.meshes != nullptr) {
        // shared textures belong to the cache, not to this model: detach them so
        // UnloadModel (which frees every material map) cannot delete them
        for (int i = 0; i < m_model.materialCount; i++)
            for (int k = 0; k < 12; k++)   // raylib allocates MAX_MATERIAL_MAPS (12) per material
                if (m_model.materials && IsSharedTexture(m_model.materials[i].maps ? m_model.materials[i].maps[k].texture.id : 0))
                    m_model.materials[i].maps[k].texture = Texture2D{0};
        // an "oz_glow" slot reuses its diffuse as emission: detach the copy so
        // UnloadModel frees that texture once
        for (int i = 0; m_model.materials && i < m_model.materialCount; i++) {
            Texture2D& em = m_model.materials[i].maps[MATERIAL_MAP_EMISSION].texture;
            if (em.id > 0 && em.id == m_model.materials[i].maps[MATERIAL_MAP_DIFFUSE].texture.id) em = Texture2D{0};
        }
        UnloadModel(m_model);
    }
    for (auto& tex : m_ownedTextures) {
        if (tex.id > 0) UnloadTexture(tex);
    }
    m_ownedTextures.clear();
    m_baseShaders.clear();
    m_baseDiffuse.clear();
    m_model = Model{0};
    m_valid = false;
}

namespace {
// glTF material flags raylib's loader drops: per material, whether it is an
// alpha-MASK cut-out (and its cutoff) and whether it is double-sided. Read from
// the JSON chunk of a .glb (or a .gltf text file) with a small string-aware
// scanner, so leaf and vine cards author as one-plane quads like the FBX path.
struct GltfMatFlags { float cutoff = 0.0f; bool doubleSided = false; bool blend = false; std::string tex; float glow = 0.0f; };
struct GltfFileFlags {
    std::vector<GltfMatFlags> mats;
    // `"oz_filter":"trilinear"` in the file's extras: the asset was painted for
    // smooth, mipmapped sampling (late-90s look) and opts out of the point
    // filter every world prop otherwise gets. Files without it are unchanged.
    bool smooth = false;
};

GltfFileFlags ReadGltfFlags(const std::string& path) {
    GltfFileFlags res;
    std::vector<GltfMatFlags>& out = res.mats;
    int size = 0;
    unsigned char* data = LoadFileData(path.c_str(), &size);
    if (!data || size < 20) { if (data) UnloadFileData(data); return res; }
    std::string json;
    if (memcmp(data, "glTF", 4) == 0) {
        uint32_t len = 0, type = 0;
        memcpy(&len, data + 12, 4); memcpy(&type, data + 16, 4);
        if (type == 0x4E4F534Au && 20u + len <= (uint32_t)size) json.assign((const char*)data + 20, len);
    } else {
        json.assign((const char*)data, (size_t)size);
    }
    UnloadFileData(data);
    res.smooth = json.find("\"oz_filter\":\"trilinear\"") != std::string::npos;
    const size_t key = json.find("\"materials\"");
    if (key == std::string::npos) return res;
    size_t i = json.find('[', key);
    if (i == std::string::npos) return res;
    int depth = 0; bool str = false; size_t objStart = 0;
    for (++i; i < json.size(); ++i) {
        const char c = json[i];
        if (str) { if (c == '\\') ++i; else if (c == '"') str = false; continue; }
        if (c == '"') { str = true; continue; }
        if (c == '{' || c == '[') { if (depth++ == 0) objStart = i; continue; }
        if (c == '}' || c == ']') {
            if (depth == 0) break;               // end of the materials array
            if (--depth == 0) {
                const std::string o = json.substr(objStart, i - objStart + 1);
                GltfMatFlags f;
                // Only the material's own top-level keys matter; texture infos
                // nested inside never carry these two names.
                if (o.find("\"MASK\"") != std::string::npos) {
                    f.cutoff = 0.5f;
                    const size_t k = o.find("\"alphaCutoff\"");
                    if (k != std::string::npos) {
                        const size_t c2 = o.find(':', k);
                        if (c2 != std::string::npos) f.cutoff = (float)atof(o.c_str() + c2 + 1);
                    }
                }
                f.blend = o.find("\"BLEND\"") != std::string::npos;
                // shared texture: "extras":{"oz_tex":"oztex/name.png"} (world-relative)
                const size_t tk = o.find("\"oz_tex\"");
                if (tk != std::string::npos) {
                    const size_t q1 = o.find('"', o.find(':', tk) + 1);
                    const size_t q2 = (q1 == std::string::npos) ? q1 : o.find('"', q1 + 1);
                    if (q2 != std::string::npos) f.tex = o.substr(q1 + 1, q2 - q1 - 1);
                }
                // self-lit: "extras":{"oz_glow":<scale>} adds the diffuse texture back
                // as emission, so crystals / veils / ley lines stay bright at night and
                // under a baked lightmap.
                const size_t gk = o.find("\"oz_glow\"");
                if (gk != std::string::npos) {
                    const size_t c2 = o.find(':', gk);
                    if (c2 != std::string::npos) f.glow = (float)atof(o.c_str() + c2 + 1);
                }
                const size_t d = o.find("\"doubleSided\"");
                if (d != std::string::npos) {
                    const size_t c2 = o.find(':', d);
                    f.doubleSided = c2 != std::string::npos && o.compare(o.find_first_not_of(" \t\r\n", c2 + 1), 4, "true") == 0;
                }
                out.push_back(f);
            }
        }
    }
    return res;
}

// Exporters mark foliage cards alphaMode BLEND even when the texture is a plain
// stencil. Props are drawn unsorted with depth writes on, so a blended card hides
// whatever is behind its EMPTY texels and overlapping leaves fight. Such a texture
// is a cut-out: some texels empty, and hardly any in between. Real glass and smoke
// (a smooth alpha, or a translucent base colour) keep blending.
bool IsStencilTexture(const Texture2D& tex) {
    if (tex.id <= 1) return false;               // none, or raylib's default white texel
    Image img = LoadImageFromTexture(tex);
    if (!img.data) return false;
    Color* px = LoadImageColors(img);
    const int n = img.width * img.height;
    int empty = 0, between = 0;
    for (int i = 0; px && i < n; i++) {
        if (px[i].a < 32) empty++;
        else if (px[i].a < 224) between++;
    }
    if (px) UnloadImageColors(px);
    UnloadImage(img);
    return empty * 100 > n && between * 10 < n;  // > 1 % empty, < 10 % soft
}
} // namespace

bool Mesh::Load(const std::string& meshPath, const std::string& texPath,
                const std::string& baseDir, bool applyPointFilter) {
    m_valid = false;
    if (meshPath.empty()) return false;

    std::string meshResolved = ResolveMeshAsset(baseDir, meshPath);
    std::string texResolved  = ResolveMeshAsset(baseDir, texPath);

    // Resolve to a real on-disk path so animation loading can reuse it
    // (raylib has no LoadModelFromMemory; packaged assets land in System/Cache).
    if (IsPathFile(meshResolved.c_str())) {
        m_diskPath = meshResolved;
    } else {
        m_diskPath = PackageAssetLoader::Instance().CacheModelFile(meshResolved.c_str());
    }
    if (m_diskPath.empty() || !IsPathFile(m_diskPath.c_str())) {
        OZ_WARN("Mesh: model '%s' not found", meshResolved.c_str());
        return false;
    }

    // ---- FBX -------------------------------------------------------------
    // raylib's LoadModel has no FBX reader, so these are parsed by FbxLoader and
    // assembled into a raylib Model here. Kept as an early branch rather than a
    // second loader class so every existing caller (props, pawns, editor) gets it
    // for free through MeshCache.
    const std::string ext = [&] {
        const size_t dot = m_diskPath.find_last_of('.');
        std::string e = (dot == std::string::npos) ? "" : m_diskPath.substr(dot);
        for (char& c : e) if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        return e;
    }();
    if (ext == ".fbx") {
        oz::fbx::MeshData md;
        std::string err;
        if (!oz::fbx::Load(m_diskPath, md, &err)) {
            OZ_WARN("Mesh: FBX '%s': %s", m_diskPath.c_str(), err.c_str());
            return false;
        }
        if (!BuildFbxModel(md, baseDir, applyPointFilter)) {
            OZ_WARN("Mesh: FBX '%s' produced no drawable submesh", m_diskPath.c_str());
            return false;
        }
        m_valid = true;
        OZ_INFO("Mesh: loaded FBX '%s' (%d tris, %d submesh(es), %d material(s), "
                "bounds %.2f x %.2f x %.2f)",
                meshResolved.c_str(), md.triangleCount, m_model.meshCount,
                m_model.materialCount,
                md.boundsMax[0] - md.boundsMin[0], md.boundsMax[1] - md.boundsMin[1],
                md.boundsMax[2] - md.boundsMin[2]);
        return true;
    }

    m_model = LoadModel(m_diskPath.c_str());
    if (m_model.meshCount <= 0) {
        OZ_WARN("Mesh: failed to load '%s'", m_diskPath.c_str());
        return false;
    }

    if (!texResolved.empty()) {
        Texture2D tex = LoadTextureWithFallback(texResolved.c_str());
        if (tex.id > 0) {
            m_ownedTextures.push_back(tex);
            for (int i = 0; i < m_model.materialCount; i++)
                m_model.materials[i].maps[MATERIAL_MAP_DIFFUSE].texture = tex;
        }
    }

    const bool isGltf = (ext == ".glb" || ext == ".gltf");
    GltfFileFlags gltfFlags = isGltf ? ReadGltfFlags(m_diskPath) : GltfFileFlags{};
    // Shared textures: the GLB names a world-relative file per material instead of
    // embedding it. Resolved against the world (baseDir), then next to the model's
    // folder (…/Models/x.glb -> …/oztex/…) for tools that load a GLB on its own.
    if (texResolved.empty() && isGltf) {
        for (int i = 1; i < m_model.materialCount; i++) {
            const int k = i - 1;
            if (k >= (int)gltfFlags.mats.size() || gltfFlags.mats[(size_t)k].tex.empty()) continue;
            const std::string& rel = gltfFlags.mats[(size_t)k].tex;
            Texture2D t = SharedTexture(ResolveMeshAsset(baseDir, rel), gltfFlags.smooth || !applyPointFilter);
            if (t.id == 0) {
                std::string dir = meshResolved;
                const size_t sl = dir.find_last_of("/\\");
                dir = (sl == std::string::npos) ? std::string() : dir.substr(0, sl);
                const size_t sl2 = dir.find_last_of("/\\");
                if (sl2 != std::string::npos) t = SharedTexture(dir.substr(0, sl2 + 1) + rel, gltfFlags.smooth || !applyPointFilter);
            }
            if (t.id > 0) m_model.materials[i].maps[MATERIAL_MAP_DIFFUSE].texture = t;
            else OZ_WARN("Mesh: shared texture '%s' for '%s' not found", rel.c_str(), meshResolved.c_str());
        }
    }
    if (gltfFlags.smooth) {
        for (int i = 0; i < m_model.materialCount; i++) {
            Texture2D& tex = m_model.materials[i].maps[MATERIAL_MAP_DIFFUSE].texture;
            if (tex.id <= 1 || IsSharedTexture(tex.id)) continue;   // 1 = raylib's default white texel
            if (tex.mipmaps <= 1) GenTextureMipmaps(&tex);
            SetTextureFilter(tex, TEXTURE_FILTER_TRILINEAR);
        }
    } else if (applyPointFilter) {
        for (auto& tex : m_ownedTextures)
            if (tex.id > 0) SetTextureFilter(tex, TEXTURE_FILTER_POINT);
        for (int i = 0; i < m_model.materialCount; i++) {
            Texture2D tex = m_model.materials[i].maps[MATERIAL_MAP_DIFFUSE].texture;
            if (tex.id > 0) SetTextureFilter(tex, TEXTURE_FILTER_POINT);
        }
    }

    m_baseShaders.assign((size_t)(m_model.materialCount > 0 ? m_model.materialCount : 0), Shader{0});
    m_baseDiffuse.resize((size_t)(m_model.materialCount > 0 ? m_model.materialCount : 0));
    for (int i = 0; i < m_model.materialCount; i++) {
        m_baseShaders[(size_t)i] = m_model.materials[i].shader;
        m_baseDiffuse[(size_t)i] = m_model.materials[i].maps[MATERIAL_MAP_DIFFUSE].texture;
    }

    // Cut-out / two-sided glTF materials (raylib drops alphaMode and
    // doubleSided). raylib's slot 0 is its own default material and glTF
    // material k is slot k+1. This must run even when a texture is supplied
    // (`model_texture=`/`tex=`), because the flag belongs to the model's
    // geometry, not to its texture: the Skaarj's Predator.gltf declares
    // `doubleSided: true` and its cloth/limb shells are one-faced, so dropping
    // the flag with a texture override culled half the surfaces and made them
    // look transparent from the front. The BLEND->stencil heuristic stays
    // override-gated because an overridden texture may legitimately be smooth.
    if (isGltf) {
        std::vector<GltfMatFlags>& flags = gltfFlags.mats;
        if (texResolved.empty()) {
            for (int i = 1; i < m_model.materialCount && i - 1 < (int)flags.size(); i++) {
                GltfMatFlags& mf = flags[(size_t)(i - 1)];
                if (!mf.blend || mf.cutoff > 0.0f) continue;
                MaterialMap& map = m_model.materials[i].maps[MATERIAL_MAP_DIFFUSE];
                if (map.color.a < 250 || !IsStencilTexture(map.texture)) continue;
                mf.cutoff = 0.5f;
                // Mipmaps stop a dense leaf atlas from sparkling at a distance.
                if (map.texture.mipmaps <= 1 && !IsSharedTexture(map.texture.id)) {
                    GenTextureMipmaps(&map.texture);
                    m_baseDiffuse[(size_t)i] = map.texture;
                    SetTextureFilter(map.texture, gltfFlags.smooth ? TEXTURE_FILTER_TRILINEAR : TEXTURE_FILTER_POINT);
                }
            }
        }
        bool any = false;
        for (const auto& f : flags) any = any || f.cutoff > 0.0f || f.doubleSided || f.glow > 0.0f;
        if (any) {
            m_materialSlots.assign((size_t)m_model.materialCount, MeshMaterial{});
            for (int i = 0; i < m_model.materialCount; i++) {
                MeshMaterial& slot = m_materialSlots[(size_t)i];
                slot.diffuse = m_model.materials[i].maps[MATERIAL_MAP_DIFFUSE].texture;
                const int k = i - 1;
                if (k >= 0 && k < (int)flags.size()) {
                    slot.alphaCutoff = flags[(size_t)k].cutoff;
                    slot.doubleSided = flags[(size_t)k].doubleSided || slot.alphaCutoff > 0.0f;
                    if (flags[(size_t)k].glow > 0.0f && slot.diffuse.id > 0) {
                        slot.emissive = slot.diffuse;          // not owned: the diffuse's owner frees it
                        slot.emissiveScale = flags[(size_t)k].glow;
                        // DrawMesh binds the material's map slots; the emission slot is
                        // the one LitFog's emissiveMap reads (as on the FBX path).
                        m_model.materials[i].maps[MATERIAL_MAP_EMISSION].texture = slot.diffuse;
                    }
                }
            }
        }
    }

    m_bounds = GetModelBoundingBox(m_model);
    m_valid = true;
    OZ_INFO("Mesh: loaded '%s' (%d meshes, %d materials)",
            meshResolved.c_str(), m_model.meshCount, m_model.materialCount);
    return true;
}

namespace {
// Cached gate locations, per shader program (there is one LitFog in practice).
//
// BindMaterial runs once per lit mesh draw, and it used to resolve five uniform
// locations with GetShaderLocation on every one of them - ~600 lookups/frame in
// a Mesh.*-heavy world. Uniform locations are fixed after link, so the whole set
// is resolved once per program id.
struct MaterialGateLocs {
    unsigned int id = 0;
    int normal = -1;
    int normalStrength = -1;
    int emissive = -1;
    int emissiveScale = -1;
    int skinning = -1;
    int normalMap = -1;
    int emissiveMap = -1;
    int alphaCutoff = -1;

    // Last value actually uploaded to THIS program. GLSL uniforms persist for
    // the program's lifetime, so an upload whose value is unchanged is pure
    // overhead. The pair (normal, emissive) is reset after every mesh draw so a
    // normal-mapped prop cannot leak its gate onto the brushes that follow; the
    // cache makes that reset a no-op in the common case.
    int lastNormal = 0;
    int lastEmissive = 0;
    int lastSkinning = 0;
    float lastStrength = 1.0f;
    float lastEmissiveScale = 1.0f;
    float lastAlphaCutoff = 0.0f;
};
MaterialGateLocs& GatesFor(Shader shader) {
    static MaterialGateLocs g;
    if (g.id != shader.id) {
        g = MaterialGateLocs{};
        g.id             = shader.id;
        g.normal         = GetShaderLocation(shader, "uHasNormalMap");
        g.normalStrength = GetShaderLocation(shader, "uNormalStrength");
        g.emissive       = GetShaderLocation(shader, "uHasEmissive");
        g.emissiveScale  = GetShaderLocation(shader, "uEmissiveScale");
        g.skinning       = GetShaderLocation(shader, "uSkinning");
        g.normalMap      = GetShaderLocation(shader, "normalMap");
        g.emissiveMap    = GetShaderLocation(shader, "emissiveMap");
        g.alphaCutoff    = GetShaderLocation(shader, "uAlphaCutoff");
        // DrawMesh binds material map i to texture unit i and points
        // shader.locs[SHADER_LOC_MAP_DIFFUSE + i] at it; a sampler only set with
        // SetShaderValueTexture is bound by the batch path, never by DrawMesh. So
        // the emission map reaches `emissiveMap` only through this location (the
        // locs array is shared by every copy of the program's Shader struct).
        if (shader.locs && g.emissiveMap >= 0) shader.locs[SHADER_LOC_MAP_EMISSION] = g.emissiveMap;
    }
    return g;
}
} // namespace

// Clear the two per-mesh material gates after a mesh draw.
//
// A GLSL uniform holds its last value for the whole PROGRAM, and these are the
// one pair only oz::Mesh uploads. The same LitFog program also draws OZONE
// brushes (the fast path), EngineBillboard sprites and the portal quad - none of
// which call BindMaterial. So a prop with a baked .ozmat left uHasNormalMap = 1
// (and an unrelated normal map bound) for whatever drew next in that program: in
// the editor, the whole next frame's brushes came out normal-mapped from the
// last prop on screen. Resetting here keeps the "unbound uniform" class closed
// without touching every brush/billboard call site.
static void ClearMaterialGates(Shader shader) {
    if (shader.id == 0) return;
    MaterialGateLocs& g = GatesFor(shader);
    const int zero = 0;
    if (g.lastNormal != 0) {
        if (g.normal >= 0) SetShaderValue(shader, g.normal, &zero, SHADER_UNIFORM_INT);
        g.lastNormal = 0;
    }
    if (g.lastEmissive != 0) {
        if (g.emissive >= 0) SetShaderValue(shader, g.emissive, &zero, SHADER_UNIFORM_INT);
        g.lastEmissive = 0;
    }
    // Skinning is a per-mesh property too; a brush after a skinned prop must not
    // keep the branch on (its mesh has no bone attributes, but the shader would
    // still evaluate the branch).
    if (g.lastSkinning != 0) {
        if (g.skinning >= 0) SetShaderValue(shader, g.skinning, &zero, SHADER_UNIFORM_INT);
        g.lastSkinning = 0;
    }
    // The cutout too: a bulb atlas left uAlphaCutoff at 0.5 and the brush pass
    // that follows (which never calls BindMaterial) would discard its own texels.
    if (g.lastAlphaCutoff != 0.0f) {
        const float zeroF = 0.0f;
        if (g.alphaCutoff >= 0) SetShaderValue(shader, g.alphaCutoff, &zeroF, SHADER_UNIFORM_FLOAT);
        g.lastAlphaCutoff = 0.0f;
    }
}

bool Mesh::BuildFbxModel(const oz::fbx::MeshData& md, const std::string& baseDir,
                         bool applyPointFilter) {
    (void)baseDir;
    if (md.groups.empty() || md.materials.empty()) return false;

    m_model = Model{0};
    m_model.transform = MatrixIdentity();
    m_model.meshCount = (int)md.groups.size();
    m_model.materialCount = (int)md.materials.size();
    m_model.meshes = (::Mesh*)MemAlloc(sizeof(::Mesh) * (size_t)m_model.meshCount);
    m_model.materials = (Material*)MemAlloc(sizeof(Material) * (size_t)m_model.materialCount);
    m_model.meshMaterial = (int*)MemAlloc(sizeof(int) * (size_t)m_model.meshCount);
    std::memset(m_model.meshes, 0, sizeof(::Mesh) * (size_t)m_model.meshCount);
    std::memset(m_model.materials, 0, sizeof(Material) * (size_t)m_model.materialCount);

    // ---- materials -------------------------------------------------------
    // Per-slot MeshMaterial, so the draw can bind each submesh's own normal /
    // emissive. Diffuse goes on the raylib Material as well, because that is what
    // raylib itself binds when a slot uses the default shader.
    m_materialSlots.assign((size_t)m_model.materialCount, MeshMaterial{});
    for (int i = 0; i < m_model.materialCount; i++) {
        const oz::fbx::Material& src = md.materials[(size_t)i];
        m_model.materials[i] = LoadMaterialDefault();
        auto loadTex = [&](const std::string& path) -> Texture2D {
            if (path.empty()) return Texture2D{0};
            Texture2D t = LoadTextureWithFallback(path.c_str());
            if (t.id > 0) m_ownedTextures.push_back(t);
            return t;
        };
        Texture2D diff = loadTex(src.diffuse);
        Texture2D emis = loadTex(src.emissive);
        Texture2D norm = loadTex(src.normal);
        if (diff.id > 0) m_model.materials[i].maps[MATERIAL_MAP_DIFFUSE].texture = diff;
        if (emis.id > 0) m_model.materials[i].maps[MATERIAL_MAP_EMISSION].texture = emis;

        MeshMaterial slot;
        slot.diffuse = diff;
        slot.emissive = emis;
        slot.normal = norm;
        slot.emissiveScale = src.emissiveScale;
        slot.alphaCutoff = src.alphaCutoff;
        slot.doubleSided = src.doubleSided;
        m_materialSlots[(size_t)i] = slot;
    }

    // ---- meshes ----------------------------------------------------------
    for (int i = 0; i < m_model.meshCount; i++) {
        const oz::fbx::Group& g = md.groups[(size_t)i];
        const int vtx = (int)(g.count);
        ::Mesh& dst = m_model.meshes[i];
        dst.vertexCount = vtx;
        dst.triangleCount = vtx / 3;
        dst.vertices = (float*)MemAlloc(sizeof(float) * 3 * (size_t)vtx);
        dst.normals  = (float*)MemAlloc(sizeof(float) * 3 * (size_t)vtx);
        dst.texcoords = (float*)MemAlloc(sizeof(float) * 2 * (size_t)vtx);
        for (int v = 0; v < vtx; v++) {
            const size_t src = (size_t)g.first + (size_t)v;
            std::memcpy(dst.vertices + (size_t)v * 3, &md.positions[src * 3], sizeof(float) * 3);
            std::memcpy(dst.normals + (size_t)v * 3, &md.normals[src * 3], sizeof(float) * 3);
            std::memcpy(dst.texcoords + (size_t)v * 2, &md.uvs[src * 2], sizeof(float) * 2);
        }
        // No index buffer: the vertex arrays are already expanded per corner, so
        // raylib draws them as arrays. That also sidesteps its 16-bit
        // `unsigned short*` indices, which would wrap past 65535 vertices.
        dst.indices = nullptr;
        UploadMesh(&dst, false);

        int slot = g.material;
        if (slot < 0 || slot >= m_model.materialCount) slot = 0;
        m_model.meshMaterial[i] = slot;

        if (applyPointFilter) {
            Texture2D t = m_model.materials[slot].maps[MATERIAL_MAP_DIFFUSE].texture;
            if (t.id > 0) SetTextureFilter(t, TEXTURE_FILTER_POINT);
            Texture2D e = m_model.materials[slot].maps[MATERIAL_MAP_EMISSION].texture;
            if (e.id > 0) SetTextureFilter(e, TEXTURE_FILTER_POINT);
        }
    }

    m_baseShaders.assign((size_t)m_model.materialCount, Shader{0});
    m_baseDiffuse.resize((size_t)m_model.materialCount);
    for (int i = 0; i < m_model.materialCount; i++) {
        m_baseShaders[(size_t)i] = m_model.materials[i].shader;
        m_baseDiffuse[(size_t)i] = m_model.materials[i].maps[MATERIAL_MAP_DIFFUSE].texture;
    }

    m_bounds = (BoundingBox){
        {md.boundsMin[0], md.boundsMin[1], md.boundsMin[2]},
        {md.boundsMax[0], md.boundsMax[1], md.boundsMax[2]}
    };
    return true;
}

void Mesh::BindMaterialWith(Shader shader, const MeshMaterial& mat) const {
    if (shader.id == 0) return;
    MaterialGateLocs& g = GatesFor(shader);
    const int hasNormal = (mat.normal.id > 0) ? 1 : 0;
    const int hasEmissive = (mat.emissive.id > 0) ? 1 : 0;
    const float strength = mat.normalStrength;
    const float emissiveScale = (mat.emissiveScale > 0.0f) ? mat.emissiveScale : 1.0f;
    // 1 only on a GPU-skinning build; the CPU path already posed the vertices.
    const int skinning = NeedsShaderSkinning() ? 1 : 0;

    int uploads = 0;
    auto setInt = [&](int loc, int& last, int value) {
        if (last == value) return;
        if (loc >= 0) SetShaderValue(shader, loc, &value, SHADER_UNIFORM_INT);
        last = value;
        ++uploads;
    };
    setInt(g.normal, g.lastNormal, hasNormal);
    setInt(g.emissive, g.lastEmissive, hasEmissive);
    setInt(g.skinning, g.lastSkinning, skinning);
    if (g.lastStrength != strength) {
        if (g.normalStrength >= 0)
            SetShaderValue(shader, g.normalStrength, &strength, SHADER_UNIFORM_FLOAT);
        g.lastStrength = strength;
        ++uploads;
    }
    if (g.lastEmissiveScale != emissiveScale) {
        if (g.emissiveScale >= 0)
            SetShaderValue(shader, g.emissiveScale, &emissiveScale, SHADER_UNIFORM_FLOAT);
        g.lastEmissiveScale = emissiveScale;
        ++uploads;
    }
    if (hasNormal) {
        SetShaderValueTexture(shader, g.normalMap, mat.normal);
        ++uploads;
    }
    if (hasEmissive) {
        SetShaderValueTexture(shader, g.emissiveMap, mat.emissive);
        ++uploads;
    }
    // Uploaded on every lit draw (0 when unused) for the same reason the others
    // are: the uniform outlives the draw.
    const float cutoff = (mat.alphaCutoff > 0.0f) ? mat.alphaCutoff : 0.0f;
    if (g.lastAlphaCutoff != cutoff) {
        if (g.alphaCutoff >= 0)
            SetShaderValue(shader, g.alphaCutoff, &cutoff, SHADER_UNIFORM_FLOAT);
        g.lastAlphaCutoff = cutoff;
        ++uploads;
    }

    OZ_PROFILE_COUNT("mesh.bind");
    OZ_PROFILE_ADD("uniform.upload", (uint64_t)uploads);
}

void Mesh::BindMaterial(Shader shader) const {
    // Per-material content binds slot 0 here; the per-slot draw path calls
    // BindMaterialWith for each of its own slots. Everything else keeps the
    // single m_material behaviour exactly as it was.
    BindMaterialWith(shader, m_materialSlots.empty() ? m_material : m_materialSlots[0]);
}

void Mesh::ApplyMaterialMaps() {
    // A per-material mesh already has each slot's own map attached by the FBX
    // builder; stamping one diffuse over all slots would undo it.
    if (!m_materialSlots.empty()) return;
    for (int i = 0; i < m_model.materialCount; i++) {
        const size_t si = (size_t)i;
        Texture2D tex = m_material.diffuse;
        if (tex.id == 0 && si < m_baseDiffuse.size()) tex = m_baseDiffuse[si];
        if (tex.id > 0) m_model.materials[i].maps[MATERIAL_MAP_DIFFUSE].texture = tex;
    }
}

namespace {

// Two-sided = back-face culling OFF for this draw. ScopedCullOff restores the
// caller's state, which is ON for generated brush geometry - see
// Renderer/CullState.hpp, where the single tracked flag lives.
void DrawMeshCulled(const ::Mesh& mesh, const Material& mat, const Matrix& transform,
                    bool twoSided) {
    if (!twoSided) {
        DrawMesh(mesh, mat, transform);
        return;
    }
    oz::ScopedCullOff cullOff;
    DrawMesh(mesh, mat, transform);
}

}  // namespace

void Mesh::DrawSlotSubmesh(int index, const Matrix& transform, Shader litShader) {
    if (!m_valid || index < 0 || index >= m_model.meshCount || m_model.materialCount <= 0)
        return;
    int slot = (m_model.meshMaterial && index < m_model.meshCount)
                   ? m_model.meshMaterial[index] : 0;
    if (slot < 0 || slot >= m_model.materialCount) slot = 0;
    Material& mat = m_model.materials[slot];

    if (litShader.id > 0) {
        mat.shader = litShader;
        BindMaterialWith(litShader, m_materialSlots[(size_t)slot]);
    } else if ((size_t)slot < m_baseShaders.size()) {
        mat.shader = m_baseShaders[(size_t)slot];
    }
    mat.maps[MATERIAL_MAP_DIFFUSE].color = WHITE;
    const bool twoSided = (size_t)slot < m_materialSlots.size() &&
                          m_materialSlots[(size_t)slot].doubleSided;
    DrawMeshCulled(m_model.meshes[index], mat, transform, twoSided);
    if (litShader.id > 0) ClearMaterialGates(litShader);
}

void Mesh::Draw(const MeshTransform& t, Shader litShader) {
    if (!m_valid || m_model.meshCount <= 0) return;

    // Per-material content (FBX): one draw per submesh, binding that submesh's
    // OWN maps. A single shader program holds one emissive/normal map at a time,
    // so this is the only way the tree's lights atlas can glow without the bark
    // sampling the bulbs' texture.
    if (!m_materialSlots.empty()) {
        const Matrix matScale = MatrixScale(t.scale.x, t.scale.y, t.scale.z);
        const Matrix matRot   = MatrixRotateY(t.yaw * DEG2RAD);
        const Matrix matTrans = MatrixTranslate(t.position.x, t.position.y, t.position.z);
        const Matrix transform = MatrixMultiply(MatrixMultiply(matScale, matRot), matTrans);
        for (int i = 0; i < m_model.meshCount; i++) DrawSlotSubmesh(i, transform, litShader);
        return;
    }

    for (int i = 0; i < m_model.materialCount; i++) {
        if (litShader.id > 0) {
            m_model.materials[i].shader = litShader;
        } else if ((size_t)i < m_baseShaders.size()) {
            m_model.materials[i].shader = m_baseShaders[(size_t)i];
        }
    }
    ApplyMaterialMaps();
    if (litShader.id > 0) BindMaterial(litShader);

    if (m_material.doubleSided) {
        oz::ScopedCullOff cullOff;
        DrawModelEx(m_model, t.position, {0.0f, 1.0f, 0.0f}, t.yaw, t.scale, WHITE);
    } else {
        DrawModelEx(m_model, t.position, {0.0f, 1.0f, 0.0f}, t.yaw, t.scale, WHITE);
    }
    if (litShader.id > 0) ClearMaterialGates(litShader);
}

void Mesh::DrawSubmesh(int index, const MeshTransform& t, Shader litShader, Color tint) {
    if (!m_valid || index < 0 || index >= m_model.meshCount || m_model.materialCount <= 0) return;

    int matIdx = 0;
    // meshMaterial is indexed by MESH index and has meshCount entries, so the
    // bound must be meshCount. It read materialCount, which is a different
    // array's length: with more meshes than materials the correct entry was
    // skipped and the submesh fell back to material 0.
    if (m_model.meshMaterial && index < m_model.meshCount)
        matIdx = m_model.meshMaterial[index];
    if (matIdx < 0 || matIdx >= m_model.materialCount) matIdx = 0;
    Material& mat = m_model.materials[matIdx];

    if (litShader.id > 0) {
        mat.shader = litShader;
        BindMaterial(litShader);
    } else if ((size_t)matIdx < m_baseShaders.size()) {
        mat.shader = m_baseShaders[(size_t)matIdx];
    }
    // Material diffuse for this one slot.
    {
        Texture2D tex = m_material.diffuse;
        if (tex.id == 0 && (size_t)matIdx < m_baseDiffuse.size()) tex = m_baseDiffuse[(size_t)matIdx];
        if (tex.id > 0) mat.maps[MATERIAL_MAP_DIFFUSE].texture = tex;
    }
    mat.maps[MATERIAL_MAP_DIFFUSE].color = tint;

    Matrix matScale = MatrixScale(t.scale.x, t.scale.y, t.scale.z);
    Matrix matRot   = MatrixRotateY(t.yaw * DEG2RAD);
    Matrix matTrans = MatrixTranslate(t.position.x, t.position.y, t.position.z);
    Matrix transform = MatrixMultiply(MatrixMultiply(matScale, matRot), matTrans);
    const bool twoSided = (size_t)matIdx < m_materialSlots.size()
                              ? m_materialSlots[(size_t)matIdx].doubleSided
                              : m_material.doubleSided;
    DrawMeshCulled(m_model.meshes[index], mat, transform, twoSided);
    if (litShader.id > 0) ClearMaterialGates(litShader);
}

void Mesh::DrawSubmeshMatrix(int index, const Matrix& transform, Shader litShader,
                             Color tint) {
    if (!m_valid || index < 0 || index >= m_model.meshCount || m_model.materialCount <= 0) return;
    int matIdx = 0;
    if (m_model.meshMaterial && index < m_model.meshCount) matIdx = m_model.meshMaterial[index];
    if (matIdx < 0 || matIdx >= m_model.materialCount) matIdx = 0;
    Material& mat = m_model.materials[matIdx];
    if (litShader.id > 0) {
        mat.shader = litShader;
        BindMaterial(litShader);
    } else if ((size_t)matIdx < m_baseShaders.size()) {
        mat.shader = m_baseShaders[(size_t)matIdx];
    }
    {
        Texture2D tex = m_material.diffuse;
        if (tex.id == 0 && (size_t)matIdx < m_baseDiffuse.size()) tex = m_baseDiffuse[(size_t)matIdx];
        if (tex.id > 0) mat.maps[MATERIAL_MAP_DIFFUSE].texture = tex;
    }
    mat.maps[MATERIAL_MAP_DIFFUSE].color = tint;
    const bool twoSided = (size_t)matIdx < m_materialSlots.size()
                              ? m_materialSlots[(size_t)matIdx].doubleSided
                              : m_material.doubleSided;
    DrawMeshCulled(m_model.meshes[index], mat, transform, twoSided);
    if (litShader.id > 0) ClearMaterialGates(litShader);
}

void Mesh::DrawMatrix(const Matrix& transform, Shader litShader) {
    if (!m_valid || m_model.meshCount <= 0 || m_model.materialCount <= 0) return;
    for (int i = 0; i < m_model.materialCount; i++) {
        if (litShader.id > 0) m_model.materials[i].shader = litShader;
        else if ((size_t)i < m_baseShaders.size()) m_model.materials[i].shader = m_baseShaders[(size_t)i];
    }
    if (litShader.id > 0) BindMaterial(litShader);
    ApplyMaterialMaps();
    for (int i = 0; i < m_model.meshCount; i++) {
        int mi = m_model.meshMaterial ? m_model.meshMaterial[i] : 0;
        if (mi < 0 || mi >= m_model.materialCount) mi = 0;
        const bool twoSided = (size_t)mi < m_materialSlots.size()
                                  ? m_materialSlots[(size_t)mi].doubleSided
                                  : m_material.doubleSided;
        DrawMeshCulled(m_model.meshes[i], m_model.materials[mi], transform, twoSided);
    }
    if (litShader.id > 0) ClearMaterialGates(litShader);
}

} // namespace oz
