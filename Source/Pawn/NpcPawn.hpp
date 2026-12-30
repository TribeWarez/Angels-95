#pragma once
// ---------------------------------------------------------------------------
// Friendly NPCs. NpcPawn is the passive base (looks at you, walks its patrol,
// greets, carries an overhead marker); MerchantPawn, QuestNpcPawn and
// TransportPawn are what a `: character` def's `role` turns into.
//
// They are not Pawns in PawnSystem: they cannot be hurt, targeted or aggroed,
// and the combat FSM never sees them. Client only; the rules are in
// Game/Rpg/RpgLogic.hpp.
// ---------------------------------------------------------------------------
#include "raylib.h"
#include "raymath.h"
#include "../Game/Rpg/RpgLogic.hpp"
#include "../Renderer/Mesh/MeshCache.hpp"
#include <functional>
#include <memory>

namespace oz {
namespace rpg {

class NpcPawn {
public:
    explicit NpcPawn(const Character& c) : def(c) {
        pos = {c.pos.Ex(), c.pos.Ey(), c.pos.Ez()};
        yaw = c.yaw;
    }
    virtual ~NpcPawn() = default;

    Character def;                             // a copy: defs can hot-reload
    Vector3 pos{};
    float yaw = 0.0f;                          // degrees, 0 = +Z
    float bubble = 0.0f;                       // greeting seconds left

    Pos At() const { return {pos.x, pos.z, pos.y}; }          // back to OZONE order
    float Flat(Vector3 p) const { return std::hypot(p.x - pos.x, p.z - pos.z); }
    bool CanTalk(Vector3 feet) const {
        return Flat(feet) <= def.talkRadius && std::fabs(feet.y - pos.y) <= 4.0f;
    }

    // Returns true on the frame the player steps into greeting range.
    bool Update(float dt, Vector3 feet, bool talking) {
        const float dist = Flat(feet);
        bubble = std::max(0.0f, bubble - dt);
        m_greetCooldown = std::max(0.0f, m_greetCooldown - dt);

        float want = def.yaw;
        if (talking || dist <= def.lookRadius) {
            want = atan2f(feet.x - pos.x, feet.z - pos.z) * RAD2DEG;
        } else if (!def.patrol.empty()) {
            const Pos& t = def.patrol[m_leg % def.patrol.size()];
            const Vector3 to = {t.Ex() - pos.x, 0.0f, t.Ez() - pos.z};
            const float left = Vector3Length(to);
            if (m_wait > 0.0f) m_wait -= dt;
            else if (left < 0.2f) { m_leg++; m_wait = def.patrolWait; }
            else {
                const float step = std::min(left, def.patrolSpeed * dt);
                pos.x += to.x / left * step;
                pos.z += to.z / left * step;
                pos.y += (t.Ey() - pos.y) * std::min(1.0f, step / left);
                want = atan2f(to.x, to.z) * RAD2DEG;
            }
        }
        const float turn = std::remainder(want - yaw, 360.0f);
        yaw += turn * std::min(1.0f, dt * 6.0f);

        const bool inRange = dist <= def.greetRadius;   // not `near`: windef.h macro
        const bool greet = inRange && !m_near && m_greetCooldown <= 0.0f && !def.greeting.empty();
        m_near = inRange;
        if (greet) { bubble = 4.0f; m_greetCooldown = 30.0f; }
        return greet;
    }

    void Draw(Shader lit) {
        if (!m_tried) {
            m_tried = true;
            if (!def.model.empty())
                m_mesh = oz::MeshCache::Instance().GetStatic(def.model, def.texture, "", true);
        }
        const Color tint = {(unsigned char)def.tint[0], (unsigned char)def.tint[1],
                            (unsigned char)def.tint[2], 255};
        if (!m_mesh || !m_mesh->Valid()) {
            DrawCylinder(pos, 0.5f, 0.6f, def.height, 8, tint);
            return;
        }
        const BoundingBox b = m_mesh->Bounds();
        const float h = b.max.y - b.min.y;
        const float scale = h > 0.001f ? def.height / h : 1.0f;
        oz::MeshTransform t;
        t.position = pos;
        t.position.y += oz::MeshFeetOffsetY(b, scale);
        t.yaw = yaw;
        t.scale = {scale, scale, scale};
        m_mesh->Draw(t, lit);
        // Roles share a body, so each stands on its own coloured ring.
        DrawCircle3D({pos.x, pos.y + 0.06f, pos.z}, 1.1f, {1, 0, 0}, 90.0f, tint);
    }

private:
    std::shared_ptr<oz::Mesh> m_mesh;
    bool m_tried = false, m_near = false;
    float m_greetCooldown = 0.0f, m_wait = 0.0f;
    size_t m_leg = 0;
};

// Sells from a catalog; stock and buyback live with the authority.
class MerchantPawn : public NpcPawn { public: using NpcPawn::NpcPawn; };
// Hands out and takes back quests.
class QuestNpcPawn : public NpcPawn { public: using NpcPawn::NpcPawn; };
// Flight and portal master.
class TransportPawn : public NpcPawn { public: using NpcPawn::NpcPawn; };

inline std::unique_ptr<NpcPawn> MakeNpc(const Character& c) {
    switch (c.role) {
        case Role::Merchant:  return std::make_unique<MerchantPawn>(c);
        case Role::Quest:     return std::make_unique<QuestNpcPawn>(c);
        case Role::Transport: return std::make_unique<TransportPawn>(c);
        default:              return std::make_unique<NpcPawn>(c);
    }
}

// The NPCs of the world that is loaded.
class NpcSystem {
public:
    std::vector<std::unique_ptr<NpcPawn>> all;
    // Height of the walkable surface at or below `fromY`; false when there is none.
    using Ground = std::function<bool(float x, float z, float fromY, float& y)>;

    // Returns true when someone greeted the player this frame.
    const NpcPawn* Update(float dt, Vector3 feet, const std::string& talking, const Ground& ground) {
        const NpcPawn* greeted = nullptr;
        for (auto& n : all) {
            if (n->Update(dt, feet, n->def.id == talking)) greeted = n.get();
            // Authored heights are approximate: settle once, then follow the floor.
            float y = 0.0f;
            if (ground && (!m_settled || !n->def.patrol.empty()) &&
                ground(n->pos.x, n->pos.z, n->pos.y + 3.0f, y) && std::fabs(y - n->pos.y) < 6.0f)
                n->pos.y = y;
        }
        m_settled = true;
        return greeted;
    }

    void Sync(const std::string& world) {
        const uint32_t rev = LightningEntityRegistry::Instance().Revision();
        if (world == m_world && rev == m_revision) return;
        m_world = world;
        m_revision = rev;
        all.clear();
        m_settled = false;
        for (const auto& [id, c] : Data().characters)
            if (c.world == world) all.push_back(MakeNpc(c));
    }
    NpcPawn* Find(const std::string& id) {
        for (auto& n : all)
            if (n->def.id == id) return n.get();
        return nullptr;
    }
    NpcPawn* Nearest(Vector3 feet) {
        NpcPawn* best = nullptr;
        for (auto& n : all)
            if (n->CanTalk(feet) && (!best || n->Flat(feet) < best->Flat(feet))) best = n.get();
        return best;
    }
    // The figures are 20-30k triangles each: skip the ones behind the camera or far away.
    void Draw(const Camera3D& cam, Shader lit) {
        const Vector3 fwd = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
        for (auto& n : all) {
            const Vector3 to = Vector3Subtract(n->pos, cam.position);
            if (Vector3Length(to) > 260.0f || Vector3DotProduct(to, fwd) < -6.0f) continue;
            n->Draw(lit);
        }
    }

private:
    std::string m_world;
    uint32_t m_revision = 0;
    bool m_settled = false;
};

} // namespace rpg
} // namespace oz
