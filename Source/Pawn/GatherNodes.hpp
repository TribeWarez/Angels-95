#pragma once
// ---------------------------------------------------------------------------
// Herbs and essences standing in the world (`: gather` defs): the item def's
// `mesh` standing on the floor with a soft ground glow, or its icon as a small
// billboard when it has none. Client only; who may pick what is decided by
// PickSpot() in Game/Rpg/RpgLogic.hpp.
// ---------------------------------------------------------------------------
#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#include "../Game/Rpg/RpgLogic.hpp"
#include "../Renderer/Mesh/MeshCache.hpp"
#include <functional>
#include <map>

namespace oz {
namespace rpg {

struct GatherSpot {
    std::string id, item;                      // gather def, item def
    int index = 0;
    Vector3 pos{};                             // engine order, on the ground

    std::string Key() const { return SpotKey(id, index); }
};

class GatherField {
public:
    static constexpr float kReach = 3.0f, kDrawDistance = 110.0f;
    std::vector<GatherSpot> all;

    void Sync(const std::string& world) {
        const uint32_t rev = LightningEntityRegistry::Instance().Revision();
        if (world == m_world && rev == m_revision) return;
        m_world = world;
        m_revision = rev;
        all.clear();
        m_settled = false;
        m_looks.clear();                       // a def edit can change the model
        for (const auto& [id, g] : Data().gathers)
            if (g.world == world)
                for (int i = 0; i < (int)g.spots.size(); i++)
                    all.push_back({id, g.item, i, {g.spots[i].Ex(), g.spots[i].Ey(), g.spots[i].Ez()}});
    }

    // Authored heights are approximate: drop each spot onto the floor once.
    void Settle(const std::function<bool(float, float, float, float&)>& ground) {
        if (m_settled) return;
        m_settled = true;
        for (GatherSpot& s : all) {
            float y = 0.0f;
            if (ground(s.pos.x, s.pos.z, s.pos.y + 3.0f, y) && std::fabs(y - s.pos.y) < 6.0f) s.pos.y = y;
        }
    }

    static bool Grown(const GatherSpot& s, const PickedSpots& picked, double now) {
        auto it = picked.find(s.Key());
        return it == picked.end() || now >= it->second;
    }

    const GatherSpot* Nearest(Vector3 feet, const PickedSpots& picked, double now) const {
        const GatherSpot* best = nullptr;
        float bestDist = kReach;
        for (const GatherSpot& s : all) {
            const float d = std::hypot(feet.x - s.pos.x, feet.z - s.pos.z);
            if (d <= bestDist && std::fabs(feet.y - s.pos.y) <= 4.0f && Grown(s, picked, now)) {
                best = &s;
                bestDist = d;
            }
        }
        return best;
    }

    // The models. Opaque: draw with the props, before anything transparent.
    void DrawMeshes(const Camera3D& cam, const PickedSpots& picked, double now, Shader lit) {
        for (const GatherSpot& s : all) {
            if (Vector3Distance(cam.position, s.pos) > kDrawDistance || !Grown(s, picked, now)) continue;
            const Look& look = LookOf(s.item);
            if (!look.mesh) continue;
            // Every spot gets its own heading and size, so a patch is not a row of clones.
            const float seed = std::fabs(std::sin(s.pos.x * 12.9898f + s.pos.z * 78.233f));
            oz::MeshTransform t;
            t.position = s.pos;
            if (look.spin != 0.0f) t.position.y += 0.08f * std::sin((float)now * 1.6f + seed * 6.0f);
            t.yaw = seed * 360.0f + (float)std::fmod(look.spin * now, 360.0);
            const float size = look.scale * (0.9f + 0.2f * seed);
            t.scale = {size, size, size};
            look.mesh->Draw(t, lit);
        }
    }

    // Glow rings and icon fallbacks. Call inside 3D mode, after the opaque world.
    void Draw(const Camera3D& cam, const PickedSpots& picked, double now) {
        rlDrawRenderBatchActive();
        rlDisableDepthMask();                  // soft edges must not hide each other
        for (const GatherSpot& s : all) {
            if (Vector3Distance(cam.position, s.pos) > kDrawDistance || !Grown(s, picked, now)) continue;
            const bool model = LookOf(s.item).mesh != nullptr;
            const Texture2D tex = model ? Texture2D{} : Art(s.item);
            if (!model && tex.id == 0) continue;
            const float bob = 0.06f * std::sin((float)now * 2.0f + s.pos.x + s.pos.z);
            const float pulse = 0.7f + 0.3f * std::sin((float)now * 2.4f + s.pos.x);
            const unsigned char a = (unsigned char)(90 * pulse);
            DrawCircle3D({s.pos.x, s.pos.y + 0.08f, s.pos.z}, 0.75f, {1, 0, 0}, 90.0f, {150, 255, 190, a});
            if (!model) DrawBillboard(cam, tex, {s.pos.x, s.pos.y + 0.85f + bob, s.pos.z}, 1.4f, WHITE);
        }
        rlDrawRenderBatchActive();
        rlEnableDepthMask();
    }

private:
    struct Look {
        std::shared_ptr<oz::Mesh> mesh;        // null: no usable model
        float scale = 1.0f, spin = 0.0f;       // `mesh_scale`, `mesh_spin` (degrees/s; also hovers)
    };

    const Look& LookOf(const std::string& item) {
        auto it = m_looks.find(item);
        if (it != m_looks.end()) return it->second;
        Look look;
        const EntityDef* d = LightningEntityRegistry::Instance().Find(item);
        if (d && !d->mesh.empty()) {
            look.mesh = oz::MeshCache::Instance().GetStatic(d->mesh, d->texture, "", true);
            if (look.mesh && !look.mesh->Valid()) look.mesh.reset();
            look.scale = Num(*d, "mesh_scale", 1.0f);
            look.spin = Num(*d, "mesh_spin", 0.0f);
        }
        return m_looks[item] = look;
    }

    Texture2D Art(const std::string& item) {
        auto it = m_art.find(item);
        if (it != m_art.end()) return it->second;
        const EntityDef* d = LightningEntityRegistry::Instance().Find(item);
        const std::string path = d ? Str(*d, "item_icon") : std::string();
        Texture2D t{};
        if (!path.empty() && FileExists(path.c_str())) t = LoadTexture(path.c_str());
        if (t.id) SetTextureFilter(t, TEXTURE_FILTER_BILINEAR);
        return m_art[item] = t;
    }

    std::map<std::string, Look> m_looks;
    std::map<std::string, Texture2D> m_art;
    std::string m_world;
    uint32_t m_revision = 0;
    bool m_settled = false;
};

} // namespace rpg
} // namespace oz
