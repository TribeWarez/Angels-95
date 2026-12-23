#pragma once
// ---------------------------------------------------------------------------
// MapWindow.hpp -- world map window (World Map action, M by default).
//
// Press once: the current world's painted regional map with a "you are here"
// arrow. Press again: the continent map (the five Sefirot) with the current
// mission node marked. Press again: closed. Worlds without a region map go
// straight to the continent view.
//
// It is an OVERLAY: it never takes the mouse and does not block movement, so it
// needs no entry in Main's menu flags (ShowInventory etc.). Main makes exactly
// two calls: HandleInput() after the key toggles and Draw() with the overlays.
//
// Data (plain text, read through the package-aware loader):
//   GameData/Worlds/<World>/worldmap.txt
//       image <path>                 painted region map
//       title <text...>
//       point <x> <y> <u> <v>        OZONE world x/y -> pixel u/v on the image
//   GameData/Tex/UI/Maps/continent.txt
//       image <path>
//       node <WorldName> <u> <v>     mission node pixel for each world
//
// The painted maps are illustrations, not surveys (the gorge is drawn larger
// than it is), so world -> pixel is a thin-plate spline through the authored
// points: exact at every point, smooth in between. Four or more points; fewer
// falls back to the affine part alone.
// ---------------------------------------------------------------------------
#include "raylib.h"
#include "../Input/Keybinds.hpp"
#include "../Package/PackageAssetLoader.hpp"
#include <cmath>
#include <cstdlib>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace oz::mapwin {

// --- thin-plate spline (world x/y -> pixel), solved once per world ---------
struct ThinPlate {
    std::vector<double> px, py;      // control points (world units / 1000)
    std::vector<double> wu, wv;      // kernel weights for u and v
    double au[3] = {0, 0, 0}, av[3] = {0, 0, 0};   // affine part
    bool ok = false;

    static double Phi(double r) { return r > 1e-9 ? r * r * std::log(r) : 0.0; }

    // Gaussian elimination with partial pivoting on an n x (n+2) system
    // (two right-hand sides). Returns false when singular.
    static bool Solve(std::vector<double>& A, int n, int cols) {
        for (int c = 0; c < n; ++c) {
            int piv = c;
            for (int r = c + 1; r < n; ++r)
                if (std::fabs(A[r * cols + c]) > std::fabs(A[piv * cols + c])) piv = r;
            if (std::fabs(A[piv * cols + c]) < 1e-12) return false;
            if (piv != c)
                for (int k = 0; k < cols; ++k) std::swap(A[c * cols + k], A[piv * cols + k]);
            for (int r = 0; r < n; ++r) {
                if (r == c) continue;
                const double f = A[r * cols + c] / A[c * cols + c];
                if (f == 0.0) continue;
                for (int k = c; k < cols; ++k) A[r * cols + k] -= f * A[c * cols + k];
            }
        }
        for (int r = 0; r < n; ++r) {
            const double d = A[r * cols + r];
            A[r * cols + n] /= d; A[r * cols + n + 1] /= d;
        }
        return true;
    }

    bool Fit(const std::vector<Vector2>& world, const std::vector<Vector2>& pix, double lambda = 0.0005) {
        ok = false;
        const int n = (int)world.size();
        if (n < 3 || (int)pix.size() != n) return false;
        px.assign(n, 0); py.assign(n, 0);
        for (int i = 0; i < n; ++i) { px[i] = world[i].x / 1000.0; py[i] = world[i].y / 1000.0; }
        const int m = n + 3, cols = m + 2;
        std::vector<double> A((size_t)m * cols, 0.0);
        for (int i = 0; i < n; ++i) {
            for (int j = 0; j < n; ++j)
                A[i * cols + j] = Phi(std::hypot(px[i] - px[j], py[i] - py[j])) + (i == j ? lambda : 0.0);
            A[i * cols + n] = 1.0; A[i * cols + n + 1] = px[i]; A[i * cols + n + 2] = py[i];
            A[(n) * cols + i] = 1.0; A[(n + 1) * cols + i] = px[i]; A[(n + 2) * cols + i] = py[i];
            A[i * cols + m] = pix[i].x; A[i * cols + m + 1] = pix[i].y;
        }
        if (!Solve(A, m, cols)) return false;
        wu.assign(n, 0); wv.assign(n, 0);
        for (int i = 0; i < n; ++i) { wu[i] = A[i * cols + m]; wv[i] = A[i * cols + m + 1]; }
        for (int k = 0; k < 3; ++k) { au[k] = A[(n + k) * cols + m]; av[k] = A[(n + k) * cols + m + 1]; }
        ok = true;
        return true;
    }

    Vector2 Eval(float x, float y) const {
        const double qx = x / 1000.0, qy = y / 1000.0;
        double u = au[0] + au[1] * qx + au[2] * qy, v = av[0] + av[1] * qx + av[2] * qy;
        for (size_t i = 0; i < px.size(); ++i) {
            const double k = Phi(std::hypot(qx - px[i], qy - py[i]));
            u += wu[i] * k; v += wv[i] * k;
        }
        return {(float)u, (float)v};
    }
};

enum class View { Closed = 0, Region = 1, Continent = 2 };

struct State {
    View view = View::Closed;
    std::string world;                // world the region data belongs to
    bool regionOk = false;
    Texture2D region{};
    std::string regionImage, title;
    ThinPlate tps;
    bool continentTried = false;
    Texture2D continent{};
    std::unordered_map<std::string, Vector2> nodes;
    bool envChecked = false;
};
inline State& S() { static State s; return s; }

// "Sektor_01_SilentPines", ".../Sektor_01_SilentPines/World.ozone" -> the world folder name.
inline std::string WorldName(const char* worldArg) {
    std::string w = worldArg ? worldArg : "";
    for (char& c : w) if (c == '\\') c = '/';
    if (w.size() > 6 && w.compare(w.size() - 6, 6, ".ozone") == 0) {
        const size_t s = w.find_last_of('/');
        w = (s == std::string::npos) ? std::string() : w.substr(0, s);
    }
    while (!w.empty() && w.back() == '/') w.pop_back();
    const size_t s = w.find_last_of('/');
    return s == std::string::npos ? w : w.substr(s + 1);
}

inline Texture2D LoadMapTexture(const std::string& path) {
    Texture2D t = LoadTextureWithFallback(path.c_str());
    if (t.id) {                       // a big painting shrunk to the screen: filter it
        GenTextureMipmaps(&t);
        SetTextureFilter(t, TEXTURE_FILTER_TRILINEAR);
    }
    return t;
}

inline void LoadContinent() {
    State& s = S();
    if (s.continentTried) return;
    s.continentTried = true;
    std::istringstream in(LoadFileTextWithFallback("GameData/Tex/UI/Maps/continent.txt"));
    std::string line, image;
    while (std::getline(in, line)) {
        std::istringstream ls(line);
        std::string key; ls >> key;
        if (key.empty() || key[0] == '#') continue;
        if (key == "image") ls >> image;
        else if (key == "node") { std::string w; float u, v; if (ls >> w >> u >> v) s.nodes[w] = {u, v}; }
    }
    if (!image.empty()) s.continent = LoadMapTexture(image);
}

inline void LoadRegion(const std::string& world) {
    State& s = S();
    if (s.world == world) return;
    if (s.region.id) UnloadTexture(s.region);
    s.region = Texture2D{}; s.regionOk = false; s.world = world; s.title = world; s.regionImage.clear();
    std::istringstream in(LoadFileTextWithFallback(("GameData/Worlds/" + world + "/worldmap.txt").c_str()));
    std::vector<Vector2> wp, pp;
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream ls(line);
        std::string key; ls >> key;
        if (key.empty() || key[0] == '#') continue;
        if (key == "image") ls >> s.regionImage;
        else if (key == "title") { std::getline(ls, s.title); while (!s.title.empty() && s.title[0] == ' ') s.title.erase(0, 1); }
        else if (key == "point") { float x, y, u, v; if (ls >> x >> y >> u >> v) { wp.push_back({x, y}); pp.push_back({u, v}); } }
    }
    if (s.regionImage.empty()) return;
    s.region = LoadMapTexture(s.regionImage);
    s.regionOk = s.region.id != 0 && s.tps.Fit(wp, pp);
}

// After the menu key toggles. `blocked`: console / settings / pause own the keyboard.
inline void HandleInput(bool blocked) {
    State& s = S();
    if (!s.envChecked) {              // screenshot/testing hook: OZ_MAP_VIEW=1|2 opens a view at start
        s.envChecked = true;
        if (const char* e = std::getenv("OZ_MAP_VIEW")) s.view = (View)std::atoi(e);
    }
    if (blocked || !Keybinds::Pressed(GameAction::WorldMap)) return;
    if (s.view == View::Closed) s.view = s.regionOk ? View::Region : View::Continent;
    else if (s.view == View::Region) s.view = View::Continent;
    else s.view = View::Closed;
}

inline bool IsOpen() { return S().view != View::Closed; }

// Fit `tex` into the screen with a margin; returns the destination rectangle.
inline Rectangle FitRect(const Texture2D& tex, int sw, int sh) {
    const float m = 0.94f;
    const float sc = std::fmin(sw * m / tex.width, sh * m / tex.height);
    const float w = tex.width * sc, h = tex.height * sc;
    return {(sw - w) * 0.5f, (sh - h) * 0.5f, w, h};
}

inline void DrawMarkerRing(Vector2 c, float r, Color col) {
    const float t = (float)GetTime();
    const float pulse = 0.5f + 0.5f * std::sin(t * 4.0f);
    DrawCircleV(c, r * 0.45f, Fade(col, 0.9f));
    DrawRing(c, r * (0.8f + 0.25f * pulse), r * (1.0f + 0.25f * pulse), 0, 360, 32, Fade(col, 0.75f - 0.4f * pulse));
}

inline void DrawLabel(const char* text, Vector2 at, int size, Color col) {
    const int w = MeasureText(text, size);
    const int x = (int)at.x - w / 2, y = (int)at.y;
    DrawRectangle(x - 6, y - 3, w + 12, size + 6, Fade(BLACK, 0.6f));
    DrawText(text, x, y, size, col);
}

// With the other overlays. `camera` is the player's view (raylib Y-up: OZONE x = x,
// OZONE y = z). `blocked`: another panel is open, the map waits behind it.
// NPC icons for the region map, refreshed by the game each frame (engine x, z).
struct Pin { float x, z; const char* glyph; Color color; };
inline std::vector<Pin> g_pins;

inline void Draw(const Camera3D& camera, const char* worldArg, bool blocked) {
    State& s = S();
    LoadRegion(WorldName(worldArg));  // cheap when unchanged; also decides Region vs Continent
    if (s.view == View::Closed || blocked) return;
    if (s.view == View::Region && !s.regionOk) s.view = View::Continent;
    const int sw = GetScreenWidth(), sh = GetScreenHeight();
    const float ui = std::fmax(1.0f, sh / 720.0f);
    DrawRectangle(0, 0, sw, sh, Fade(BLACK, 0.55f));

    const Color you = {120, 255, 140, 255};
    std::string hint;
    const std::string key = Keybinds::KeyName(Keybinds::Key(GameAction::WorldMap));
    if (s.view == View::Region) {
        const Rectangle dst = FitRect(s.region, sw, sh);
        DrawTexturePro(s.region, {0, 0, (float)s.region.width, (float)s.region.height}, dst, {0, 0}, 0.0f, WHITE);
        const float k = dst.width / s.region.width;
        auto toScreen = [&](float x, float y) {
            const Vector2 p = s.tps.Eval(x, y);
            return Vector2{dst.x + p.x * k, dst.y + p.y * k};
        };
        for (const Pin& pin : g_pins) {
            const Vector2 p = toScreen(pin.x, pin.z);
            const int size = (int)(22 * ui);
            const int w = MeasureText(pin.glyph, size);
            DrawCircleV(p, 13.0f * ui, {10, 14, 26, 220});
            DrawText(pin.glyph, (int)(p.x - w / 2.0f), (int)(p.y - size / 2.0f), size, pin.color);
        }
        const float wx = camera.position.x, wy = camera.position.z;
        Vector2 c = toScreen(wx, wy);
        float fx = camera.target.x - camera.position.x, fy = camera.target.z - camera.position.z;
        const float fl = std::sqrt(fx * fx + fy * fy);
        if (fl > 1e-4f) { fx /= fl; fy /= fl; } else { fx = 1; fy = 0; }
        const Vector2 ahead = toScreen(wx + fx * 10.0f, wy + fy * 10.0f);
        float dx = ahead.x - c.x, dy = ahead.y - c.y;
        const float dl = std::sqrt(dx * dx + dy * dy);
        if (dl > 1e-4f) { dx /= dl; dy /= dl; } else { dx = 0; dy = -1; }
        c.x = std::fmin(std::fmax(c.x, dst.x + 8), dst.x + dst.width - 8);
        c.y = std::fmin(std::fmax(c.y, dst.y + 8), dst.y + dst.height - 8);
        DrawMarkerRing(c, 14.0f * ui, you);
        const float L = 18.0f * ui, W = 9.0f * ui;           // heading arrow
        const Vector2 tip = {c.x + dx * L, c.y + dy * L};
        const Vector2 l = {c.x - dy * W - dx * 4 * ui, c.y + dx * W - dy * 4 * ui};
        const Vector2 r = {c.x + dy * W - dx * 4 * ui, c.y - dx * W - dy * 4 * ui};
        DrawTriangle(tip, r, l, you);                        // counter-clockwise on screen
        DrawTriangle(tip, l, r, you);
        DrawLabel("You", {c.x, c.y + 18.0f * ui}, (int)(14 * ui), you);
        hint = key + ": continent map";
    } else {
        LoadContinent();
        if (!s.continent.id) { s.view = View::Closed; return; }
        const Rectangle dst = FitRect(s.continent, sw, sh);
        DrawTexturePro(s.continent, {0, 0, (float)s.continent.width, (float)s.continent.height}, dst, {0, 0}, 0.0f, WHITE);
        const auto it = s.nodes.find(s.world);
        if (it != s.nodes.end()) {
            const float k = dst.width / s.continent.width;
            const Vector2 c = {dst.x + it->second.x * k, dst.y + it->second.y * k};
            DrawMarkerRing(c, 24.0f * ui, you);
            DrawLabel("You are here", {c.x, c.y - 30.0f * ui - 16 * ui}, (int)(16 * ui), you);  // above: the island titles sit below the nodes
        }
        hint = key + ": close";
    }
    // Bottom-left corner, outside the painted legend strip along the bottom edge.
    const int hs = (int)(14 * ui);
    DrawRectangle(0, sh - hs - 8, MeasureText(hint.c_str(), hs) + 16, hs + 8, Fade(BLACK, 0.7f));
    DrawText(hint.c_str(), 8, sh - hs - 4, hs, RAYWHITE);
}

} // namespace oz::mapwin
