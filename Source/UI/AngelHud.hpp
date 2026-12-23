#pragma once
// ============================================================================
// UI/AngelHud.hpp - the textured HUD layer: art loading, scaling, free-cursor
// mode (hold Left Alt), mini chat, utility bar and group frames.
//
// Header-only (no Makefile entry). Client side only.
// ============================================================================
#include "raylib.h"
#include "rlgl.h"
#include "HudDefs.hpp"
#include "HudLayout.hpp"
#include "../GameplayFlags.hpp"
#include "../Input/Keybinds.hpp"
#include "../Menu/MenuStyle.hpp"
#include "../Package/PackageAssetLoader.hpp"
#include <cmath>
#include <deque>
#include <map>
#include <string>
#include <vector>

namespace angelhud {

// --- Art ---------------------------------------------------------------------
inline std::map<std::string, Texture2D>& TexCache() {
    static std::map<std::string, Texture2D> cache;
    return cache;
}
inline Texture2D Tex(const char* name) {
    auto& cache = TexCache();
    auto it = cache.find(name);
    if (it != cache.end()) return it->second;
    if (name[0] == '\0') return Texture2D{};
    // A bare name is a piece of the engine UI set; a path is used as written.
    const std::string path = std::string(name).find('/') != std::string::npos
        ? std::string(name) : std::string("GameData/Tex/Engine/UI/") + name + ".png";
    Texture2D t = LoadTextureWithFallback(path.c_str());
    if (t.id > 0) {
        GenTextureMipmaps(&t);
        SetTextureFilter(t, TEXTURE_FILTER_TRILINEAR);
        SetTextureWrap(t, TEXTURE_WRAP_CLAMP);
    } else {
        TraceLog(LOG_WARNING, "HUD: missing UI art '%s' (run build-data.ps1?)", name);
    }
    return cache.emplace(name, t).first->second;
}

// Stretch a piece into `dst`. Returns false when the art is missing.
inline bool Img(const char* name, Rectangle dst, Color tint = WHITE) {
    const Texture2D t = Tex(name);
    if (t.id == 0) return false;
    DrawTexturePro(t, {0, 0, (float)t.width, (float)t.height}, dst, {0, 0}, 0.0f, tint);
    return true;
}

// Nine-patch with borders in source pixels, drawn at `k` screen pixels per source
// pixel. Falls back to a flat panel when the art is missing.
inline void Slice(const char* name, Rectangle dst, int l, int t, int r, int b, float k,
                  Color tint = WHITE) {
    const Texture2D tex = Tex(name);
    if (tex.id == 0 || k <= 0.0f) {
        DrawRectangleRec(dst, angelsui::kPanelBg);
        DrawRectangleLinesEx(dst, 1, angelsui::kBorder);
        return;
    }
    const NPatchInfo info = {{0, 0, (float)tex.width, (float)tex.height}, l, t, r, b, NPATCH_NINE_PATCH};
    rlPushMatrix();
    rlTranslatef(dst.x, dst.y, 0.0f);
    rlScalef(k, k, 1.0f);
    DrawTextureNPatch(tex, info, {0, 0, dst.width / k, dst.height / k}, {0, 0}, 0.0f, tint);
    rlPopMatrix();
}

// Menu window chrome. `titleH` is the on-screen height of the title strip.
inline void Window(Rectangle r, float titleH) {
    DrawRectangleRec({r.x + 6, r.y + 8, r.width, r.height}, (Color){0, 0, 0, 90});
    const EntityDef* d = defs::Find("Hud_Panels");
    const float top = defs::Num(d, "slice_top", 59);
    Slice(defs::Str(d, "art", "ui_window_blank").c_str(), r, (int)defs::Num(d, "slice_left", 41), (int)top,
          (int)defs::Num(d, "slice_right", 41), (int)defs::Num(d, "slice_bottom", 50), titleH / top);
}
// A slot / row / card background.
// `name` is a theme key such as "slot_normal"; "Hud_Theme" may point it at other art.
inline void Box(const char* name, Rectangle r, Color tint = WHITE) {
    const EntityDef* d = defs::Find("Hud_Theme");
    const float corner = defs::Num(d, "box_corner", 14);
    const float k = fminf(1.0f, fminf(r.width, r.height) / defs::Num(d, "box_full_size", 80));
    const std::string art = defs::Str(d, name, (std::string("ui_") + name).c_str());
    const int c = (int)corner;
    Slice(art.c_str(), r, c, c, c, c, k, tint);
}

// A frame with a fill inside it: `fill` is the fill window in the frame's own
// normalised coordinates, `value` is 0..1.
inline void ArtBar(const char* empty, const char* full, Rectangle dst, Rectangle fill, float value,
                   Color fallback) {
    value = fminf(1.0f, fmaxf(0.0f, value));
    const Rectangle f = {dst.x + fill.x * dst.width, dst.y + fill.y * dst.height,
                         fill.width * dst.width, fill.height * dst.height};
    if (!Img(empty, dst)) {
        angelsui::Bar(f, value, 1.0f, fallback, angelsui::kTrack);
        return;
    }
    const Texture2D t = Tex(full);
    if (t.id > 0 && value > 0.0f)
        DrawTexturePro(t, {0, 0, t.width * value, (float)t.height},
                       {f.x, f.y, f.width * value, f.height}, {0, 0}, 0.0f, WHITE);
}

// --- Frame state -------------------------------------------------------------
struct State {
    bool freeHeld = false;       // free-cursor key held during gameplay
    bool altRaw = false;         // the same key, also while a panel is open
    bool chatFocus = false;      // typing in the chat box
    bool fireLatch = false;      // swallow mouse buttons still held after recapture
    bool cursorWasHidden = true;
    int skipLook = 0;            // frames of mouse delta to ignore after recapture
    bool saveWanted = false;
    bool layoutDirty = false;
    std::vector<Rectangle> hit, hitPrev;   // HUD rects under the pointer
};
inline State g_state;

inline void Claim(Rectangle r) { g_state.hit.push_back(r); }
inline bool PointerOverUi() {
    const Vector2 m = GetMousePosition();
    for (const auto& r : g_state.hitPrev)
        if (CheckCollisionPointRec(m, r)) return true;
    return false;
}
// The pointer is usable for clicking HUD widgets.
inline bool PointerFree() { return !IsCursorHidden(); }
inline bool Clicked(Rectangle r) {
    return PointerFree() && CheckCollisionPointRec(GetMousePosition(), r) &&
           IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
}

// Window height factor times the user's UI scale.
inline float BaseScale() {
    const float k = fminf(1.6f, fmaxf(0.75f, GetScreenHeight() / 900.0f));
    return k * fminf(2.0f, fmaxf(0.5f, g_hudScale));
}
// The def behind each resizable element.
inline const EntityDef* ElementDef(Element e) {
    static const char* const k[EL_COUNT] = {"Hud_Vitals", "Hud_ActionBar", "Hud_Weapon", "Hud_Chat",
                                            "Hud_Utility", "Hud_Group", "Hud_Panels"};
    return defs::Find(k[e]);
}
inline float ClampScale(Element e, float v) {
    const float lo = fmaxf(kScaleMin, defs::Num(ElementDef(e), "scale_min", kScaleMin));
    const float hi = fminf(kScaleMax, defs::Num(ElementDef(e), "scale_max", kScaleMax));
    return fminf(fmaxf(v, lo), fmaxf(lo, hi));
}
inline bool Visible(Element e) { return defs::Num(ElementDef(e), "visible", 1) != 0; }
inline float Scale(Element e) { return BaseScale() * ClampScale(e, g_layout.scale[e]); }

// Alt + wheel over an element resizes it. Call once per element per frame.
inline void Resizable(Element e, Rectangle r) {
    Claim(r);
    if (!g_state.altRaw || !CheckCollisionPointRec(GetMousePosition(), r)) return;
    const float wheel = GetMouseWheelMove();
    if (wheel == 0.0f) return;
    const float step = defs::Num(ElementDef(e), "scale_step", 0.05f);
    g_layout.scale[e] = ClampScale(e, ClampScale(e, g_layout.scale[e]) + (wheel > 0 ? step : -step));
    g_state.layoutDirty = true;
}

// --- Chat ---------------------------------------------------------------------
struct Line { std::string text; Color color; };
struct Chat {
    std::deque<Line> global, log;
    int tab = 0;                 // 0 GLOBAL, 3 LOG (AREA / GROUP have no server support)
    std::string input;
    bool swallow = false;        // ignore the opening key's auto-repeat until released
    int scroll = 0;
    void (*send)(const std::string&) = nullptr;
};
inline Chat g_chat;

inline void Push(std::deque<Line>& q, std::string text, Color c) {
    while (!text.empty() && (text.back() == '/' || text.back() == '|' || text.back() == ' ')) text.pop_back();
    if (text.empty()) return;
    q.push_back({text, c});
    if (q.size() > 100) q.pop_front();
}
inline void PushLog(const std::string& s) { Push(g_chat.log, s, {225, 214, 170, 255}); }
inline void PushChat(const std::string& s) { Push(g_chat.global, s, {214, 228, 246, 255}); }

inline void FocusChat() {
    if (!g_layout.showChat) { g_layout.showChat = true; g_state.layoutDirty = true; }
    if (g_chat.tab == 3) g_chat.tab = 0;
    g_state.chatFocus = true;
    Keybinds::g_suppressed = true;
    const int key = Keybinds::Key(GameAction::Chat);
    g_chat.swallow = key < Keybinds::kMouseBase && IsKeyDown(key);
    while (GetCharPressed() > 0) {}
}
inline void BlurChat() {
    g_state.chatFocus = false;
    Keybinds::g_suppressed = false;
}

// Menu and HUD colours come from "Hud_Theme".
inline void ApplyTheme() {
    static uint32_t revision = 0;
    const uint32_t now = LightningEntityRegistry::Instance().Revision();
    if (now == revision) return;
    revision = now;
    const EntityDef* d = defs::Find("Hud_Theme");
    auto set = [&](const char* key, Color& c) { c = defs::Rgb(d, key, c); };
    set("panel_bg", angelsui::kPanelBg);       set("title_bar", angelsui::kTitleBar);
    set("border", angelsui::kBorder);          set("border_dim", angelsui::kBorderDim);
    set("button", angelsui::kBtnNormal);       set("button_hover", angelsui::kBtnHover);
    set("button_active", angelsui::kBtnActive); set("track", angelsui::kTrack);
    set("text", angelsui::kText);              set("text_dim", angelsui::kTextDim);
    set("text_soft", angelsui::kTextSoft);     set("edge", angelsui::kEdge);
}

// Called once per gameplay frame, before any input is consumed.
// `panelOpen`: a modal UI (inventory, pause, console, ...) owns the mouse.
inline void BeginFrame(bool panelOpen) {
    ApplyTheme();
    g_state.hitPrev.swap(g_state.hit);
    g_state.hit.clear();
    g_logSink = &PushLog;
    if (panelOpen && g_state.chatFocus) BlurChat();
    Keybinds::g_suppressed = g_state.chatFocus;

    const bool focused = IsWindowFocused();
    g_state.altRaw = focused && Keybinds::Down(GameAction::FreeCursor);
    g_state.freeHeld = g_state.altRaw && !panelOpen;

    if (!panelOpen && !g_state.chatFocus) {
        if (Keybinds::Pressed(GameAction::Chat)) FocusChat();
        if (Keybinds::Pressed(GameAction::ToggleGroup)) {
            g_layout.showGroup = !g_layout.showGroup;
            g_state.layoutDirty = true;
        }
    }
    if (g_state.altRaw) {   // Alt + / - / 0 : resize everything
        float step = 0.0f;
        if (IsKeyPressed(KEY_EQUAL) || IsKeyPressed(KEY_KP_ADD)) step = 0.05f;
        if (IsKeyPressed(KEY_MINUS) || IsKeyPressed(KEY_KP_SUBTRACT)) step = -0.05f;
        if (step != 0.0f) {
            g_hudScale = fminf(2.0f, fmaxf(0.75f, g_hudScale + step));
            g_state.layoutDirty = true;
        }
        if (IsKeyPressed(KEY_ZERO)) {
            for (float& s : g_layout.scale) s = 1.0f;
            g_hudScale = 1.0f;
            g_state.layoutDirty = true;
        }
    } else if (g_state.layoutDirty) {
        g_state.layoutDirty = false;
        g_state.saveWanted = true;
    }
}
inline bool ConsumeSaveRequest() {
    const bool w = g_state.saveWanted;
    g_state.saveWanted = false;
    return w;
}

// Single place that decides who owns the mouse. Run after all panel toggles.
inline void SyncCursor(bool panelOpen) {
    const bool wantFree = panelOpen || g_state.freeHeld || g_state.chatFocus;
    if (wantFree && IsCursorHidden()) EnableCursor();
    else if (!wantFree && !IsCursorHidden()) DisableCursor();

    const bool hidden = IsCursorHidden();
    if (hidden && !g_state.cursorWasHidden) {
        g_state.skipLook = 3;      // recentring the pointer must not turn the camera
        g_state.fireLatch = true;  // nor a held button fire
    }
    g_state.cursorWasHidden = hidden;
    if (g_state.fireLatch && !IsMouseButtonDown(MOUSE_BUTTON_LEFT) && !IsMouseButtonDown(MOUSE_BUTTON_RIGHT))
        g_state.fireLatch = false;
}
// Mouse-look is frozen while the pointer is free.
inline bool LookFrozen() {
    if (g_state.freeHeld || g_state.chatFocus) return true;
    if (g_state.skipLook > 0) { g_state.skipLook--; return true; }
    return false;
}
// Weapon / spell / hotbar input must not react.
inline bool GameInputBlocked() { return g_state.freeHeld || g_state.chatFocus || g_state.fireLatch; }

// Leaving the game: forget transient state.
inline void Reset() {
    BlurChat();
    g_state = State{};
    g_chatWidgetActive = false;
}

// --- Mini chat ------------------------------------------------------------------
// Bottom-left, its bottom edge at `bottom`. Returns its top edge.
inline float DrawChat(float left, float bottom, float maxW) {
    const EntityDef* d = ElementDef(EL_CHAT);
    g_chatWidgetActive = g_layout.showChat && Visible(EL_CHAT);
    if (!g_chatWidgetActive) return bottom;
    const float wide = defs::Num(d, "width", 390);
    const float S = fminf(Scale(EL_CHAT), maxW / wide);   // never into the hotbar
    const float w = wide * S, tabH = defs::Num(d, "tab_height", 24) * S,
                bodyH = defs::Num(d, "body_height", 118) * S, inH = defs::Num(d, "input_height", 28) * S;
    const Rectangle all = {left, bottom - tabH - bodyH - inH - 4 * S, w, tabH + bodyH + inH + 4 * S};
    Resizable(EL_CHAT, all);
    const int fs = std::max(10, (int)(12 * S));

    static const char* kTabs[4] = {"GLOBAL", "AREA", "GROUP", "LOG"};
    for (int i = 0; i < 4; i++) {
        const Rectangle r = {left + i * (w - 2 * S) / 4.85f, all.y, (w - 2 * S) / 4.85f - 4 * S, tabH};
        const bool enabled = (i == 0 || i == 3);
        Img((g_chat.tab == i ? defs::Str(d, "art_tab_active", "ui_chat_tab_active")
                              : defs::Str(d, "art_tab", "ui_chat_tab")).c_str(), r, enabled ? WHITE : Color{150, 150, 160, 150});
        angelsui::TextCentered(kTabs[i], r.x + r.width / 2, r.y + (tabH - fs) / 2, fs,
                               enabled ? angelsui::kText : angelsui::kTextDim);
        if (enabled && Clicked(r)) { g_chat.tab = i; g_chat.scroll = 0; }
    }
    const Rectangle hide = {left + w - 22 * S, all.y + 2 * S, 20 * S, 20 * S};
    if (PointerFree()) {
        angelsui::TextCentered("x", hide.x + hide.width / 2, hide.y + 3 * S, fs + 2, angelsui::kTextSoft);
        if (Clicked(hide)) { g_layout.showChat = false; g_state.layoutDirty = true; BlurChat(); }
    }

    const Rectangle body = {left, all.y + tabH, w, bodyH};
    Img(defs::Str(d, "art_body", "ui_chat_body").c_str(), body, {255, 255, 255, 215});
    const auto& q = g_chat.tab == 3 ? g_chat.log : g_chat.global;
    const float lineH = fs + 4 * S;
    const int visible = std::max(1, (int)((bodyH - 8 * S) / lineH));
    if (g_state.chatFocus && CheckCollisionPointRec(GetMousePosition(), body))
        g_chat.scroll += (int)GetMouseWheelMove();
    g_chat.scroll = std::max(0, std::min(g_chat.scroll, (int)q.size() - visible));
    float y = body.y + bodyH - lineH - 3 * S;
    for (int i = (int)q.size() - 1 - g_chat.scroll, n = 0; i >= 0 && n < visible; --i, ++n, y -= lineH)
        angelsui::TextFit(q[(size_t)i].text, body.x + 8 * S, y, fs, w - 30 * S, q[(size_t)i].color);

    const Rectangle in = {left, body.y + bodyH + 4 * S, w - 40 * S, inH};
    const Rectangle send = {in.x + in.width + 4 * S, in.y, 36 * S, inH};
    Img(defs::Str(d, "art_input", "ui_chat_input").c_str(), in);
    Img(defs::Str(d, "art_send", "ui_chat_send").c_str(), send);
    DrawTriangle({send.x + send.width * 0.33f, send.y + inH * 0.27f}, {send.x + send.width * 0.33f, send.y + inH * 0.73f},
                 {send.x + send.width * 0.72f, send.y + inH * 0.5f}, angelsui::kText);
    bool submit = false;
    if (g_state.chatFocus) {
        DrawRectangleLinesEx(in, 1.5f, angelsui::kEdge);
        // Until the opening key is up, drop everything it auto-repeats, including
        // what queued in the same frame as its release.
        const bool swallowing = g_chat.swallow;
        if (swallowing && !IsKeyDown(Keybinds::Key(GameAction::Chat))) g_chat.swallow = false;
        for (int c = GetCharPressed(); c > 0; c = GetCharPressed())
            if (!swallowing && c >= 32 && c <= 126 && g_chat.input.size() < 120) g_chat.input.push_back((char)c);
        if ((IsKeyPressed(KEY_BACKSPACE) || IsKeyPressedRepeat(KEY_BACKSPACE)) && !g_chat.input.empty())
            g_chat.input.pop_back();
        if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER) || Clicked(send)) submit = true;
        else if (IsKeyPressed(KEY_ESCAPE) ||
                 (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && !CheckCollisionPointRec(GetMousePosition(), all)))
            BlurChat();
    } else if (Clicked(in)) {
        FocusChat();
    }
    const bool empty = g_chat.input.empty();
    const std::string shown = empty ? (g_state.chatFocus ? std::string("_")
                                         : "Press " + Keybinds::KeyName(Keybinds::Key(GameAction::Chat)) + " to chat")
                                    : g_chat.input + (g_state.chatFocus ? "_" : "");
    // Keep the end of a long line in view.
    std::string tail = shown;
    while (tail.size() > 1 && MeasureText(tail.c_str(), fs) > in.width - 16 * S) tail.erase(0, 1);
    DrawText(tail.c_str(), (int)(in.x + 8 * S), (int)(in.y + (inH - fs) / 2), fs,
             empty && !g_state.chatFocus ? angelsui::kTextDim : angelsui::kText);
    if (submit) {
        if (!g_chat.input.empty() && g_chat.send) g_chat.send(g_chat.input);
        g_chat.input.clear();
        g_chat.scroll = 0;
        BlurChat();
    }
    return all.y;
}

// --- Utility bar ------------------------------------------------------------------
enum class Utility { None = -1, Quests = 0, Skills, Inventory, Stats, Friends, System };
inline Utility g_utilityClicked = Utility::None;
inline Utility ConsumeUtility() {
    const Utility u = g_utilityClicked;
    g_utilityClicked = Utility::None;
    return u;
}

// What a "UtilityButton" def may ask for in `action`.
inline Utility UtilityFromName(const std::string& n) {
    static const char* const k[6] = {"quests", "skills", "inventory", "stats", "group", "system"};
    for (int i = 0; i < 6; i++)
        if (n == k[i]) return (Utility)i;
    return Utility::None;
}

// Returns the bar's top edge.
inline float DrawUtilityBar(float left, float bottom, float maxW) {
    static defs::List buttons{"UtilityButton", {}};
    const EntityDef* d = ElementDef(EL_UTILITY);
    const auto& list = buttons.Get();
    if (!Visible(EL_UTILITY) || list.empty()) return bottom;
    const float pitch = defs::Num(d, "button_pitch", 79.6f), bw = defs::Num(d, "button_width", 62),
                bh = defs::Num(d, "button_height", 60), pad = defs::Num(d, "padding", 16),
                high = defs::Num(d, "height", 89);
    const float wide = 2 * pad + (float)(list.size() - 1) * pitch + bw - 1;
    const float S = fminf(Scale(EL_UTILITY) * defs::Num(d, "base_scale", 0.8f), maxW / wide);
    const Rectangle bar = {left, bottom - high * S, wide * S, high * S};
    Resizable(EL_UTILITY, bar);
    Img(defs::Str(d, "art", "ui_utility_bar").c_str(), bar);
    // Labels shrink to the button pitch; when even that is unreadable only the
    // hovered one is shown, above the bar.
    const int fs = std::min(std::max(8, (int)(10.5f * S)), 11 + (int)S);
    int longest = 0;
    for (const EntityDef* b : list) longest = std::max(longest, MeasureText(b->title.c_str(), fs));
    const bool labelsFit = longest <= (pitch - 2) * S;
    for (size_t i = 0; i < list.size(); i++) {
        const EntityDef* b = list[i];
        const Rectangle r = {bar.x + (pad + (float)i * pitch) * S, bar.y + defs::Num(d, "button_top", 11) * S,
                             bw * S, bh * S};
        const bool hover = PointerFree() && CheckCollisionPointRec(GetMousePosition(), r);
        Img(b->icon.c_str(), r, hover ? WHITE : Color{205, 215, 232, 255});
        if (hover) DrawRectangleLinesEx(r, 2, angelsui::kEdge);
        if (labelsFit)
            angelsui::TextCentered(b->title.c_str(), r.x + r.width / 2, bar.y + bar.height - fs - 5 * S, fs,
                                   hover ? angelsui::kText : angelsui::kTextDim);
        else if (hover)
            angelsui::TextCentered(b->title.c_str(), r.x + r.width / 2, bar.y - 12, 10, angelsui::kText);
        if (Clicked(r)) g_utilityClicked = UtilityFromName(defs::Str(b, "action"));
    }
    return bar.y;
}

// --- Group frames ---------------------------------------------------------------
struct Member {
    std::string name;
    float health = 100, maxHealth = 100;
    float distance = 0;
};

inline void DrawGroup(float left, float top, const std::vector<Member>& members) {
    if (!g_layout.showGroup || !Visible(EL_GROUP) || members.empty()) return;
    const EntityDef* d = ElementDef(EL_GROUP);
    const float S = Scale(EL_GROUP);
    const float w = defs::Num(d, "width", 220) * S, rowH = defs::Num(d, "row_height", 42) * S,
                headH = defs::Num(d, "header_height", 22) * S;
    const int count = std::min((int)defs::Num(d, "max_members", 5), (int)members.size());
    const Rectangle all = {left, top, w, headH + count * (rowH + 4 * S)};
    Resizable(EL_GROUP, all);
    const int fs = std::max(9, (int)(12 * S));

    const Rectangle head = {left, top, w, headH};
    Box("button_default", head);
    angelsui::TextShadow("GROUP", head.x + 8 * S, head.y + (headH - fs) / 2, fs, angelsui::kEdge);
    const std::string hint = "[" + Keybinds::KeyName(Keybinds::Key(GameAction::ToggleGroup)) + "] hide";
    angelsui::TextShadow(hint.c_str(), head.x + w - MeasureText(hint.c_str(), fs) - 8 * S,
                         head.y + (headH - fs) / 2, fs, angelsui::kTextDim);
    if (Clicked(head)) { g_layout.showGroup = false; g_state.layoutDirty = true; }

    for (int i = 0; i < count; i++) {
        const Member& m = members[(size_t)i];
        const Rectangle r = {left, top + headH + 4 * S + i * (rowH + 4 * S), w, rowH};
        Box("slot_normal", r);
        angelsui::TextFit(m.name, r.x + 8 * S, r.y + 6 * S, fs, w - 70 * S, angelsui::kText);
        const char* dist = TextFormat("%.0f m", m.distance);
        angelsui::TextShadow(dist, r.x + w - MeasureText(dist, fs) - 8 * S, r.y + 6 * S, fs, angelsui::kTextDim);
        angelsui::Bar({r.x + 8 * S, r.y + rowH - 16 * S, w - 16 * S, 10 * S}, m.health, m.maxHealth,
                      {196, 40, 62, 255}, {40, 12, 22, 240});
    }
}

}  // namespace angelhud
