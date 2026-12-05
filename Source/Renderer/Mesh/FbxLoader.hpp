#pragma once
// ---------------------------------------------------------------------------
// Renderer/Mesh/FbxLoader — binary FBX 7.x importer for STATIC geometry.
//
// Why this exists: raylib's LoadModel understands OBJ/GLTF/IQM/VOX/M3D and NOT
// FBX, and the Christmas asset pack ships FBX. Every FBX asset in
// GameData/Models/Xmas was converted by this loader rather than by an external
// tool, so an author can drop a .fbx in and place it with `Mesh.Static`.
//
// What it handles (measured against the shipped packs, not guessed):
//   * binary FBX 7.x (Kaydara header), 32-bit AND 64-bit node offsets,
//   * zlib-deflated array properties (encoding 1) via miniz,
//   * Geometry: Vertices, PolygonVertexIndex (negative-terminated polygons),
//     LayerElementUV (ByPolygonVertex IndexToDirect / Direct, ByControlPoint),
//     LayerElementNormal (ByPolygonVertex, else per-face normals are derived),
//     LayerElementMaterial (ByPolygon / AllSame) -> per-polygon material groups,
//   * Model: Lcl Translation/Rotation/Scaling through the parent chain, which is
//     where the cm->m and Z-up->Y-up correction lives for these files
//     (`Lcl Rotation -90 X`, `Lcl Scaling 100`),
//   * GlobalSettings: UpAxis/UpAxisSign and UnitScaleFactor,
//   * Connections: material and texture bindings (DiffuseColor/EmissiveColor/
//     NormalMap), with texture paths reduced to a filename and resolved next to
//     the FBX.
//
// What it deliberately does NOT do: skinning, animation, blend shapes, pivots
// and pre/post rotations. A rigged FBX (the Santa/Elf/Reindeer packs are Mixamo
// rigs) imports in its BIND POSE. Pivots are identity in every shipped file;
// assert that with the loader's warning rather than guessing a matrix.
//
// No raylib here on purpose: this is unit-tested headlessly (tests/Fbx.test.cpp),
// and the raylib Model is built from MeshData in Mesh.cpp.
// ---------------------------------------------------------------------------

#include <cstdint>
#include <string>
#include <vector>

namespace oz::fbx {

// One material slot of the source file, already resolved to engine-relative
// texture paths ("GameData/..." or a path beside the FBX).
struct Material {
    std::string name;      // FBX material name ("leaves", "lights", ...)
    std::string diffuse;   // resolved path, "" when the file names none
    std::string emissive;
    std::string normal;
    // Per-material, because the lights atlas (256x128) is NOT the bark atlas
    // (256x256): one emissive map for the whole model would sample the bulbs'
    // atlas with the bark's UVs.
    float emissiveScale = 1.0f;
    // 0 = opaque. The pack authors `TransparencyFactor` against the diffuse map
    // for the bulb quads and the leaf cards, which is FBX's "use the alpha
    // channel" idiom: without a cutout the bulbs draw as solid red rectangles.
    float alphaCutoff = 0.0f;
    // Draw with back-face culling OFF. A cut-out card is ONE plane with no back
    // geometry, so culling removes it from half the world: the Christmas tree's
    // branches vanished when viewed from the other side. Set from the file's
    // own `DoubleSided` property when it declares one, and implied by
    // alphaCutoff because every shipped cut-out card is foliage.
    bool doubleSided = false;
};

// A contiguous run of indices that all use one material.
struct Group {
    uint32_t first = 0;
    uint32_t count = 0;
    int material = 0;      // index into MeshData::materials
};

struct MeshData {
    // Positions are ENGINE space: Y up, metres, transform applied.
    std::vector<float> positions;   // 3 per vertex
    std::vector<float> normals;     // 3 per vertex
    std::vector<float> uvs;         // 2 per vertex
    std::vector<uint32_t> indices;  // triangle list, sequential (see below)

    // Groups partition `indices` by material. The vertex arrays are EXPANDED
    // (one vertex per polygon corner) rather than deduplicated, so `indices` is
    // simply 0..n-1 and a corner can carry its own normal/UV - which is what
    // FBX's ByPolygonVertex layers give us. A 1k-triangle prop does not need the
    // dedupe, and getting it wrong (sharing a corner between two materials'
    // faces) is a subtle UV bleed.
    std::vector<Group> groups;
    std::vector<Material> materials;

    float boundsMin[3] = {0, 0, 0};
    float boundsMax[3] = {0, 0, 0};

    int triangleCount = 0;
    int vertexCount = 0;
    int geometryCount = 0;   // source Geometry nodes that contributed

    // Filled with the filename as authored by the FBX, for the log line.
    std::string sourcePath;
};

// Parse `path` into `out`. Returns false and sets *err (when given) for: a
// non-FBX file, an ASCII FBX, an unsupported/corrupt node record, a geometry
// with no polygons, or an out-of-memory read. Never partial-success: on false,
// `out` is left empty.
bool Load(const std::string& path, MeshData& out, std::string* err = nullptr);

// Same, from memory. `baseDir` is what relative texture paths resolve against;
// it is NOT resolved here (see ResolveTextureFilename).
bool LoadFromMemory(const uint8_t* data, size_t size, const std::string& baseDir,
                    MeshData& out, std::string* err = nullptr);

// FBX texture paths are authored absolute ("C:\\Users\\Tom\\...\\xmastree.fbm\\
// xmastree.png") or relative to a `.fbm` folder that the asset pack does not
// ship. Only the FILENAME is meaningful, so it is reduced to one and resolved
// beside the FBX. Returns "" when there is nothing usable.
std::string ResolveTextureFilename(const std::string& authored,
                                   const std::string& baseDir);

}  // namespace oz::fbx
