#pragma once
// ============================================================================
// Menu/MenuStyle.hpp
//
// The "Angels95 menu look" as reusable primitives, so the in-game overlays
// (Settings, etc.) can match the TitleMenu instead of falling back to raygui's
// default/dark widgets.
//
// Header-only and raygui-free on purpose: it needs nothing but raylib, and a
// header means no Makefile/ci.yml entry (see AGENTS.md on build wiring). The
// palette and geometry here mirror Source/Menu/TitleMenu.hpp - the navy title
// bar, the steel borders and the hover/active button fills - so the two read the
// same on screen. Keep them in step if the TitleMenu palette changes.
// ============================================================================
#include "raylib.h"
#include <cctype>
#include <string>

namespace angelsui {

// Palette - sampled from TitleMenu's title bar, tab bar and frames. In game the
// "Hud_Theme" def overrides these (UI/AngelHud.hpp ApplyTheme).
inline Color kPanelBg    = {7, 11, 23, 244};
inline Color kTitleBar   = {14, 24, 46, 255};
inline Color kBorder     = {104, 128, 164, 255};
inline Color kBorderDim  = {62, 78, 108, 210};
inline Color kBtnNormal  = {22, 32, 54, 255};
inline Color kBtnHover   = {42, 64, 104, 255};
inline Color kBtnActive  = {58, 96, 150, 255};
inline Color kTrack      = {12, 18, 34, 255};
inline Color kText       = {226, 233, 244, 255};
inline Color kTextDim    = {146, 162, 188, 255};
inline Color kTextSoft   = {192, 204, 224, 255};
inline Color kClose      = {140, 30, 30, 255};
inline Color kCloseHover = {190, 50, 50, 255};
inline Color kEdge       = {170, 196, 232, 255};

inline bool Hover(Rectangle r) {
    return CheckCollisionPointRec(GetMousePosition(), r);
}

// The TitleMenu's square window buttons (minimise / maximise / close).
inline bool WinButton(Rectangle r, int type) {
    bool hover = Hover(r);
    Color bg = hover ? (type == 2 ? kCloseHover : kBtnHover)
                     : (type == 2 ? kClose : kBtnNormal);
    DrawRectangleRec(r, bg);
    DrawRectangleLinesEx(r, 1, kBorder);
    int cx = (int)(r.x + r.width / 2), cy = (int)(r.y + r.height / 2);
    if (type == 0)      DrawRectangle(cx - 3, cy, 6, 1, kText);
    else if (type == 1) DrawRectangleLines(cx - 3, cy - 3, 6, 6, kText);
    else { DrawLine(cx - 3, cy - 3, cx + 3, cy + 3, kText);
           DrawLine(cx + 3, cy - 3, cx - 3, cy + 3, kText); }
    return hover && IsMouseButtonPressed(MOUSE_LEFT_BUTTON);
}

// Framed panel with a navy title bar and a close box. Returns true when the
// close box is clicked (the caller decides what "close" means).
inline bool Panel(Rectangle r, const char* title) {
    DrawRectangleRec({r.x + 3, r.y + 3, r.width, r.height}, (Color){0, 0, 0, 90});
    DrawRectangleRec(r, kPanelBg);
    Rectangle tb = {r.x, r.y, r.width, 30};
    DrawRectangleRec(tb, kTitleBar);
    DrawRectangleLinesEx(r, 1, kBorder);
    DrawLine((int)tb.x, (int)(tb.y + tb.height),
             (int)(r.x + r.width), (int)(tb.y + tb.height), kBorder);
    DrawText(title, (int)(tb.x + 12), (int)(tb.y + 8), 14, kText);
    return WinButton({r.x + r.width - 24, r.y + 6, 18, 18}, 2);
}

// A titled group box (the menu's section framing) drawn with primitives, so a
// failed/absent 9-slice texture is not a prerequisite.
inline void Group(Rectangle r, const char* title) {
    DrawRectangleLinesEx(r, 1, kBorderDim);
    int tw = MeasureText(title, 11);
    DrawRectangle((int)r.x, (int)r.y, tw + 12, 16, kPanelBg);
    DrawText(title, (int)(r.x + 6), (int)(r.y + 3), 11, kTextDim);
}

inline void Label(Rectangle r, const char* text, int size = 12) {
    DrawText(text, (int)r.x, (int)(r.y + (r.height - size) / 2), size, kTextDim);
}

// Button with the menu hover/active fills. `active` shows a latched toggle.
inline bool Button(Rectangle r, const char* label, bool active = false, int size = 12) {
    bool hover = Hover(r);
    Color bg = active ? kBtnActive : (hover ? kBtnHover : kBtnNormal);
    DrawRectangleRec(r, bg);
    DrawRectangleLinesEx(r, 1, active ? kEdge : kBorder);
    int tw = MeasureText(label, size);
    DrawText(label, (int)(r.x + (r.width - tw) / 2),
             (int)(r.y + (r.height - size) / 2), size,
             (active || hover) ? kText : kTextSoft);
    return hover && IsMouseButtonPressed(MOUSE_LEFT_BUTTON);
}

// Click-and-drag slider. `label` is drawn inside on the left; the caller is
// expected to bake the value into it (e.g. TextFormat("Size %.0f", ...)).
inline float Slider(Rectangle r, const char* label, float value, float lo, float hi,
                    int size = 11) {
    bool hover = Hover(r);
    DrawRectangleRec(r, kTrack);
    float span = (hi > lo) ? (hi - lo) : 1.0f;
    float t = (value - lo) / span;
    if (t < 0) t = 0; if (t > 1) t = 1;
    DrawRectangleRec({r.x, r.y, r.width * t, r.height}, kBtnActive);
    if (hover && IsMouseButtonDown(MOUSE_LEFT_BUTTON)) {
        float nt = (GetMousePosition().x - r.x) / r.width;
        if (nt < 0) nt = 0; if (nt > 1) nt = 1;
        value = lo + nt * span;
        t = nt;
    }
    DrawRectangleLinesEx(r, 1, hover ? kEdge : kBorder);
    DrawRectangle((int)(r.x + r.width * t - 1), (int)r.y, 2, (int)r.height,
                  (Color){220, 235, 255, 255});
    if (label)
        DrawText(label, (int)(r.x + 6), (int)(r.y + (r.height - size) / 2), size,
                 (Color){235, 242, 250, 235});
    return value;
}

// Click-to-cycle chooser (a dropdown without the popup), so the settings stay
// fully custom-drawn. Returns the (possibly advanced) index. The option table
// is `const char* const*` so a `static const char* const names[]` table can be
// passed directly without a cast.
inline int Cycle(Rectangle r, const char* const* opts, int count, int index) {
    if (count <= 0) return index;
    if (index < 0 || index >= count) index = 0;
    bool hover = Hover(r);
    DrawRectangleRec(r, hover ? kBtnHover : kBtnNormal);
    DrawRectangleLinesEx(r, 1, hover ? kEdge : kBorder);
    DrawText(opts[index], (int)(r.x + 8), (int)(r.y + (r.height - 12) / 2), 12, kText);
    int cx = (int)(r.x + r.width - 14), cy = (int)(r.y + r.height / 2);
    DrawTriangle((Vector2){(float)cx - 4, (float)cy - 2},
                 (Vector2){(float)cx + 4, (float)cy - 2},
                 (Vector2){(float)cx, (float)cy + 3}, kText);
    if (hover && IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) index = (index + 1) % count;
    return index;
}

// Size multiplier for the fixed-pixel bottom bars: 1 up to 800px tall, then grows.
inline float BarScale() {
    const float k = (float)GetScreenHeight() / 800.0f;
    return k < 1.0f ? 1.0f : (k > 2.0f ? 2.0f : k);
}

// "arc_bolt" -> "Arc Bolt", "pistol_01" -> "Pistol". Display only: def names stay
// the identifiers everywhere else.
inline std::string PrettyName(const std::string& id) {
    std::string s = id;
    const size_t us = s.find_last_of('_');
    if (us != std::string::npos && us + 1 < s.size() &&
        s.find_first_not_of("0123456789", us + 1) == std::string::npos)
        s.erase(us);
    bool up = true;
    for (char& c : s) {
        if (c == '_') { c = ' '; up = true; continue; }
        if (up) c = (char)std::toupper((unsigned char)c);
        up = false;
    }
    return s;
}

// Draw `text` no wider than maxW: shrink down to 10px first, then cut with "..".
inline void TextFit(const std::string& text, float x, float y, int size, float maxW, Color c) {
    while (size > 10 && MeasureText(text.c_str(), size) > maxW) size--;
    std::string s = text;
    if (MeasureText(s.c_str(), size) > maxW) {
        while (s.size() > 1 && MeasureText((s + "..").c_str(), size) > maxW) s.pop_back();
        s += "..";
    }
    DrawText(s.c_str(), (int)x, (int)y, size, c);
}

inline void TextCentered(const char* text, float cx, float y, int size, Color c) {
    DrawText(text, (int)(cx - MeasureText(text, size) / 2), (int)y, size, c);
}

// Text with a 1px drop shadow, for labels sitting on the world or on a fill.
inline void TextShadow(const char* text, float x, float y, int size, Color c) {
    DrawText(text, (int)x + 1, (int)y + 1, size, (Color){0, 0, 0, c.a});
    DrawText(text, (int)x, (int)y, size, c);
}

// Resource bar: well, fill, top sheen, border.
inline void Bar(Rectangle r, float value, float maxValue, Color fill, Color well) {
    float t = maxValue > 0.0f ? value / maxValue : 0.0f;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    DrawRectangleRec(r, well);
    DrawRectangleRec({r.x, r.y, r.width * t, r.height}, fill);
    DrawRectangleRec({r.x, r.y, r.width * t, r.height * 0.4f}, (Color){255, 255, 255, 28});
    DrawRectangleLinesEx(r, 1, (Color){0, 0, 0, 220});
}

} // namespace angelsui
