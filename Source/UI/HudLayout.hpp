#pragma once
// User-adjustable HUD layout, shared by the HUD, the panels and ClientSettings.
// Raylib-free on purpose so headless tests can include it.
#include <algorithm>
#include <string>

namespace angelhud {

enum Element { EL_VITALS = 0, EL_ACTIONBAR, EL_WEAPON, EL_CHAT, EL_UTILITY, EL_GROUP, EL_PANELS, EL_COUNT };

inline const char* const kElementKeys[EL_COUNT] = {
    "hud_scale_vitals", "hud_scale_actionbar", "hud_scale_weapon", "hud_scale_chat",
    "hud_scale_utility", "hud_scale_group", "hud_scale_panels"};

inline constexpr float kScaleMin = 0.6f, kScaleMax = 1.8f;

struct Layout {
    float scale[EL_COUNT] = {1, 1, 1, 1, 1, 1, 1};
    bool showGroup = true;
    bool showChat = true;
};
inline Layout g_layout;

inline float ElementScale(Element e) { return std::clamp(g_layout.scale[e], kScaleMin, kScaleMax); }

// Game log lines (pickups, level ups) are mirrored into the chat widget's LOG tab.
inline void (*g_logSink)(const std::string&) = nullptr;
inline bool g_showObjectives = true;     // utility bar toggle, this session
inline bool g_interactClaimed = false;  // an NPC is in reach: E talks, it does not use items
inline bool g_chatWidgetActive = false;   // true while the widget replaces the old log box

}  // namespace angelhud
