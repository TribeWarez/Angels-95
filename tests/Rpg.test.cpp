// NPC / dialogue / quest / economy rules against the shipped defs.
// Run from the repo root. Build (after `make`, which provides build/miniz.o):
//   g++ -std=c++20 -ISource -I<raylib>/src -DOMEGA_TEST_ENV tests/Rpg.test.cpp Source/Log.cpp build/miniz.o \
//     Source/Script/LightningEntityRegistry.cpp Source/Script/LightningScriptParser.cpp \
//     Source/Script/LightningScriptContext.cpp -o test_rpg && ./test_rpg
#include "../Source/Server/RpgServer.hpp"
#include "../Source/Game/Rpg/RpgLogic.hpp"
#include <cstdio>
#include <fstream>
#include <set>

static int failed = 0, total = 0;
#define CHECK(c) do { ++total; if (!(c)) { ++failed; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
using namespace oz::rpg;

static int Always() { return 0; }
static int Never() { return 99; }

static Who At(const Content& c, const char* npc, int level = 1) {
    const Character* n = c.FindCharacter(npc);
    Who w;
    w.level = level;
    w.world = n->world;
    w.ex = n->pos.Ex(); w.ey = n->pos.Ey(); w.ez = n->pos.Ez();
    return w;
}
// Pick the choice whose text contains `text`.
static Result Say(const char* npc, const char* text, Session& s, Ledger& l, ShopState& sh,
                  const Who& w, const Content& c) {
    const Node* n = c.FindNode(s.node);
    if (n)
        for (int i : Visible(*n, l, w, c))
            if (n->choices[(size_t)i].text.find(text) != std::string::npos)
                return Apply({Op::Choose, npc, "", i, 1}, s, l, sh, w, c);
    Result r; r.ok = false; r.message = "no such choice"; return r;
}

int main() {
    auto& reg = LightningEntityRegistry::Instance();
    reg.Init();
    const Content& c = Data();

    // --- Content is consistent ------------------------------------------------
    CHECK(c.characters.size() >= 12 && c.quests.size() >= 6 && c.hubs.size() >= 3);
    for (const auto& [id, n] : c.characters) {
        CHECK(c.FindNode(n.dialogue) != nullptr);
        CHECK(n.catalog.empty() || c.FindCatalog(n.catalog));
        for (const auto& r : n.routes) CHECK(c.FindRoute(r) != nullptr);
    }
    for (const auto& [id, n] : c.nodes)
        for (const auto& ch : n.choices) {
            if (!ch.next.empty() && !c.FindNode(ch.next)) printf("  %s -> %s\n", id.c_str(), ch.next.c_str());
            CHECK(ch.next.empty() || c.FindNode(ch.next));
        }
    for (const auto& [id, q] : c.quests) {
        CHECK(c.FindCharacter(q.giver) && c.FindCharacter(q.turnin));
        CHECK(!q.goals.empty());
        for (const auto& g : q.goals)
            if (g.kind == GoalKind::Collect) CHECK(Item(g.target).known);
        for (const auto& it : q.rewards) CHECK(Item(it.item).known);
    }
    for (const auto& [id, k] : c.catalogs)
        for (const auto& e : k.entries) { CHECK(Item(e.item).known); CHECK(e.price > 0); }
    for (const auto& l : c.loot) CHECK(Item(l.item).known);
    // Item ids stay unique.
    std::set<int> ids;
    std::vector<const EntityDef*> items;
    reg.FindDerived("InventoryItem", items);
    for (const EntityDef* d : items) {
        const int id = (int)Num(*d, "gear_id", Num(*d, "item_id"));
        if (id > 0) CHECK(ids.insert(id).second);
    }
    CHECK(Money(5) == "5c" && Money(12345) == "1g 23s 45c" && Money(200) == "2s 0c");

    // --- Quest accept -> kill -> turn in --------------------------------------
    Ledger l; Session s; ShopState shops;
    Who cap = At(c, "npc_ranger_captain");
    CHECK(MarkerFor(*c.FindCharacter("npc_ranger_captain"), l, cap, c) == Marker::Available);
    CHECK(!Apply({Op::Choose, "npc_ranger_captain", "", 0, 1}, s, l, shops, cap, c).ok);   // no talk yet
    Who distant = cap; distant.ex += 60;   // not `far`: windef.h (MinGW) defines it as an empty macro
    CHECK(!Apply({Op::Talk, "npc_ranger_captain"}, s, l, shops, distant, c).ok);
    CHECK(Apply({Op::Talk, "npc_ranger_captain"}, s, l, shops, cap, c).ok && s.node == "d_captain_root");
    CHECK(!Say("npc_ranger_captain", "gorge sounds busy", s, l, shops, cap, c).ok);        // gated by prereq
    CHECK(Say("npc_ranger_captain", "Anything I can do", s, l, shops, cap, c).ok);
    CHECK(Say("npc_ranger_captain", "I will do it", s, l, shops, cap, c).ok);
    CHECK(l.State("q_first_report") == QuestState::Active);
    // Talking to the scout completes the goal, then turn in there.
    Who sc = At(c, "npc_scout");
    CHECK(Apply({Op::Talk, "npc_scout"}, s, l, shops, sc, c).ok);
    CHECK(Ready(l, *c.FindQuest("q_first_report")));
    CHECK(MarkerFor(*c.FindCharacter("npc_scout"), l, sc, c) == Marker::Ready);
    const Result done = Say("npc_scout", "Captain sent me", s, l, shops, sc, c);
    CHECK(done.ok && done.xp == 40 && l.money == 150 && l.rep["rangers"] == 25);
    CHECK(l.State("q_first_report") == QuestState::Done);
    CHECK(!Say("npc_scout", "Captain sent me", s, l, shops, sc, c).ok);                    // once only

    Apply({Op::Talk, "npc_ranger_captain"}, s, l, shops, cap, c);
    CHECK(Say("npc_ranger_captain", "gorge sounds busy", s, l, shops, cap, c).ok);
    CHECK(Say("npc_ranger_captain", "I will do it", s, l, shops, cap, c).ok);
    for (int i = 0; i < 6; i++) OnKill("Walker", l, c, Never);
    CHECK(GoalHave(l, *c.FindQuest("q_gorge_cull"), 0) == 4);
    CHECK(Ready(l, *c.FindQuest("q_gorge_cull")));

    // --- Quest drops only while needed; junk always ---------------------------
    Ledger d;
    OnKill("Walker", d, c, Always);
    CHECK(d.Item("ShadowsilkGland") == 0 && d.Item("SpiderVenom") == 1);
    d.quests["q_shadowsilk"] = {QuestState::Active, {0}};
    for (int i = 0; i < 9; i++) OnKill("Walker", d, c, Always);
    CHECK(d.Item("ShadowsilkGland") == 5 && d.Item("SpiderVenom") == 10);
    CHECK(Ready(d, *c.FindQuest("q_shadowsilk")));
    Session ds;
    CHECK(Apply({Op::Abandon, "", "q_shadowsilk"}, ds, d, shops, cap, c).ok);
    CHECK(d.Item("ShadowsilkGland") == 0 && d.State("q_shadowsilk") == QuestState::None);

    // --- Trade ------------------------------------------------------------------
    Ledger t; t.money = 1000; t.items["SpiderVenom"] = 3; t.items["ShadowsilkGland"] = 2;
    Session ts;
    Who q = At(c, "npc_quartermaster");
    Apply({Op::Talk, "npc_quartermaster"}, ts, t, shops, q, c);
    CHECK(!Apply({Op::Buy, "npc_quartermaster", "", 0, 1}, ts, t, shops, q, c).ok);        // window shut
    CHECK(Say("npc_quartermaster", "stores", ts, t, shops, q, c).ok && ts.shop == "catalog_quartermaster");
    CHECK(Apply({Op::Buy, "npc_quartermaster", "", 0, 2}, ts, t, shops, q, c).ok);
    CHECK(t.money == 760 && t.Item("HealthVial") == 2);
    CHECK(!Apply({Op::Buy, "npc_quartermaster", "", 3, 1}, ts, t, shops, q, c).ok);        // level 3
    q.level = 5; t.money = 5000;
    CHECK(Apply({Op::Buy, "npc_quartermaster", "", 3, 2}, ts, t, shops, q, c).ok);
    CHECK(!Apply({Op::Buy, "npc_quartermaster", "", 3, 1}, ts, t, shops, q, c).ok);        // sold out
    q.now = 601;
    CHECK(Apply({Op::Buy, "npc_quartermaster", "", 3, 1}, ts, t, shops, q, c).ok);         // restocked
    t.money = 0;
    CHECK(!Apply({Op::Buy, "npc_quartermaster", "", 0, 1}, ts, t, shops, q, c).ok);
    CHECK(!Apply({Op::Sell, "npc_quartermaster", "ShadowsilkGland", 0, 1}, ts, t, shops, q, c).ok);
    CHECK(Apply({Op::SellJunk, "npc_quartermaster"}, ts, t, shops, q, c).ok && t.money == 285);
    CHECK(!Apply({Op::Sell, "npc_quartermaster", "SpiderVenom", 0, 1}, ts, t, shops, q, c).ok);
    CHECK(Apply({Op::Buyback, "npc_quartermaster", "", 0, 1}, ts, t, shops, q, c).ok);
    CHECK(t.money == 0 && t.Item("SpiderVenom") == 3 && t.buyback.empty());
    CHECK(!Apply({Op::Buyback, "npc_quartermaster", "", 0, 1}, ts, t, shops, q, c).ok);
    Apply({Op::Consume, "", "HealthVial", 0, 99}, ts, t, shops, q, c);
    CHECK(t.Item("HealthVial") == 0);
    Apply({Op::Consume, "", "HealthVial", 0, -5}, ts, t, shops, q, c);
    CHECK(t.Item("HealthVial") == 0);

    // --- Travel ---------------------------------------------------------------
    Ledger v; Session vs;
    Who f = At(c, "npc_flightmaster");
    Apply({Op::Talk, "npc_flightmaster"}, vs, v, shops, f, c);
    CHECK(!Say("npc_flightmaster", "River Dock", vs, v, shops, f, c).ok);                  // no money
    CHECK(vs.node == "d_flight_root");
    v.money = 1000;
    Result trip = Say("npc_flightmaster", "River Dock", vs, v, shops, f, c);
    CHECK(trip.ok && trip.travel.kind == "flight" && v.money == 950);
    Apply({Op::Talk, "npc_flightmaster"}, vs, v, shops, f, c);
    CHECK(!Say("npc_flightmaster", "Valendor", vs, v, shops, f, c).ok);                    // level gate
    f.level = 2;
    trip = Say("npc_flightmaster", "Valendor", vs, v, shops, f, c);
    CHECK(trip.ok && trip.travel.kind == "portal" && trip.travel.world == "Moonlit_Hill");

    // --- Save format ------------------------------------------------------------
    Ledger back;
    back.Deserialize(l.Serialize());
    CHECK(back.Serialize() == l.Serialize());
    back.Deserialize("money -50\nitem x -3\nquest q 9 1\ngarbage\n");
    CHECK(back.money == 0 && back.items.empty() && back.State("q") == QuestState::Done);
    CHECK(c.HubAt("Sektor_01_SilentPines", -90, 8) && !c.HubAt("Sektor_01_SilentPines", 40, 10));

    // --- Co-op authority ---------------------------------------------------------
    {
        Server srv;
        ServerPlayer a{}, b{}, distant{};
        a.id = 1; b.id = 2; distant.id = 3;
        std::strcpy(a.name, "Ana"); std::strcpy(b.name, "Bo"); std::strcpy(distant.name, "Far");
        const Character* cap = c.FindCharacter("npc_ranger_captain");
        for (ServerPlayer* p : {&a, &b}) p->position = {cap->pos.Ex(), cap->pos.Ey() + 2.0f, cap->pos.Ez()};
        distant.position = {cap->pos.Ex() + 500.0f, 2.0f, 0.0f};
        const std::vector<ServerPlayer*> all = {&a, &b, &distant};

        Update u;
        CHECK(srv.Handle(a, cap->world, Pack({Op::Talk, cap->id}, 1), 0.0, u) && u.node == "d_captain_root");
        CHECK(!srv.Handle(a, cap->world, Pack({Op::Talk, cap->id}, 1), 0.0, u));      // duplicate
        CHECK(srv.ChatCommand(2, "Bo: hello /party x").empty());                       // ordinary chat
        CHECK(srv.Credit(all, 1, {1}, 0, cap->pos.Ex(), cap->pos.Ez()).size() == 1);
        CHECK(!srv.ChatCommand(1, "Ana: /party red").empty());
        srv.ChatCommand(2, "/party red");
        srv.ChatCommand(3, "/party red");
        auto got = srv.Credit(all, 1, {1}, 0, cap->pos.Ex(), cap->pos.Ez());
        CHECK(got.size() == 2);                                                        // far member left out
        CHECK(srv.Credit(all, 1, {1, 3}, 0, cap->pos.Ex(), cap->pos.Ez()).size() == 2);
        srv.ChatCommand(2, "/leave");
        CHECK(srv.Credit(all, 1, {1}, 0, cap->pos.Ex(), cap->pos.Ez()).size() == 1);
        CHECK(srv.Credit(all, 1, {1, 2}, 0, cap->pos.Ex(), cap->pos.Ez()).size() == 2);  // tagger
        srv.savePath = "rpg_ledgers_test.sav";
        srv.LedgerOf("Ana").money = 77;
        CHECK(srv.Save(true));
        Server again;
        again.savePath = srv.savePath;
        again.Load();
        CHECK(again.LedgerOf("Ana").money == 77);
        std::remove("rpg_ledgers_test.sav");
    }

    // --- Everyone in Silent Pines has a body of their own ----------------------
    {
        std::vector<std::string> models;
        for (const auto& [id, n] : c.characters) {
            if (n.world != "Sektor_01_SilentPines") continue;
            CHECK(std::ifstream(n.model, std::ios::binary).good());
            CHECK(n.headHeight > 2.0f && n.headHeight <= n.height);
            CHECK(std::find(models.begin(), models.end(), n.model) == models.end());
            models.push_back(n.model);
        }
        CHECK(models.size() == 7);
    }
    // --- Gathering and area-limited drops --------------------------------------
    {
        CHECK(c.gathers.size() >= 10);
        for (const auto& [id, g] : c.gathers) {
            CHECK(Item(g.item).known && !g.spots.empty() && id.size() + 3 < 40);
            CHECK(Item(g.item).sellPrice > 0);
            // A harvestable is a model in the world, not its inventory icon.
            const EntityDef* look = LightningEntityRegistry::Instance().Find(g.item);
            CHECK(look && !look->mesh.empty() && std::ifstream(look->mesh, std::ios::binary).good());
        }
        const Gather* g = c.FindGather("gather_lumenlotus");
        CHECK(g != nullptr);
        Who w;
        w.world = g->world; w.now = 1000;
        w.ex = g->spots[0].Ex(); w.ey = g->spots[0].Ey(); w.ez = g->spots[0].Ez();
        Ledger bag; PickedSpots picked; int seconds = 0;
        Request r{Op::Gather, g->id};
        CHECK(PickSpot(r, bag, picked, w, c, seconds).ok && bag.Item("LumenLotus") == 1 && seconds == (int)g->respawn);
        CHECK(!PickSpot(r, bag, picked, w, c, seconds).ok && bag.Item("LumenLotus") == 1 && seconds > 0);
        w.now += g->respawn + 1;
        CHECK(PickSpot(r, bag, picked, w, c, seconds).ok && bag.Item("LumenLotus") == 2);
        Who away = w; away.ex += 30; away.now += 1000;
        CHECK(!PickSpot(r, bag, picked, away, c, seconds).ok);
        Who other = w; other.world = "Elsewhere";
        CHECK(!PickSpot(r, bag, picked, other, c, seconds).ok);
        r.index = 99;
        CHECK(!PickSpot(r, bag, picked, w, c, seconds).ok);

        Update u; u.picked = SpotKey(g->id, 2); u.regrow = 90;
        const Update back = Update::Parse(u.Serialize());
        CHECK(back.picked == u.picked && back.regrow == 90);

        const std::string sp = "Sektor_01_SilentPines";
        Ledger cave, open, grove;
        OnKill("Walker", cave, c, Always, sp, 190, 243);
        OnKill("Walker", open, c, Always, sp, 128, 4);
        CHECK(cave.Item("SporeClusters") > 0 && open.Item("SporeClusters") == 0);
        OnKill("Floater", grove, c, Always, sp, -790, -324);
        CHECK(grove.Item("FloraParts") > 0 && grove.Item("MoteOfEssence") > 0);
        Ledger gorge;
        OnKill("Floater", gorge, c, Always, sp, 60, 10);
        CHECK(gorge.Item("FloraParts") == 0 && gorge.Item("MoteOfEssence") > 0);
    }

    printf("%d/%d passed\n", total - failed, total);
    return failed ? 1 : 0;
}
