#pragma once
// Worn gear on third-person characters and the inventory figure.
//
// Each slot has one "<def>_worn.obj" authored in a unit box, facing +Z. The
// "GearFit" defs say where that box goes on every roster character. All numbers
// are fractions of the character's height (model bounds), measured in the
// character's own facing frame: +z forward, -x the character's right.
#include "raylib.h"
#include "rlgl.h"
#include "Mesh/MeshCache.hpp"
#include "../Pawn/GearTable.hpp"
#include "../Pawn/EquipSlots.hpp"
#include <string>
#include <vector>

namespace oz::gear {

struct Anchor { float x, y, z, w, h, d, tilt; };   // tilt: roll in degrees

struct Body {
    std::string id;
    bool fallback = false;    // used for characters with no fit of their own
    float yawOffset = 0;      // models authored facing something other than +Z
    Anchor head{}, chest{}, belt{}, amulet{};
    Anchor foot[2]{}, leg[2]{}, arm[2]{}, ring{};          // [0] = right, [1] = left
    // Boots while LEG armour is worn. Robed characters swap to their roster
    // `mesh_legs` model then (robe hidden, feet under the hips), so the boots
    // move from the hem to the real feet. w == 0: use `foot`.
    Anchor footBare[2]{};
};

inline Anchor AnchorFrom(const EntityDef& d, const std::string& key) {
    Anchor a{};
    const auto at = d.stats.vec3s.find(key + "_at");
    const auto size = d.stats.vec3s.find(key + "_size");
    if (at != d.stats.vec3s.end()) { a.x = at->second[0]; a.y = at->second[1]; a.z = at->second[2]; }
    if (size != d.stats.vec3s.end()) { a.w = size->second[0]; a.h = size->second[1]; a.d = size->second[2]; }
    a.tilt = Num(d, (key + "_tilt").c_str());
    return a;
}

// The "GearFit" defs, reloaded when the registry changes.
inline const std::vector<Body>& Bodies() {
    static std::vector<Body> bodies;
    static uint32_t revision = 0;
    auto& reg = LightningEntityRegistry::Instance();
    if (revision == reg.Revision()) return bodies;
    revision = reg.Revision();
    bodies.clear();
    std::vector<const EntityDef*> defs;
    reg.FindDerived("GearFit", defs);
    for (const EntityDef* d : defs) {
        Body b;
        b.id = Str(*d, "character");
        b.fallback = Num(*d, "default_fit") != 0;
        b.yawOffset = Num(*d, "yaw_offset");
        b.head = AnchorFrom(*d, "head");     b.chest = AnchorFrom(*d, "chest");
        b.belt = AnchorFrom(*d, "belt");     b.amulet = AnchorFrom(*d, "amulet");
        b.ring = AnchorFrom(*d, "ring");
        static const char* const kSide[2] = {"_r", "_l"};
        for (int s = 0; s < 2; s++) {
            b.foot[s] = AnchorFrom(*d, std::string("foot") + kSide[s]);
            b.leg[s] = AnchorFrom(*d, std::string("leg") + kSide[s]);
            b.arm[s] = AnchorFrom(*d, std::string("arm") + kSide[s]);
            b.footBare[s] = AnchorFrom(*d, std::string("foot_bare") + kSide[s]);
        }
        bodies.push_back(std::move(b));
    }
    return bodies;
}

// Unknown or empty ids use the fit marked `default_fit`.
inline const Body* BodyFor(const std::string& characterId) {
    const Body* fallback = nullptr;
    for (const Body& b : Bodies()) {
        if (characterId == b.id) return &b;
        if (b.fallback || !fallback) fallback = &b;
    }
    return fallback;
}

inline void DrawWornPart(int gearId, const Anchor& a, Shader litShader) {
    const Piece* p = Find(gearId);
    if (!p) return;
    const std::string mesh = std::string("GameData/Global/Gear/") + p->def + "_worn.obj";
    const std::string tex = "GameData/Global/Gear/gear_t" + std::to_string(p->tier) + ".png";
    auto m = MeshCache::Instance().GetStatic(mesh, tex, "GameData/", true);
    if (!m || !m->Valid()) return;
    rlPushMatrix();
    rlTranslatef(a.x, a.y, a.z);
    rlRotatef(a.tilt, 0.0f, 0.0f, 1.0f);
    rlScalef(a.w, a.h, a.d);
    m->Draw(MeshTransform{}, litShader);
    rlPopMatrix();
}

// `ids` are the worn gear ids by equipment slot (0 = empty). `feet`, `yawDeg`
// and `height` match how the character itself is drawn.
inline void DrawWornGear(const std::string& characterId, const int (&ids)[8], Vector3 feet,
                         float yawDeg, float height, float yScale, Shader litShader) {
    bool any = false;
    for (int id : ids) any = any || id != 0;
    if (!any) return;
    const Body* fit = BodyFor(characterId);
    if (!fit) return;
    const Body& b = *fit;
    rlPushMatrix();
    rlTranslatef(feet.x, feet.y, feet.z);
    rlRotatef(yawDeg + b.yawOffset, 0.0f, 1.0f, 0.0f);
    rlScalef(height, height * yScale, height);
    const auto slot = [&](EquipSlotType s) { return ids[(int)s]; };
    const bool legsWorn = slot(EquipSlotType::LEGS) != 0;   // robe hidden, see PlayerModel::DrawInstance
    DrawWornPart(slot(EquipSlotType::ARMOR), b.chest, litShader);
    DrawWornPart(slot(EquipSlotType::HELMET), b.head, litShader);
    DrawWornPart(slot(EquipSlotType::ACCESSORY1), b.belt, litShader);
    DrawWornPart(slot(EquipSlotType::JEWELRY1), b.amulet, litShader);
    DrawWornPart(slot(EquipSlotType::JEWELRY2), b.ring, litShader);
    for (int side = 0; side < 2; side++) {
        const Anchor& foot = (legsWorn && b.footBare[side].w > 0.0f) ? b.footBare[side] : b.foot[side];
        DrawWornPart(slot(EquipSlotType::BOOTS), foot, litShader);
        DrawWornPart(slot(EquipSlotType::LEGS), b.leg[side], litShader);
        DrawWornPart(slot(EquipSlotType::ACCESSORY2), b.arm[side], litShader);
    }
    rlPopMatrix();
}

} // namespace oz::gear
