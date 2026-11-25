#pragma once
#include "Renderer/raygui/raygui.h"
#include  "Renderer/raygui/dark.h"
#include "Log.hpp"
#include "DebugFlags.hpp"
#include <cstddef>
#include "GameplayFlags.hpp"

// Every global here is C++17 `inline`: ONE definition shared by every TU that
// includes this header. They used to be `static` (a private copy per TU) or plain
// (a multiple-definition link error from a second TU), which is why gameplay code
// in other .cpp files could only see settings through "mirror" globals that
// Core.hpp / the menus had to push by hand every time a value changed. Settings
// that other TUs read are now REFERENCES to their single owner in the raylib-free
// GameplayFlags.hpp (GoreEnabled, WeaponHand, UiScale), so there is nothing to push.

inline bool ShowSettings = false;
inline bool Debug = false;
inline bool HeadBob = true;
inline bool PixelShader = false;
inline bool ParticlesEnabled = true;
inline bool FPSEnabled = false;
// FrameProfiler overlay. Collection itself is always on (see Diagnostics/
// FrameProfiler.hpp); these two only decide what is drawn. Persisted in
// [AngelTech.Debug], unlike the ablation switches in PerfToggles.hpp.
inline bool PerfOverlay = true;
inline bool PerfOverlayExpanded = false;
inline bool ShowLogWindow = false;
inline float ResolutionScale = 1.0f;
// Multiplier on top of the automatic DPI/resolution scale. 1.0 = automatic.
inline float& UiScale = g_hudScale;      // owner: GameplayFlags.hpp

// --- Gameplay settings (Settings -> Gameplay) ---
// Aliases of their owners in GameplayFlags.hpp, which the gameplay TUs read
// directly; LoadClientSettings and the menus write through these names.
inline bool& GoreEnabled = g_goreEnabled; // blood/gore on enemy hit + death (owner: GameplayFlags.hpp)
inline int&  WeaponHand = g_weaponHand;  // 0 = right hand, 1 = left hand (owner: GameplayFlags.hpp)

// --- Window ---
// The window is created borderless (undecorated). Turning this off gives the OS
// title bar back so it can be moved the ordinary way; with it on, Alt+Left-drag
// moves the window instead.
inline bool BorderlessWindow = true;

// --- Per-category audio volume (0..100). Master is AudioSlider above. ---
inline float MusicVolume = 100.0f;
inline float SfxVolume   = 100.0f;

// Persisted window size (loaded before InitWindow from System/Angels95.ini).
inline int ConfigWindowWidth = 1280;
inline int ConfigWindowHeight = 720;

// --- New graphics settings ---
inline int   TextureFilterMode = 1;      // 0=Point, 1=Bilinear, 2=Trilinear, 3=Aniso4x, 4=Aniso8x, 5=Aniso16x
inline float PixelSize = 5.0f;           // pixelation block size (pixels)
inline bool  JitterEnabled = false;      // vertex / screen jitter toggle
inline float JitterIntensity = 1.0f;     // jitter strength
inline bool  FogEnabled = false;         // fog post-process toggle
inline float FogIntensity = 0.3f;        // fog blend amount
inline Color FogTint = {200, 200, 210, 255}; // fog color (R,G,B,A)

// --- Post-processing (HDR bloom + display grade), persisted in [AngelTech.Render] ---
// Applied to oz::PostFX each frame in Main.cpp. Defaults mirror PostGrade so a
// fresh install looks the same whether or not the ini has the keys yet.
inline bool  PostFXEnabled = true;
// Period render profile: bypass the HDR/bloom chain, use an RGBA8 scene target,
// cap the light loop on the GPU and cap the number of particles drawn. It is a
// performance profile, not a post-FX switch: the user's Post FX settings are
// left untouched so turning the profile off restores them. Persisted in
// [AngelTech.Render] period_profile.
inline bool  PeriodRenderProfile = false;
inline float PostExposure  = 1.00f;      // 0.25..3.0
inline float PostBloom     = 0.85f;      // 0.0..3.0 (additive bloom strength)
inline float PostVignette  = 0.22f;      // 0.0..0.8

inline RenderTexture2D Target;

inline const char* FilterNames[] = { "Point (Nearest)", "Bilinear", "Trilinear", "Aniso x4", "Aniso x8", "Aniso x16" };

// Apply the current TextureFilterMode to a loaded texture
static inline void ApplyTextureFilter(Texture2D tex) {
    if (tex.id == 0) return;
    int fm = TEXTURE_FILTER_BILINEAR;
    switch (TextureFilterMode) {
        case 0: fm = TEXTURE_FILTER_POINT; break;
        case 1: fm = TEXTURE_FILTER_BILINEAR; break;
        case 2: GenTextureMipmaps(&tex); fm = TEXTURE_FILTER_TRILINEAR; break;
        case 3: GenTextureMipmaps(&tex); fm = TEXTURE_FILTER_ANISOTROPIC_4X; break;
        case 4: GenTextureMipmaps(&tex); fm = TEXTURE_FILTER_ANISOTROPIC_8X; break;
        case 5: GenTextureMipmaps(&tex); fm = TEXTURE_FILTER_ANISOTROPIC_16X; break;
    }
    SetTextureFilter(tex, fm);
}

inline bool MenuSettings = false;

inline bool Spinner003EditMode = false;
inline int Spinner003Value = 0;
inline bool Spinner004EditMode = false;
inline int Spinner004Value = 0;

inline bool VSYNCToggle = false;
inline bool MXAAToggle = false;

// --- Crosshair ---
// Global (not per-weapon). Persisted by ClientSettings.hpp, drawn by
// Renderer/Crosshair.hpp. The style is an index into kCrosshairStyleNames so
// the settings UI and the ini can never disagree about what "2" means.
enum CrosshairStyle : int {
    CROSSHAIR_CROSS = 0,   // four ticks around a gap
    CROSSHAIR_DOT,         // single centre dot
    CROSSHAIR_CIRCLE,      // ring
    CROSSHAIR_CIRCLE_DOT,  // ring plus centre dot
    CROSSHAIR_STYLE_COUNT
};
inline const char* const kCrosshairStyleNames[CROSSHAIR_STYLE_COUNT] = {
    "Cross", "Dot", "Circle", "Circle + Dot"
};
inline int   CrosshairStyleSel = CROSSHAIR_CROSS;
inline bool  CrosshairVisible  = true;
inline int   CrosshairSize     = 12;  // tick length / circle radius, px
inline int   CrosshairGap      = 5;   // gap between centre and tick, px
inline float CrosshairThickness = 1.0f; // line width, px
inline int   CrosshairR = 255, CrosshairG = 255, CrosshairB = 255;
inline int   CrosshairA = 180;         // 0..255

inline Color CrosshairColor() {
    return (Color){ (unsigned char)CrosshairR, (unsigned char)CrosshairG,
                    (unsigned char)CrosshairB, (unsigned char)CrosshairA };
}


inline bool MuteToggle = false;
inline float AudioSlider = 100.0f; // persisted as 0..100 in [AngelTech.Audio] audio_volume

// raylib/miniaudio expects the master volume as a linear 0..1 factor; values
// above 1.0 amplify and clip (miniaudio does NOT clamp). AudioSlider is stored
// 0..100, so convert here and let Mute always win. Single source of truth for
// applying the persisted volume.
static inline void ApplyMasterVolume() {
    float v = AudioSlider < 0.0f ? 0.0f : (AudioSlider > 100.0f ? 100.0f : AudioSlider);
    SetMasterVolume(MuteToggle ? 0.0f : v / 100.0f);
}

