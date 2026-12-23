#pragma once
#include "raylib.h"
#include "Mesh/Mesh.hpp"
#include "Mesh/SkeletalMesh.hpp"
#include "../Menu/CharacterRoster.hpp"
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>

struct EntityDef;

namespace oz {

// ---------------------------------------------------------------------------
// PlayerModel — per-character model cache.
//
// `characterId` is a roster id from GameData/Pawn/Player/characters.cfg. An
// empty/unknown id resolves through the original chain:
//   1. the roster entry's mesh/texture/mesh_type
//   2. the "Player" LightningScript def
//   3. GameData/Pawn/Player/Plague_Arcanist.glb
//   4. GameData/Pawn/Player/Character_Killer_01.glb
//   5. nothing (caller draws a placeholder)
//
// Assets are shared through oz::MeshCache; per-instance playback state stays
// with the caller. Client-only.
// ---------------------------------------------------------------------------
class PlayerModel {
public:
    static PlayerModel& Instance();

    Mesh* Get(const std::string& characterId = {});
    SkeletalMesh* Skeletal(const std::string& characterId = {});
    bool Ready(const std::string& characterId = {});

    // Drop every reference and allow the next Get() to resolve again. The
    // assets themselves stay in MeshCache. Called on world load.
    void Invalidate();

    // Scale that renders `characterId` at `targetHeight` engine units tall.
    float NormalisedScale(const std::string& characterId, float targetHeight);

    // Draw one instance with its feet at t.position, facing t.yaw (degrees).
    // `legsArmor`: leg armour is worn, so draw the roster's `mesh_legs` variant
    // (the robe removed, legs modelled) when the character has one. It is
    // authored with the same bounds, so scale / feet offset / gear anchors of
    // the main mesh still apply.
    void DrawInstance(const std::string& characterId, const MeshTransform& t,
                      Shader litShader, int animClip = -1, float animTime = 0.0f,
                      bool legsArmor = false);

    // Back-compat wrappers for callers that only need the default model.
    float NormalisedScale(float targetHeight) { return NormalisedScale({}, targetHeight); }
    void DrawInstance(const MeshTransform& t, Shader litShader,
                      int animClip = -1, float animTime = 0.0f) {
        DrawInstance({}, t, litShader, animClip, animTime);
    }

private:
    PlayerModel() = default;

    struct Entry {
        std::shared_ptr<Mesh> mesh;
        SkeletalMesh* skel = nullptr;
        bool tried = false;
        double retryAfter = 0.0;
        std::string sourcePath;
    };

    Entry& EnsureLoaded(const std::string& characterId);
    Entry* LegsEntry(const std::string& characterId);   // nullptr: no mesh_legs
    bool TryResolveAsset(const std::string& characterId, std::string& meshPath,
                         std::string& texPath, bool& skeletal) const;
    static std::string ResolveId(const std::string& characterId);

    std::unordered_map<std::string, Entry> m_entries;
    std::unordered_map<std::string, Entry> m_legs;      // mesh_legs variants by resolved id
    std::unordered_set<std::string> m_unknownReported;

    // Correction between a character mesh's AUTHORED forward axis and the yaw the
    // engine uses (yaw 0 = +Z in engine space, i.e. ozone north; the sender's
    // yaw is atan2(fwd.x, fwd.z), so its forward vector is (sin yaw, 0, cos yaw)).
    //
    // The shipped Plague Arcanist GLB is authored facing +Z, so this is 0: its
    // world forward comes out as (sin yaw, 0, cos yaw), exactly the direction
    // DrawRemotePlayers3D's aim line uses. It was 180 for years, left over from
    // the PSX Killer rig the model replaced in b88 - never re-checked after the
    // swap - which drew every player 180 degrees backwards: standing in front of
    // someone showed their back, and the body pointed opposite its own aim line.
    // A future character authored facing -Z needs 180 here; one facing +/-X needs
    // 270 or 90. There is no per-character override (CharacterDef has no facing
    // field), so ALL characters must share the authored axis.
    static constexpr float kFacingOffsetDeg = 0.0f;
    static constexpr double kRetryInterval = 2.0;
};

} // namespace oz
