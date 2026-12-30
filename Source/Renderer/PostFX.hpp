#pragma once
// ---------------------------------------------------------------------------
// Renderer/PostFX.hpp — HDR scene target + bloom + display grade.
//
// The chain is deliberately small and every pass is a normal raylib 2D draw
// (BeginShaderMode + DrawTexturePro). Do NOT hand-drive the GL program here:
// raylib 6.0's batch flush ends with glUseProgram(0)/glBindVertexArray(0), so a
// custom draw has to bind after the last flush and set its sampler as an INT
// uniform. The 2D batch already does all of that correctly, and the particle
// instanced path is the only place in the engine that needs manual GL.
//
//   scene (RGBA16F) -> bright -> blur H -> blur V -> grade -> +bloom -> LDR
//
// Why a float target: bloom needs headroom above 1.0 to have anything to catch,
// and a future tonemap needs the scene unclamped. The world shaders still
// gamma-correct themselves, so the grade works in display space.
//
// Why a separate LDR result: the existing Pixel/Jitter post shaders draw a
// texture to the screen. Resolving into `ResolvedTexture()` keeps that contract
// (and the pause menu's frozen frame) working unchanged.
//
// Header-only for the same reason as Skybox.hpp / SkyPortal.hpp / CullState.hpp:
// adding an object would mean editing the root Makefile, AngelEd/Makefile AND the
// inline g++ list in CI.
// ---------------------------------------------------------------------------

#include "raylib.h"
#include "rlgl.h"
#include "raymath.h"
#include "../Package/PackageAssetLoader.hpp"
#include "../Log.hpp"
#include <algorithm>

namespace oz {

// Draw the scene target to the screen without blending.
//
// The scene's COLOUR is finished, but its ALPHA is a leftover: raylib's alpha
// blend writes srcA*srcA + dstA*(1-srcA), so every veil, particle and soft edge
// leaves alpha below 1 behind. The period profile blits that target straight to
// the window, and blending it over the black clear darkened exactly those pixels:
// grey smudges for fireflies, black rims on leaves, a dull portal. (Grade.fs
// writes alpha 1, so the graded path never showed it.) The batch is flushed on
// both sides because the blend switch is immediate and the 2D batch is not.
class ScopedOpaqueBlit {
public:
    ScopedOpaqueBlit()  { rlDrawRenderBatchActive(); rlDisableColorBlend(); }
    ~ScopedOpaqueBlit() { rlDrawRenderBatchActive(); rlEnableColorBlend(); }
    ScopedOpaqueBlit(const ScopedOpaqueBlit&) = delete;
    ScopedOpaqueBlit& operator=(const ScopedOpaqueBlit&) = delete;
};

struct PostGrade {
    float exposure        = 1.00f;
    float contrast        = 1.06f;
    float saturation      = 1.10f;
    float vignette        = 0.22f;
    float tint[3]         = {1.0f, 1.0f, 1.0f};
    float bloomThreshold  = 0.78f;
    float bloomKnee       = 0.18f;
    float bloomStrength   = 0.85f;
};

class PostFX {
public:
    static PostFX& Instance() {
        static PostFX fx;
        return fx;
    }

    // -----------------------------------------------------------------------
    // HDR scene target
    // -----------------------------------------------------------------------
    // raylib's LoadRenderTexture is always RGBA8, so the target is built by hand:
    // a half-float colour attachment plus a depth renderbuffer. If the driver
    // cannot complete it (no float-texture support) it falls back to RGBA8, which
    // still renders correctly - the grade just cannot bloom above 1.0.
    static RenderTexture2D CreateTarget(int w, int h, bool hdr = true) {
        RenderTexture2D t{};
        if (!IsWindowReady()) return t;
        w = std::max(1, w);
        h = std::max(1, h);
        // Period render profile: no bloom/grade means the half-float colour
        // attachment is pure bandwidth. LoadRenderTexture gives a complete RGBA8
        // target with depth in one call.
        if (!hdr) return LoadRenderTexture(w, h);

        t.id = rlLoadFramebuffer();
        if (t.id == 0) return LoadRenderTexture(w, h);

        t.texture.id = rlLoadTexture(nullptr, w, h,
                                     RL_PIXELFORMAT_UNCOMPRESSED_R16G16B16A16, 1);
        t.texture.width = w;
        t.texture.height = h;
        t.texture.mipmaps = 1;
        t.texture.format = RL_PIXELFORMAT_UNCOMPRESSED_R16G16B16A16;

        t.depth.id = rlLoadTextureDepth(w, h, true);
        t.depth.width = w;
        t.depth.height = h;
        t.depth.mipmaps = 1;

        rlFramebufferAttach(t.id, t.texture.id, RL_ATTACHMENT_COLOR_CHANNEL0,
                            RL_ATTACHMENT_TEXTURE2D, 0);
        rlFramebufferAttach(t.id, t.depth.id, RL_ATTACHMENT_DEPTH,
                            RL_ATTACHMENT_RENDERBUFFER, 0);

        if (!rlFramebufferComplete(t.id)) {
            OZ_WARN("PostFX: RGBA16F target incomplete - falling back to RGBA8 (no HDR bloom headroom)");
            DestroyTarget(t);
            return LoadRenderTexture(w, h);
        }
        return t;
    }

    static void DestroyTarget(RenderTexture2D& t) {
        if (t.id > 0) rlUnloadFramebuffer(t.id);
        if (t.texture.id > 0) rlUnloadTexture(t.texture.id);
        if (t.depth.id > 0) rlUnloadTexture(t.depth.id);
        t = RenderTexture2D{0};
    }

    // -----------------------------------------------------------------------
    // CRT warp (Phase 7.3) — an OPTIONAL fifth stage.
    // -----------------------------------------------------------------------
    // Driven by ZONE_CRT membership. The target is smoothed here rather than in
    // the caller so the lerp survives a pause, a world load or a shot capture
    // without a static float in Main.cpp, and so the settle time lives next to
    // the pass it affects.
    //
    // Deliberately a separate stage instead of a uniform on Grade.fs: the final
    // blit in Main.cpp picks ONE post program (Pixel / Jitter / Fog) through
    // `shaderActive` because BeginShaderMode cannot nest, so a warp living there
    // would cancel the others. Inside Resolve it composes with all of them.
    void SetWarpTarget(float t) {
        m_warpTarget = std::max(0.0f, std::min(1.0f, t));
    }
    float WarpIntensity() const { return m_warpCurrent; }

    // Resolve
    // -----------------------------------------------------------------------
    // `w`/`h` are the SCENE dimensions. Bloom runs at half resolution; the grade
    // resolves to a full-resolution LDR texture.
    //
    // Returns the resolved texture, or {0} when the chain is unavailable - the
    // caller must then draw the scene directly, so a missing shader can never
    // black out the game.
    Texture2D Resolve(const RenderTexture2D& scene, int w, int h) {
        if (!IsWindowReady() || scene.id == 0 || w <= 0 || h <= 0) return Texture2D{0};
        if (!EnsureShaders()) return Texture2D{0};
        EnsureSize(w, h);
        if (m_ldr.id == 0) return Texture2D{0};
        // A failed EnsureShaders() returns above, so `m_resolved` can never be
        // left pointing at a destroyed texture from a previous size.
        m_resolved = m_ldr.texture;

        const float bw = (float)m_bright.texture.width;
        const float bh = (float)m_bright.texture.height;

        // 1. Bright pass: scene -> half-res bloom source.
        {
            const Rectangle src = {0, 0, (float)scene.texture.width, -(float)scene.texture.height};
            const Rectangle dst = {0, 0, bw, bh};
            BeginTextureMode(m_bright);
            ClearBackground(BLACK);
            BeginShaderMode(m_brightShader);
            SetShaderValue(m_brightShader, m_locThreshold, &m_grade.bloomThreshold, SHADER_UNIFORM_FLOAT);
            SetShaderValue(m_brightShader, m_locKnee, &m_grade.bloomKnee, SHADER_UNIFORM_FLOAT);
            DrawTexturePro(scene.texture, src, dst, Vector2{0, 0}, 0.0f, WHITE);
            EndShaderMode();
            EndTextureMode();
        }

        // 2. Separable blur, H then V. `uDirection` is in UV units so the radius
        //    is resolution-independent.
        BlurPass(m_blurA, m_bright.texture, 1.0f / bw, 0.0f, bw, bh);
        BlurPass(m_blurB, m_blurA.texture, 0.0f, 1.0f / bh, bw, bh);

        // 3. Grade the scene into the LDR result.
        {
            const Rectangle src = {0, 0, (float)scene.texture.width, -(float)scene.texture.height};
            const Rectangle dst = {0, 0, (float)w, (float)h};
            BeginTextureMode(m_ldr);
            ClearBackground(BLACK);
            BeginShaderMode(m_gradeShader);
            SetShaderValue(m_gradeShader, m_locExposure, &m_grade.exposure, SHADER_UNIFORM_FLOAT);
            SetShaderValue(m_gradeShader, m_locContrast, &m_grade.contrast, SHADER_UNIFORM_FLOAT);
            SetShaderValue(m_gradeShader, m_locSaturation, &m_grade.saturation, SHADER_UNIFORM_FLOAT);
            SetShaderValue(m_gradeShader, m_locVignette, &m_grade.vignette, SHADER_UNIFORM_FLOAT);
            SetShaderValue(m_gradeShader, m_locTint, m_grade.tint, SHADER_UNIFORM_VEC3);
            DrawTexturePro(scene.texture, src, dst, Vector2{0, 0}, 0.0f, WHITE);
            EndShaderMode();
            EndTextureMode();
        }

        // 4. Additive bloom over the graded frame. Additive blend means this pass
        //    needs one sampler and no material binding.
        {
            const Rectangle src = {0, 0, bw, -bh};
            const Rectangle dst = {0, 0, (float)w, (float)h};
            BeginTextureMode(m_ldr);
            BeginBlendMode(BLEND_ADDITIVE);
            BeginShaderMode(m_addShader);
            SetShaderValue(m_addShader, m_locStrength, &m_grade.bloomStrength, SHADER_UNIFORM_FLOAT);
            DrawTexturePro(m_blurB.texture, src, dst, Vector2{0, 0}, 0.0f, WHITE);
            EndShaderMode();
            EndBlendMode();
            EndTextureMode();
        }

        // 5. Optional CRT warp (ZONE_CRT). Skips entirely at rest, so a world with
        //    no CRT zone costs nothing, and a missing CRTWarp.fs leaves the graded
        //    frame untouched instead of disabling the chain (that is why the warp
        //    shader has its OWN load gate rather than joining EnsureShaders()).
        AdvanceWarp();
        if (m_warpCurrent > 0.002f && EnsureWarpShader() && m_warp.id > 0) {
            const Rectangle src = {0, 0, (float)m_ldr.texture.width, -(float)m_ldr.texture.height};
            const Rectangle dst = {0, 0, (float)w, (float)h};
            BeginTextureMode(m_warp);
            ClearBackground(BLACK);
            BeginShaderMode(m_warpShader);
            SetShaderValue(m_warpShader, m_locWarp, &m_warpCurrent, SHADER_UNIFORM_FLOAT);
            float t = (float)GetTime();
            SetShaderValue(m_warpShader, m_locWarpTime, &t, SHADER_UNIFORM_FLOAT);
            DrawTexturePro(m_ldr.texture, src, dst, Vector2{0, 0}, 0.0f, WHITE);
            EndShaderMode();
            EndTextureMode();
            m_resolved = m_warp.texture;
        }

        return m_resolved;
    }

    Texture2D ResolvedTexture() const { return m_resolved.id > 0 ? m_resolved : m_ldr.texture; }
    bool Ready() const { return m_ldr.id != 0; }

    PostGrade& Grade() { return m_grade; }

    void Shutdown() {
        DestroyTarget(m_warp);
        DestroyTarget(m_bright);
        DestroyTarget(m_blurA);
        DestroyTarget(m_blurB);
        DestroyTarget(m_ldr);
        m_resolved = Texture2D{0};
        if (m_brightShader.id > 0) { UnloadShader(m_brightShader); m_brightShader = Shader{0}; }
        if (m_blurShader.id > 0)   { UnloadShader(m_blurShader);   m_blurShader = Shader{0}; }
        if (m_gradeShader.id > 0)  { UnloadShader(m_gradeShader);  m_gradeShader = Shader{0}; }
        if (m_addShader.id > 0)    { UnloadShader(m_addShader);    m_addShader = Shader{0}; }
        if (m_warpShader.id > 0)   { UnloadShader(m_warpShader);   m_warpShader = Shader{0}; }
        m_shadersTried = false;
        m_coreOk = false;
        m_warpTried = false;
        m_warpCurrent = 0.0f;
        m_warpTarget = 0.0f;
    }

private:
    PostFX() = default;

    void BlurPass(RenderTexture2D& dst, Texture2D src, float dx, float dy, float bw, float bh) {
        const Rectangle s = {0, 0, (float)src.width, -(float)src.height};
        const Rectangle d = {0, 0, bw, bh};
        BeginTextureMode(dst);
        ClearBackground(BLACK);
        BeginShaderMode(m_blurShader);
        const float dir[2] = {dx, dy};
        SetShaderValue(m_blurShader, m_locDirection, dir, SHADER_UNIFORM_VEC2);
        DrawTexturePro(src, s, d, Vector2{0, 0}, 0.0f, WHITE);
        EndShaderMode();
        EndTextureMode();
    }

    bool EnsureShaders() {
        // Latch on the RESULT, not on "bright loaded". The old first line
        // (`if (m_brightShader.id > 0) return true;`) short-circuited the failure
        // check: if one of the four shaders failed but BloomBright succeeded, the
        // second Resolve() reported success and ran the chain with an
        // uninitialised program - an ungraded frame, an unblurred "bloom" and
        // every location at -1 - so a total failure on frame 1 became a silent
        // half-working chain from frame 2.
        if (m_shadersTried) return m_coreOk;
        m_shadersTried = true;

        m_brightShader = LoadShaderWithFallback(nullptr, "GameData/Shaders/BloomBright.fs");
        m_blurShader   = LoadShaderWithFallback(nullptr, "GameData/Shaders/BloomBlur.fs");
        m_gradeShader  = LoadShaderWithFallback(nullptr, "GameData/Shaders/Grade.fs");
        m_addShader    = LoadShaderWithFallback(nullptr, "GameData/Shaders/BloomAdd.fs");
        if (m_brightShader.id == 0 || m_blurShader.id == 0 ||
            m_gradeShader.id == 0 || m_addShader.id == 0) {
            m_coreOk = false;
            OZ_WARN("PostFX: bloom/grade shader failed to load - drawing the scene ungraded");
            return false;
        }

        m_locThreshold = GetShaderLocation(m_brightShader, "uThreshold");
        m_locKnee      = GetShaderLocation(m_brightShader, "uKnee");
        m_locDirection = GetShaderLocation(m_blurShader, "uDirection");
        m_locExposure  = GetShaderLocation(m_gradeShader, "uExposure");
        m_locContrast  = GetShaderLocation(m_gradeShader, "uContrast");
        m_locSaturation= GetShaderLocation(m_gradeShader, "uSaturation");
        m_locVignette  = GetShaderLocation(m_gradeShader, "uVignette");
        m_locTint      = GetShaderLocation(m_gradeShader, "uTint");
        m_locStrength  = GetShaderLocation(m_addShader, "uStrength");
        m_coreOk = true;
        return true;
    }

    bool EnsureWarpShader() {
        if (m_warpShader.id > 0) return true;
        if (m_warpTried) return false;
        m_warpTried = true;
        m_warpShader = LoadShaderWithFallback(nullptr, "GameData/Shaders/CRTWarp.fs");
        if (m_warpShader.id == 0) {
            // Not fatal: the graded frame is still returned, so a missing warp
            // shader degrades to "the CRT zone has no visual effect" rather than
            // to "the game renders ungraded" (which is what joining the core
            // EnsureShaders() gate would have caused).
            OZ_WARN("PostFX: CRTWarp.fs failed to load - ZONE_CRT has no warp pass");
            return false;
        }
        m_locWarp     = GetShaderLocation(m_warpShader, "uWarpIntensity");
        m_locWarpTime = GetShaderLocation(m_warpShader, "uTime");
        return true;
    }

    // Ease the warp toward its target in time, not in frames - a long frame must
    // not make the transition snap. 0.35 s matches the gravity blend's feel.
    void AdvanceWarp() {
        const float settle = 0.35f;
        float dt = GetFrameTime();
        if (dt <= 0.0f || dt > 0.25f) dt = 0.0f;   // paused / alt-tabbed: hold
        const float step = dt / settle;
        if (m_warpCurrent < m_warpTarget)
            m_warpCurrent = std::min(m_warpTarget, m_warpCurrent + step);
        else
            m_warpCurrent = std::max(m_warpTarget, m_warpCurrent - step);
    }

    void EnsureSize(int w, int h) {
        if (m_ldr.id > 0 && m_ldr.texture.width == w && m_ldr.texture.height == h) return;

        DestroyTarget(m_warp);
        DestroyTarget(m_bright);
        DestroyTarget(m_blurA);
        DestroyTarget(m_blurB);
        DestroyTarget(m_ldr);
        // The old texture ids are gone; a stale handle here is the documented
        // "use a texture unloaded two frames ago" crash class.
        m_resolved = Texture2D{0};

        const int bw = std::max(1, w / 2);
        const int bh = std::max(1, h / 2);

        // Bloom chain stays half-float even if the scene target had to fall back.
        auto makeHalf = [](int tw, int th) {
            RenderTexture2D t{};
            t.id = rlLoadFramebuffer();
            t.texture.id = rlLoadTexture(nullptr, tw, th,
                                         RL_PIXELFORMAT_UNCOMPRESSED_R16G16B16A16, 1);
            t.texture.width = tw; t.texture.height = th; t.texture.mipmaps = 1;
            t.texture.format = RL_PIXELFORMAT_UNCOMPRESSED_R16G16B16A16;
            rlFramebufferAttach(t.id, t.texture.id, RL_ATTACHMENT_COLOR_CHANNEL0,
                                RL_ATTACHMENT_TEXTURE2D, 0);
            if (!rlFramebufferComplete(t.id)) {
                DestroyTarget(t);
                return LoadRenderTexture(tw, th);
            }
            return t;
        };
        m_bright = makeHalf(bw, bh);
        m_blurA  = makeHalf(bw, bh);
        m_blurB  = makeHalf(bw, bh);
        m_ldr    = LoadRenderTexture(w, h);
        if (m_ldr.id > 0) SetTextureFilter(m_ldr.texture, TEXTURE_FILTER_BILINEAR);
        // The warp output is display-ready LDR, so RGBA8 is correct and cheap -
        // it never needs HDR headroom.
        m_warp = LoadRenderTexture(w, h);
        if (m_warp.id > 0) SetTextureFilter(m_warp.texture, TEXTURE_FILTER_BILINEAR);
    }

    RenderTexture2D m_bright{0};
    RenderTexture2D m_blurA{0};
    RenderTexture2D m_blurB{0};
    RenderTexture2D m_ldr{0};
    RenderTexture2D m_warp{0};

    // What Resolve() returned last: the warped frame while ZONE_CRT is active, the
    // graded one otherwise. The pause menu's frozen frame reads this, so it shows
    // exactly what the player was looking at.
    Texture2D m_resolved{0};

    Shader m_brightShader{0};
    Shader m_blurShader{0};
    Shader m_gradeShader{0};
    Shader m_addShader{0};
    Shader m_warpShader{0};
    bool m_shadersTried = false;
    // Whether the whole bloom/grade chain loaded. Sticky per attempt; see
    // EnsureShaders().
    bool m_coreOk = false;
    bool m_warpTried = false;
    float m_warpCurrent = 0.0f;
    float m_warpTarget  = 0.0f;

    int m_locThreshold = -1, m_locKnee = -1, m_locDirection = -1;
    int m_locExposure = -1, m_locContrast = -1, m_locSaturation = -1;
    int m_locVignette = -1, m_locTint = -1, m_locStrength = -1;
    int m_locWarp = -1, m_locWarpTime = -1;

    PostGrade m_grade;
};

} // namespace oz
