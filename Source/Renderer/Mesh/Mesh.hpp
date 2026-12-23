#pragma once
#include "raylib.h"
#include <string>
#include <vector>
#include <memory>

// ---------------------------------------------------------------------------
// oz::Mesh — base render primitive for the GameEngine.Mesh taxonomy.
//
//   GameEngine.Mesh
//     GameEngine.Mesh.Static    -> oz::StaticMesh   (props / map objects)
//     GameEngine.Mesh.Skeletal  -> oz::SkeletalMesh (animated NPC/player/item)
//
// The asset (Model + animation clips) is shared through oz::MeshCache; per
// instance playback state lives on the owning node (Pawn / mesh object), never
// inside the shared Mesh.
//
// NOTE: raylib already defines global ::Mesh, ::Model and ::Transform, hence the
// `oz` namespace and the oz::MeshTransform spelling.
// ---------------------------------------------------------------------------

namespace oz {

// Forward declaration: MeshData lives in the raylib-free FBX parser, and only
// this TU needs its definition.
namespace fbx { struct MeshData; }

// Transform used for drawing a mesh instance (engine is Y-up, yaw = degrees).
struct MeshTransform {
    Vector3 position{0.0f, 0.0f, 0.0f};
    float yaw = 0.0f;
    Vector3 scale{1.0f, 1.0f, 1.0f};
};

enum class MeshRenderMode : unsigned char {
    LIT = 0,
    UNLIT = 1,
    WIRE = 2
};

// Baked material maps (see Material/OzMaterial.hpp). Owned by MaterialRegistry;
// a Mesh only borrows the handles for the duration of a draw.
struct MeshMaterial {
    Texture2D diffuse{0};   // baked diffuse gate; overrides the model's own map
    Texture2D normal{0};
    Texture2D emissive{0};
    float normalStrength = 1.0f;
    float emissiveScale = 1.0f;
    // Alpha cutout against the diffuse map: 0 = opaque (the default for every
    // existing material), 0.5 for a texel atlas with transparent gaps.
    float alphaCutoff = 0.0f;
    // Draw with back-face culling OFF. Cut-out cards (tree branches, bulbs,
    // banners) have no back geometry, so a one-sided draw hides them from half
    // the world. The CPU toggle is per draw, not per material upload: raylib's
    // Material has no culling field, and the shader flips the normal on a back
    // face (gl_FrontFacing) so the reverse side is lit, not black.
    bool doubleSided = false;
    bool Valid() const { return diffuse.id > 0 || normal.id > 0 || emissive.id > 0; }
};

// Resolve a def-relative asset path: absolute and GameData-rooted paths are used
// verbatim, relative paths are first tried beside the declaring file, otherwise
// handed to the filesystem/package loader.
std::string ResolveMeshAsset(const std::string& baseDir, const std::string& rel);

// Y offset that puts a model's BOUNDS BOTTOM on the ground at `feetY`.
//
// A character GLB can be authored with its body a whole MODEL UNIT above its
// origin (bounds min.y != 0). An instance transform scales that baked offset
// along with the geometry, so at the ~8.66 scale the player model normalises to,
// a min.y of 1.0 holds the body 8.66 units in the air - the online "player model
// is flying above the direction arrow" report. Subtract this from the draw
// position and the feet land on the floor; a model authored at the origin
// (min.y == 0) is unchanged.
inline float MeshFeetOffsetY(const BoundingBox& bounds, float scaleY) {
    return -bounds.min.y * scaleY;
}

class Mesh {
public:
    Mesh() = default;
    virtual ~Mesh();

    Mesh(const Mesh&) = delete;
    Mesh& operator=(const Mesh&) = delete;

    // Load a model and optional diffuse texture. `baseDir` resolves relative
    // paths (must exist for path-relative assets). `applyPointFilter` applies
    // TEXTURE_FILTER_POINT for the PS1 look.
    bool Load(const std::string& meshPath, const std::string& texPath,
              const std::string& baseDir, bool applyPointFilter);

    virtual void Update(float dt) { (void)dt; }

    // Bind the shader to every material slot and draw at the transform.
    virtual void Draw(const MeshTransform& t, Shader litShader);

    // Draw a single submesh (by model mesh index) with a diffuse tint. Used for
    // picking one projectile out of a multi-mesh model.
    void DrawSubmesh(int index, const MeshTransform& t, Shader litShader, Color tint = WHITE);

    // Draw one submesh with an explicit world matrix. Used by the view-model's
    // rigid attachment parts (the detachable magazine), which need to move with
    // the weapon but apply their own local transform.
    void DrawSubmeshMatrix(int index, const Matrix& transform, Shader litShader,
                           Color tint = WHITE);

    // Draw every submesh with an explicit world matrix. Used by the view-model
    // so the weapon inherits the camera's full orientation (pitch + yaw + roll).
    void DrawMatrix(const Matrix& transform, Shader litShader);

    int MeshCount() const { return m_valid ? m_model.meshCount : 0; }

    bool Valid() const { return m_valid; }
    Model& GetModel() { return m_model; }
    const Model& GetModel() const { return m_model; }
    const BoundingBox& Bounds() const { return m_bounds; }
    const std::string& DiskPath() const { return m_diskPath; }

    MeshRenderMode RenderMode = MeshRenderMode::LIT;
    bool WindAffected = false;

    // True when the shader must do the skinning (a GPU-skinning raylib build).
    // CPU-skinning builds upload posed vertices via animVertices themselves, so
    // applying bones again in the shader would double-transform the mesh.
    virtual bool NeedsShaderSkinning() const { return false; }

    // Optional baked material. Set per draw by the caller (a placed entity owns
    // the name; the registry owns the textures). Cleared again with
    // ClearMaterial so a material can never leak onto the next mesh.
    void SetMaterial(const MeshMaterial& mat) { m_material = mat; }
    void ClearMaterial() { m_material = MeshMaterial{}; }

    // True when this mesh carries one material per model slot (the FBX importer
    // sets this). The draw then binds each submesh's own maps, because a single
    // shader program holds ONE emissive/normal map at a time and the Christmas
    // tree's lights atlas (256x128) is not the bark atlas (256x256): binding one
    // for the whole model would sample the bulbs' map with the bark's UVs.
    bool HasMaterialSlots() const { return !m_materialSlots.empty(); }
    // Alpha cutout of model material `slot` (0 = opaque). Used by the lightmap bake
    // to let foliage cards cast dappled, not solid, shadows.
    float SlotAlphaCutoff(int slot) const {
        if (slot >= 0 && slot < (int)m_materialSlots.size()) return m_materialSlots[(size_t)slot].alphaCutoff;
        return m_material.alphaCutoff;
    }

protected:
    void Unload();

    // Upload the material uniforms to `shader`; ALWAYS called, including for a
    // mesh with no material, because the shader retains the previous draw's
    // normal/emissive binding otherwise.
    void BindMaterial(Shader shader) const;
    // Bind one explicit set of maps (used by the per-material draw path).
    void BindMaterialWith(Shader shader, const MeshMaterial& mat) const;
    // Point each model material at the baked diffuse when one is bound, else at
    // the slot's original map (the Mesh is shared, so this must be reversible).
    void ApplyMaterialMaps();
    // Draw one submesh with the maps of ITS OWN material slot.
    void DrawSlotSubmesh(int index, const Matrix& transform, Shader litShader);

    // Parse-to-Model bridge for the FBX importer (raylib's LoadModel has no FBX
    // reader). One raylib mesh per material group, one material per FBX material.
    bool BuildFbxModel(const fbx::MeshData& md, const std::string& baseDir,
                       bool applyPointFilter);

    MeshMaterial m_material;
    // One entry per model material slot, for content that has per-material maps
    // (FBX). EMPTY for every glTF/OBJ mesh, which keeps the single-m_material
    // path byte-for-byte as it was.
    std::vector<MeshMaterial> m_materialSlots;
    // Pristine diffuse handle per material slot, restored when no material is
    // bound (a Mesh is cached and shared, so a bake must not stick to it).
    std::vector<Texture2D> m_baseDiffuse;

    Model m_model{0};
    std::vector<Texture2D> m_ownedTextures;
    std::vector<Shader> m_baseShaders;   // original shader per material slot
    BoundingBox m_bounds{};
    std::string m_diskPath;
    bool m_valid = false;
};

} // namespace oz
