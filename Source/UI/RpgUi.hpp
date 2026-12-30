#pragma once
// ---------------------------------------------------------------------------
// NPC windows: dialogue, trade, quest log, overhead markers, minimap and the
// interact prompt. Layout numbers come from the "HudElement" defs Hud_Dialogue
// and Hud_Minimap, so they can be changed without a rebuild.
// ---------------------------------------------------------------------------
#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#include "AngelHud.hpp"
#include "MapWindow.hpp"
#include "../Game/Rpg/RpgClient.hpp"

namespace oz {
namespace rpg {
namespace ui {

struct State {
    bool log = false;
    int logRow = 0, sellPage = 0;
    std::string shownNode;
};
inline State g_ui;

inline bool Open() {
    const Game& g = Client();
    return g_ui.log || !g.node.empty() || !g.shop.empty();
}
inline void Close() {
    g_ui.log = false;
    Client().CloseWindows();
}
inline void ToggleLog() { g_ui.log = !g_ui.log; if (g_ui.log) Client().CloseWindows(); }

inline float S() { return std::max(0.8f, angelhud::BaseScale()); }

inline Color MarkerColor(Marker m) {
    switch (m) {
        case Marker::Available:  return {255, 205, 60, 255};     // gold !
        case Marker::Ready:      return {255, 205, 60, 255};     // gold ?
        case Marker::InProgress: return {190, 200, 215, 255};    // silver ?
        case Marker::Vendor:     return {120, 225, 140, 255};
        case Marker::Flight:     return {110, 200, 255, 255};
        default:                 return {0, 0, 0, 0};
    }
}
inline const char* MarkerGlyph(Marker m) {
    switch (m) {
        case Marker::Available:  return "!";
        case Marker::Ready:
        case Marker::InProgress: return "?";
        case Marker::Vendor:     return "$";
        case Marker::Flight:     return ">";
        default:                 return "";
    }
}
inline void Outlined(const char* t, float cx, float y, int size, Color c) {
    const float x = cx - MeasureText(t, size) / 2.0f;
    for (int dx = -2; dx <= 2; dx += 2)
        for (int dy = -2; dy <= 2; dy += 2) DrawText(t, (int)x + dx, (int)y + dy, size, {10, 8, 14, c.a});
    DrawText(t, (int)x, (int)y, size, c);
}
// Draw `text` wrapped to `width`; returns the height used.
inline float Wrapped(const std::string& text, float x, float y, float width, int size, Color c) {
    std::istringstream words(text);
    std::string word, line;
    float used = 0;
    auto flush = [&] {
        DrawText(line.c_str(), (int)x, (int)(y + used), size, c);
        used += size * 1.35f;
        line.clear();
    };
    while (words >> word) {
        const std::string next = line.empty() ? word : line + " " + word;
        if (!line.empty() && MeasureText(next.c_str(), size) > width) { flush(); line = word; }
        else line = next;
    }
    if (!line.empty()) flush();
    return used;
}
inline bool Btn(Rectangle r, const std::string& label, int size, bool enabled = true) {
    const bool hover = enabled && angelhud::PointerFree() && CheckCollisionPointRec(GetMousePosition(), r);
    DrawRectangleRec(r, hover ? angelsui::kBtnHover : angelsui::kBtnNormal);
    DrawRectangleLinesEx(r, 1, hover ? angelsui::kEdge : angelsui::kBorder);
    angelsui::TextFit(label, r.x + 8, r.y + (r.height - size) / 2, size, r.width - 16,
                      enabled ? (hover ? angelsui::kText : angelsui::kTextSoft) : angelsui::kTextDim);
    return hover && angelhud::Clicked(r);
}
inline Texture2D Icon(const std::string& item) {
    const EntityDef* d = LightningEntityRegistry::Instance().Find(item);
    if (!d) return Texture2D{};
    std::string path = Str(*d, "item_icon");
    if (path.empty()) path = d->icon;
    return angelhud::Tex(path.c_str());
}
inline void ItemRow(Rectangle r, const std::string& item) {
    DrawRectangleRec(r, angelsui::kTrack);
    const Texture2D t = Icon(item);
    if (t.id > 0)
        DrawTexturePro(t, {0, 0, (float)t.width, (float)t.height}, {r.x + 2, r.y + 2, r.height - 4, r.height - 4},
                       {0, 0}, 0, WHITE);
}

// --- world-space: names, markers, greeting bubbles -----------------------------
inline void DrawOverheads(const Camera3D& cam) {
    Game& g = Client();
    const Vector3 fwd = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
    const float s = S();
    for (auto& n : g.npcs.all) {
        const Vector3 head = {n->pos.x, n->pos.y + n->def.headHeight + 0.55f, n->pos.z};
        const Vector3 to = Vector3Subtract(head, cam.position);
        const float dist = Vector3Length(to);
        if (dist > 90.0f || Vector3DotProduct(to, fwd) <= 0.0f) continue;
        const Vector2 p = GetWorldToScreen(head, cam);
        const Marker m = MarkerFor(n->def, g.ledger, g.who, Data());
        if (m != Marker::None) {
            const int size = (int)(std::clamp(520.0f / std::max(dist, 8.0f), 18.0f, 46.0f) * s);
            const float bob = std::sin((float)GetTime() * 3.0f) * 3.0f;
            Outlined(MarkerGlyph(m), p.x, p.y - size - 22 * s + bob, size, MarkerColor(m));
        }
        if (dist < 35.0f) {
            Outlined(n->def.name.c_str(), p.x, p.y - 20 * s, (int)(14 * s), {235, 240, 250, 255});
            if (dist < 18.0f && !n->def.title.empty())
                Outlined(n->def.title.c_str(), p.x, p.y - 5 * s, (int)(11 * s), {175, 190, 210, 255});
        }
        if (n->bubble > 0.0f && dist < 30.0f && !Open()) {
            const int fs = (int)(13 * s);
            const float w = MeasureText(n->def.greeting.c_str(), fs) + 20.0f;
            const Rectangle r = {p.x - w / 2, p.y + 14 * s, w, fs + 12.0f};
            DrawRectangleRec(r, {12, 16, 28, 210});
            DrawRectangleLinesEx(r, 1, angelsui::kBorder);
            DrawText(n->def.greeting.c_str(), (int)r.x + 10, (int)r.y + 6, fs, angelsui::kText);
        }
    }
}

inline void DrawPrompt() {
    Game& g = Client();
    if (Open()) return;
    const Vector3 feet = {g.who.ex, g.who.ey, g.who.ez};
    const NpcPawn* n = g.npcs.Nearest(feet);
    const GatherSpot* herb = n ? nullptr : g.herbs.Nearest(feet, g.picked, g.who.now);
    if (!n && !herb) return;
    const std::string text = "[" + std::string(Keybinds::KeyName(Keybinds::Key(GameAction::Interact))) + "]  " +
                             (n ? "Talk to " + n->def.name : "Gather " + Item(herb->item).title);
    Outlined(text.c_str(), GetScreenWidth() / 2.0f, GetScreenHeight() * 0.62f, (int)(18 * S()), angelsui::kText);
}

// --- minimap: heading-up radar with quest givers and flight masters --------------
// Screen width the minimap takes at the top right, so other corner boxes can step aside.
inline int MinimapFootprint() {
    namespace hd = angelhud::defs;
    const EntityDef* d = hd::Find("Hud_Minimap");
    if (hd::Num(d, "visible", 1) == 0) return 0;
    return (int)((hd::Num(d, "radius", 86) * 2 + hd::Num(d, "margin_right", 18)) * S());
}

inline void DrawMinimap(const Camera3D& cam) {
    Game& g = Client();
    namespace hd = angelhud::defs;
    const EntityDef* d = hd::Find("Hud_Minimap");
    if (hd::Num(d, "visible", 1) == 0) return;
    const float s = S();
    const float radius = hd::Num(d, "radius", 86) * s;
    const float face = radius * hd::Num(d, "face", 0.875f);        // inside the bezel
    const float range = hd::Num(d, "range", 80);
    const Vector2 c = {GetScreenWidth() - radius - hd::Num(d, "margin_right", 18) * s,
                       hd::Num(d, "margin_top", 18) * s + radius};
    float fx = cam.target.x - cam.position.x, fz = cam.target.z - cam.position.z;
    const float fl = std::sqrt(fx * fx + fz * fz);
    if (fl > 1e-4f) { fx /= fl; fz /= fl; } else { fx = 0; fz = 1; }
    // Heading up: forward is -y on screen, the camera's right is +x.
    auto turn = [&](float dx, float dz) {
        return Vector2{dx * -fz + dz * fx, -(dx * fx + dz * fz)};
    };
    auto toMap = [&](float x, float z) {
        return Vector2Scale(turn(x - g.who.ex, z - g.who.ez), face / range);
    };
    auto dot = [&](Vector2 p, float r, Color col) {
        DrawCircleV(Vector2Add(c, p), r + 1.5f * s, {8, 13, 24, 230});
        DrawCircleV(Vector2Add(c, p), r, col);
    };

    const Rectangle dial = {c.x - radius, c.y - radius, radius * 2, radius * 2};
    if (!angelhud::Img(hd::Str(d, "art", "ui_minimap").c_str(), dial)) {
        DrawCircleV(c, radius, {14, 22, 38, 225});
        DrawCircleLinesV(c, radius, angelsui::kEdge);
    }
    for (const Hub& h : Data().hubs) {
        if (h.world != g.who.world) continue;
        const Vector2 p = toMap(h.pos.Ex(), h.pos.Ez());
        const float r = h.radius / range * face;
        if (Vector2Length(p) + r < face) DrawCircleLinesV(Vector2Add(c, p), r, {110, 225, 160, 170});
    }
    for (const GatherSpot& h : g.herbs.all) {
        const Vector2 p = toMap(h.pos.x, h.pos.z);
        if (Vector2Length(p) < face - 6 && GatherField::Grown(h, g.picked, g.who.now))
            dot(p, 2.5f * s, {110, 232, 135, 255});
    }
    for (auto& n : g.npcs.all) {
        const Marker m = MarkerFor(n->def, g.ledger, g.who, Data());
        Vector2 p = toMap(n->pos.x, n->pos.z);
        const float len = Vector2Length(p);
        const bool pin = m == Marker::Available || m == Marker::Ready || m == Marker::Flight;
        if (len > face - 10) {
            if (!pin) continue;                 // only quests and flights ride the rim
            p = Vector2Scale(p, (face - 10) / len);
        }
        if (m == Marker::None) dot(p, 3 * s, {255, 205, 90, 255});
        else Outlined(MarkerGlyph(m), c.x + p.x, c.y + p.y - 8 * s, (int)(16 * s), MarkerColor(m));
    }
    // North is -y of OZONE, i.e. +z here; the letter rides the bezel.
    const Vector2 north = Vector2Scale(turn(0.0f, 1.0f), radius - 13 * s);
    DrawCircleV(Vector2Add(c, north), 9 * s, {14, 22, 40, 255});
    DrawCircleLinesV(Vector2Add(c, north), 9 * s, angelsui::kEdge);
    Outlined("N", c.x + north.x, c.y + north.y - 6 * s, (int)(12 * s), angelsui::kText);
    // The player: a pale blue arrowhead, always pointing up.
    const Vector2 tip = {c.x, c.y - 10 * s}, lw = {c.x - 7 * s, c.y + 8 * s}, rw = {c.x + 7 * s, c.y + 8 * s},
                  notch = {c.x, c.y + 3 * s};
    DrawTriangle(tip, lw, notch, {125, 205, 255, 255});
    DrawTriangle(tip, notch, rw, {170, 225, 255, 255});

    // Name plate and position under the dial.
    const Hub* hub = Data().HubAt(g.who.world, g.who.ex, g.who.ez);
    std::string where = hub ? hub->title : angelsui::PrettyName(g.who.world);
    const int fs = std::max(9, (int)(11 * s));
    const Rectangle plate = {c.x - radius * 0.92f, c.y + radius + 4 * s, radius * 1.84f, 22 * s};
    angelhud::Box("button_default", plate);
    angelsui::TextFit(where, plate.x + std::max(8.0f, (plate.width - MeasureText(where.c_str(), fs)) / 2),
                      plate.y + (plate.height - fs) / 2, fs, plate.width - 16,
                      hub ? Color{150, 235, 185, 255} : angelsui::kText);
    Outlined(TextFormat("X %.0f   Y %.0f", g.who.ex, g.who.ez), c.x, plate.y + plate.height + 4 * s, fs,
             angelsui::kTextDim);
}

// The same icons for the big region map (M).
inline void FillMapPins() {
    Game& g = Client();
    oz::mapwin::g_pins.clear();
    for (auto& n : g.npcs.all) {
        const Marker m = MarkerFor(n->def, g.ledger, g.who, Data());
        if (m != Marker::None && m != Marker::Vendor)
            oz::mapwin::g_pins.push_back({n->pos.x, n->pos.z, MarkerGlyph(m), MarkerColor(m)});
    }
}

// --- dialogue -------------------------------------------------------------------
inline void DrawDialogue() {
    Game& g = Client();
    const Node* node = Data().FindNode(g.node);
    const NpcPawn* npc = g.npcs.Find(g.session.npc);
    if (!node) return;
    const EntityDef* d = angelhud::defs::Find("Hud_Dialogue");
    const float s = S();
    const float W = std::min(angelhud::defs::Num(d, "width", 640) * s, GetScreenWidth() - 20.0f);
    const std::vector<int> choices = Visible(*node, g.ledger, g.who, Data());
    const float row = angelhud::defs::Num(d, "row_height", 26) * s;
    const float H = (112 + 8) * s + (float)std::max<size_t>(1, choices.size()) * (row + 4);
    const Rectangle win = {(GetScreenWidth() - W) / 2,
                           GetScreenHeight() - H - angelhud::defs::Num(d, "margin_bottom", 120) * s, W, H};
    angelhud::Window(win, 30 * s);
    angelhud::Claim(win);
    DrawText(npc ? npc->def.name.c_str() : "", (int)(win.x + 24 * s), (int)(win.y + 8 * s), (int)(16 * s), angelsui::kText);
    if (g_ui.shownNode != node->id) {
        g_ui.shownNode = node->id;
        if (!node->voice.empty() && g.sound) g.sound(node->voice);
    }
    Wrapped(node->text, win.x + 24 * s, win.y + 40 * s, W - 48 * s, (int)(14 * s), angelsui::kText);
    float y = win.y + 108 * s;
    int number = 0;
    for (int i : choices) {
        const Choice& ch = node->choices[(size_t)i];
        const int k = ++number;
        const bool key = k <= 9 && IsKeyPressed(KEY_ONE + k - 1);
        if (Btn({win.x + 20 * s, y, W - 40 * s, row}, std::to_string(k) + ".  " + ch.text, (int)(13 * s)) || key) {
            g.Ask({Op::Choose, g.session.npc.empty() ? "" : g.session.npc, "", i, 1});
            break;
        }
        y += row + 4;
    }
}

// --- trade ----------------------------------------------------------------------
inline void DrawShop() {
    Game& g = Client();
    const Catalog* k = Data().FindCatalog(g.shop);
    if (!k) return;
    const float s = S() * std::min(1.0f, GetScreenHeight() / 720.0f);
    const float W = 700 * s, H = 470 * s;
    const Rectangle win = {(GetScreenWidth() - W) / 2, (GetScreenHeight() - H) / 2, W, H};
    angelhud::Window(win, 34 * s);
    angelhud::Claim(win);
    const int fs = (int)(12 * s);
    DrawText(k->title.c_str(), (int)(win.x + 24 * s), (int)(win.y + 10 * s), (int)(16 * s), angelsui::kText);
    const std::string money = "Purse: " + Money(g.ledger.money);
    DrawText(money.c_str(), (int)(win.x + W - 60 * s - MeasureText(money.c_str(), fs)), (int)(win.y + 12 * s), fs,
             {255, 215, 120, 255});
    if (Btn({win.x + W - 44 * s, win.y + 8 * s, 24 * s, 22 * s}, "X", fs)) { Close(); return; }

    const std::string npc = g.session.npc;
    const std::vector<std::string> left = Split(g.stock, ',');
    const float colW = (W - 52 * s) / 2, row = 34 * s;
    float y = win.y + 46 * s;
    DrawText("FOR SALE", (int)(win.x + 20 * s), (int)y, fs, angelsui::kEdge);
    y += 18 * s;
    for (int i = 0; i < (int)k->entries.size() && i < 9; i++) {
        const StockEntry& e = k->entries[(size_t)i];
        const ItemInfo info = Item(e.item);
        const Rectangle r = {win.x + 20 * s, y, colW, row - 3};
        ItemRow(r, e.item);
        const int have = i < (int)left.size() ? ToInt(left[(size_t)i], -1) : e.stock;
        std::string sub = Money(e.price);
        if (have >= 0) sub += "   " + std::to_string(have) + " left";
        if (g.who.level < e.level) sub += "   needs level " + std::to_string(e.level);
        angelsui::TextFit(info.title, r.x + row + 4, r.y + 3 * s, fs, colW - row - 70 * s, angelsui::kText);
        angelsui::TextFit(sub, r.x + row + 4, r.y + 17 * s, (int)(10 * s), colW - row - 70 * s, angelsui::kTextDim);
        const bool can = g.ledger.money >= e.price && have != 0 && g.who.level >= e.level;
        if (Btn({r.x + colW - 58 * s, r.y + 5 * s, 52 * s, 21 * s}, "Buy", fs, can)) g.Ask({Op::Buy, npc, "", i, 1});
        y += row;
    }

    const float x = win.x + 32 * s + colW;
    y = win.y + 46 * s;
    DrawText("SELL FROM YOUR BAG", (int)x, (int)y, fs, angelsui::kEdge);
    if (Btn({x + colW - 92 * s, y - 4 * s, 92 * s, 19 * s}, "Sell junk", fs)) g.Ask({Op::SellJunk, npc});
    y += 18 * s;
    std::vector<std::pair<std::string, int>> mine;
    for (const auto& [name, count] : g.ledger.items)
        if (SellPrice(*k, name) > 0) mine.push_back({name, count});
    const int pages = std::max(1, (int)(mine.size() + 4) / 5);
    g_ui.sellPage = std::min(g_ui.sellPage, pages - 1);
    for (int i = g_ui.sellPage * 5; i < (int)mine.size() && i < g_ui.sellPage * 5 + 5; i++) {
        const Rectangle r = {x, y, colW, row - 3};
        ItemRow(r, mine[(size_t)i].first);
        angelsui::TextFit(Item(mine[(size_t)i].first).title + " x" + std::to_string(mine[(size_t)i].second),
                          r.x + row + 4, r.y + 3 * s, fs, colW - row - 70 * s, angelsui::kText);
        DrawText(Money(SellPrice(*k, mine[(size_t)i].first)).c_str(), (int)(r.x + row + 4), (int)(r.y + 17 * s),
                 (int)(10 * s), angelsui::kTextDim);
        if (Btn({r.x + colW - 58 * s, r.y + 5 * s, 52 * s, 21 * s}, "Sell", fs))
            g.Ask({Op::Sell, npc, mine[(size_t)i].first, 0, 1});
        y += row;
    }
    if (mine.empty()) DrawText("Nothing they would buy.", (int)x, (int)y + 4, fs, angelsui::kTextDim);
    if (pages > 1 && Btn({x, win.y + 236 * s, 80 * s, 20 * s}, TextFormat("Page %d/%d", g_ui.sellPage + 1, pages), fs))
        g_ui.sellPage = (g_ui.sellPage + 1) % pages;

    y = win.y + 268 * s;
    DrawText("BUY BACK", (int)x, (int)y, fs, angelsui::kEdge);
    y += 16 * s;
    for (int i = 0; i < (int)g.ledger.buyback.size() && i < 6; i++) {
        const Sold& sold = g.ledger.buyback[(size_t)i];
        const std::string label = Item(sold.item).title + " x" + std::to_string(sold.count) + "  -  " +
                                  Money(sold.price * sold.count);
        if (Btn({x, y, colW, 24 * s}, label, fs, g.ledger.money >= sold.price * sold.count))
            g.Ask({Op::Buyback, npc, "", i, 1});
        y += 27 * s;
    }
}

// --- quest log --------------------------------------------------------------------
inline void DrawQuestLog() {
    Game& g = Client();
    if (!g_ui.log) return;
    const float s = S() * std::min(1.0f, GetScreenHeight() / 720.0f);
    const float W = 660 * s, H = 420 * s;
    const Rectangle win = {(GetScreenWidth() - W) / 2, (GetScreenHeight() - H) / 2, W, H};
    angelhud::Window(win, 34 * s);
    angelhud::Claim(win);
    const int fs = (int)(12 * s);
    DrawText("Quest Log", (int)(win.x + 24 * s), (int)(win.y + 10 * s), (int)(16 * s), angelsui::kText);
    const std::string money = Money(g.ledger.money);
    DrawText(money.c_str(), (int)(win.x + W - 60 * s - MeasureText(money.c_str(), fs)), (int)(win.y + 12 * s), fs,
             {255, 215, 120, 255});
    if (Btn({win.x + W - 44 * s, win.y + 8 * s, 24 * s, 22 * s}, "X", fs)) { g_ui.log = false; return; }

    std::vector<const Quest*> active;
    int done = 0;
    for (const auto& [id, q] : Data().quests) {
        if (g.ledger.State(id) == QuestState::Active) active.push_back(&q);
        if (g.ledger.State(id) == QuestState::Done) done++;
    }
    float y = win.y + 48 * s;
    if (active.empty())
        DrawText("No active quests. Look for a gold ! over someone's head.", (int)(win.x + 24 * s), (int)y, fs, angelsui::kTextDim);
    g_ui.logRow = std::clamp(g_ui.logRow, 0, std::max(0, (int)active.size() - 1));
    for (int i = 0; i < (int)active.size(); i++) {
        const std::string label = (Ready(g.ledger, *active[(size_t)i]) ? "[?] " : "") + active[(size_t)i]->title;
        if (Btn({win.x + 20 * s, y, 220 * s, 26 * s}, label, fs)) g_ui.logRow = i;
        if (i == g_ui.logRow) DrawRectangle((int)(win.x + 14 * s), (int)y, (int)(3 * s), (int)(26 * s), angelsui::kEdge);
        y += 30 * s;
    }
    DrawText(TextFormat("Completed: %d", done), (int)(win.x + 24 * s), (int)(win.y + H - 34 * s), fs, angelsui::kTextDim);
    if (active.empty()) return;
    const Quest& q = *active[(size_t)g_ui.logRow];
    const float x = win.x + 262 * s, w = W - 286 * s;
    y = win.y + 48 * s;
    DrawText(q.title.c_str(), (int)x, (int)y, (int)(16 * s), {255, 220, 140, 255});
    y += 24 * s;
    y += Wrapped(q.description, x, y, w, fs, angelsui::kText) + 10 * s;
    for (size_t i = 0; i < q.goals.size(); i++) {
        const int have = GoalHave(g.ledger, q, i);
        DrawText(TextFormat("%s  %d/%d", q.goals[i].text.c_str(), have, q.goals[i].count), (int)x, (int)y, fs,
                 have >= q.goals[i].count ? Color{150, 230, 160, 255} : angelsui::kTextSoft);
        y += 18 * s;
    }
    const Character* to = Data().FindCharacter(q.turnin);
    if (to) {
        std::string where = "Return to " + to->name;
        if (const Hub* h = Data().HubAt(to->world, to->pos.Ex(), to->pos.Ez())) where += ", " + h->title;
        DrawText(where.c_str(), (int)x, (int)(y + 6 * s), fs, angelsui::kTextDim);
        y += 30 * s;
    }
    std::string reward = "Reward: " + std::to_string(q.xp) + " XP, " + Money(q.money);
    for (const auto& it : q.rewards) reward += ", " + std::to_string(it.count) + "x " + Item(it.item).title;
    Wrapped(reward, x, y, w, fs, {255, 215, 120, 255});
    if (Btn({win.x + W - 130 * s, win.y + H - 40 * s, 106 * s, 24 * s}, "Abandon", fs)) g.Ask({Op::Abandon, "", q.id});
}

// Tracker lines under the vitals: the first three active quests.
inline float DrawTracker(float x, float y, float s) {
    Game& g = Client();
    int shown = 0;
    for (const auto& [id, q] : Data().quests) {
        if (g.ledger.State(id) != QuestState::Active || shown >= 3) continue;
        if (shown++ == 0) {
            DrawText("QUESTS", (int)x, (int)y, (int)(14 * s), {255, 220, 140, 255});
            y += 20 * s;
        }
        const bool ready = Ready(g.ledger, q);
        DrawText(q.title.c_str(), (int)x, (int)y, (int)(13 * s), ready ? Color{150, 230, 160, 255} : angelsui::kText);
        y += 16 * s;
        for (size_t i = 0; i < q.goals.size(); i++) {
            DrawText(TextFormat("  %s  %d/%d", q.goals[i].text.c_str(), GoalHave(g.ledger, q, i), q.goals[i].count),
                     (int)x, (int)y, (int)(12 * s), ready ? Color{150, 230, 160, 255} : angelsui::kTextDim);
            y += 15 * s;
        }
    }
    return y;
}

inline void DrawWindows() {
    Game& g = Client();
    if (!g.shop.empty()) DrawShop();
    else if (!g.node.empty()) DrawDialogue();
    DrawQuestLog();
}

} // namespace ui
} // namespace rpg
} // namespace oz
