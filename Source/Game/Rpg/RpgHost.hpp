#pragma once
// ---------------------------------------------------------------------------
// Game-loop glue for the NPC game. Included by Main.cpp only (uses the globals
// of Core.hpp): hooks, one Frame() per tick, travel, offline levelling, saves.
// ---------------------------------------------------------------------------
#include "../../UI/RpgUi.hpp"

namespace oz {
namespace rpg {
namespace host {

inline void Travelled(const Travel& t) {
    Game& g = Client();
    const float eye = g_playerMovement.EyeHeight;
    const Vector3 to = {t.pos.Ex(), t.pos.Ey() + eye, t.pos.Ez()};
    Camera3D& cam = AngelTechData.MainCamera;
    g.node.clear();
    g.shop.clear();
    const std::string here = oz::mapwin::WorldName(g_world_to_load);
    if (t.world == here) {
        if (t.kind == "flight") {
            g.taxi.Start(cam.position, to, t.speed, t.altitude);
        } else {
            cam.target = Vector3Add(cam.target, Vector3Subtract(to, cam.position));
            cam.position = to;
        }
        return;
    }
    // Another zone: the same road a level portal takes.
    g_portalHasReturn = false;
    strncpy(g_world_to_load, t.world.c_str(), sizeof(g_world_to_load) - 1);
    g_world_to_load[sizeof(g_world_to_load) - 1] = '\0';
    g_portalSpawnPos = to;
    g_portalTransitionPending = true;
    SetSceneFlag = true;
    g_portalCooldown = 3.0f;
    NetworkRequestWorld(NetworkWorldIndexByName(t.world.c_str()));
}

inline void Install() {
    Game& g = Client();
    g.say = [](const std::string& m) { AngelTechTextSystem.Write(m.c_str()); };
    g.sound = [](const std::string& path) { SoundManager::Instance().PlayStatSound(path, 0.8f, 1.0f); };
    g.travel = &Travelled;
    g.send = [](const WireRequest& w) { g_client.send_rpg(w); };
    g.addXp = [](int n) {
        auto& em = LightningEntityManager::Instance();
        em.SetPlayerXP(em.GetPlayerXP() + n);
    };
    g.spawnEvent = [](const std::string& name) {
        oz::events::Event ev;
        ev.topic = "rpg.event";
        ev.s0 = name;
        oz::events::EventBus::Instance().Emit(ev);
        if (LightningEntityRegistry::Instance().Find(name)) LightningEntityManager::Instance().Spawn(name);
    };
    g_client.set_on_rpg([](const WireReply& w) { Client().Receive(w); });
}

// Offline there is no server to turn XP into levels. Same curve as AngelServ
// (100 XP, x1.3 per level).
inline void LevelUp() {
    auto& em = LightningEntityManager::Instance();
    int xp = em.GetPlayerXP(), level = em.GetPlayerLevel();
    int next = std::max(1, em.GetPlayerXPToNext());
    while (xp >= next && level < 100) {
        xp -= next;
        level++;
        next = (int)(next * 1.3f);
        AngelTechTextSystem.Write(TextFormat("You reached level %d.", level));
    }
    if (level == em.GetPlayerLevel()) return;
    em.SetPlayerLevel(level);
    em.SetPlayerXP(xp);
    em.SetPlayerXPToNext(next);
}

inline void Frame(float dt, bool otherPanels) {
    Game& g = Client();
    const bool online = g_network_enabled && g_client.is_connected() && g_client.has_player_id();
    if (online != g.online) {
        g.online = online;
        g.haveSnapshot = false;
        g.ledger = Ledger{};
        g.assembler.Reset();
        g.node.clear();
        g.shop.clear();
        if (online) g.Ask({Op::Sync});
    }
    if (!online) LevelUp();

    const Camera3D& cam = AngelTechData.MainCamera;
    g.who.world = oz::mapwin::WorldName(g_world_to_load);
    g_currentWorld = g.who.world;
    g.who.level = LightningEntityManager::Instance().GetPlayerLevel();
    g.who.klass = PlayerProfileManager::Instance().Active().modelPath;
    if (g.who.klass.empty()) g.who.klass = "arcanist";
    g.who.ex = cam.position.x;
    g.who.ey = cam.position.y - g_playerMovement.EyeHeight;
    g.who.ez = cam.position.z;
    g.who.now = GetTime();

    g.npcs.Sync(g.who.world);
    const auto ground = [](float x, float z, float fromY, float& y) {
        oz::physics::OzoneCollisionQuery q;
        const auto s = q.SampleGround(x, z, fromY);
        y = s.y;
        return s.valid;
    };
    const NpcPawn* greeted = g.npcs.Update(
        dt, {g.who.ex, g.who.ey, g.who.ez}, g.session.npc.empty() ? std::string() : g.session.npc, ground);
    g.herbs.Sync(g.who.world);
    g.herbs.Settle(ground);
    if (greeted && !greeted->def.greetSound.empty() && g.sound) g.sound(greeted->def.greetSound);

    g.ReportUse();
    ui::FillMapPins();

    // Walked away from an open window.
    if (!g.node.empty() || !g.shop.empty()) {
        const NpcPawn* with = g.npcs.Find(g.session.npc);
        if (!with || with->Flat({g.who.ex, g.who.ey, g.who.ez}) > with->def.talkRadius + 3.0f) g.CloseWindows();
    }

    const bool free = !otherPanels && !ui::Open() && !angelhud::g_state.chatFocus && !g.taxi.active;
    // `nearNpc`, not `near`: windef.h (MinGW) defines `near` as an empty macro.
    const NpcPawn* nearNpc = free ? g.npcs.Nearest({g.who.ex, g.who.ey, g.who.ez}) : nullptr;
    const GatherSpot* herb = free && !nearNpc
        ? g.herbs.Nearest({g.who.ex, g.who.ey, g.who.ez}, g.picked, g.who.now) : nullptr;
    angelhud::g_interactClaimed = nearNpc != nullptr || herb != nullptr || ui::Open();
    if (nearNpc && Keybinds::Pressed(GameAction::Interact)) g.Ask({Op::Talk, nearNpc->def.id});
    if (herb && Keybinds::Pressed(GameAction::Interact)) {
        Request r{Op::Gather, herb->id};
        r.index = herb->index;
        g.Ask(r);
    }
    if (!otherPanels && !angelhud::g_state.chatFocus && Keybinds::Pressed(GameAction::QuestLog)) ui::ToggleLog();
}

} // namespace host
} // namespace rpg
} // namespace oz
