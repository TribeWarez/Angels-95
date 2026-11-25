#pragma once
// ============================================================================
// PawnDefCfg.hpp - the ONE parser for GameData/Pawn/PawnDefs/*.cfg
// ============================================================================
// The client (Core.hpp AngelTechInit) and the editor (Subsystems/HotReload.cpp)
// each carried their own copy of this loop, and they had already drifted: the
// editor's copy was hardened against malformed numbers while the client's still
// called std::stof/std::stoi directly, so a typo such as `speed = 1,5` in any
// loose or packaged .cfg threw std::invalid_argument out of AngelTechInit and
// killed the client at startup with no diagnostic.
//
// Rules this keeps:
//   * never throws - a malformed scalar keeps the field's default and is
//     reported (the same contract as OzoneParser's TryFloat);
//   * a file with no `name=` is rejected (every other field is keyed on it);
//   * unknown keys are ignored.
//
// Header-only on purpose: a .cpp would need the root Makefile, AngelEd/Makefile
// AND ci.yml's inline g++ list (see AGENTS.md "A new source file must be added
// in THREE places"). Tested by tests/OzPawnSystem.test.cpp.
// ============================================================================
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

#include "OzPawnSystem.hpp"

namespace oz::pawncfg {

// Whole-token float: "1.5" ok, "1,5" / "abc" / "" rejected.
inline bool ParseFloat(const std::string& value, float& out) {
    if (value.empty()) return false;
    char* end = nullptr;
    const float v = std::strtof(value.c_str(), &end);
    if (!end || end == value.c_str() || *end != '\0') return false;
    out = v;
    return true;
}

inline bool ParseInt(const std::string& value, int& out) {
    if (value.empty()) return false;
    char* end = nullptr;
    const long v = std::strtol(value.c_str(), &end, 10);
    if (!end || end == value.c_str() || *end != '\0') return false;
    out = (int)v;
    return true;
}

// Parse one .cfg text into `out`. `warnings` (optional) receives one line per
// malformed value; the caller decides how to log them. Returns false when the
// text has no `name=`.
inline bool Parse(const std::string& text, const std::string& baseDir,
                  PawnDef& out, std::vector<std::string>* warnings = nullptr) {
    PawnDef def;  // field defaults live on the struct
    std::string name;

    auto bad = [&](const std::string& key, const std::string& val) {
        if (warnings) warnings->push_back("bad " + key + " '" + val + "'");
    };
    auto num = [&](const std::string& key, const std::string& val, float& dst) {
        if (!ParseFloat(val, dst)) bad(key, val);
    };

    std::istringstream f(text);
    std::string line;
    while (std::getline(f, line)) {
        line.erase(0, line.find_first_not_of(" \t\r\n"));
        if (line.empty() || line[0] == '#' || line[0] == ';') continue;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string key = line.substr(0, eq);
        std::string val = line.substr(eq + 1);
        key.erase(0, key.find_first_not_of(" \t"));
        key.erase(key.find_last_not_of(" \t") + 1);
        const size_t vs = val.find_first_not_of(" \t");
        val = (vs == std::string::npos) ? std::string() : val.substr(vs);
        val.erase(val.find_last_not_of(" \t\r") + 1);

        if      (key == "name")            name = val;
        else if (key == "sprite_path")     def.sprite_path = val;
        else if (key == "scream_path")     def.scream_path = val;
        else if (key == "model_path")      def.model_path = val;
        else if (key == "model_texture")   def.model_texture = val;
        else if (key == "mesh_type")       def.mesh_type = val;
        else if (key == "anim_idle")       def.anim_idle = val;
        else if (key == "anim_patrol")     def.anim_patrol = val;
        else if (key == "anim_chase")      def.anim_chase = val;
        else if (key == "anim_return")     def.anim_return = val;
        else if (key == "anim_death")      def.anim_death = val;
        else if (key == "animfile" || key == "anim_file") def.anim_file = val;
        else if (key == "hover")
            def.hover = (val == "1" || val == "true" || val == "True" || val == "yes");
        else if (key == "speed")           num(key, val, def.speed);
        else if (key == "aggroRange")      num(key, val, def.aggroRange);
        else if (key == "attackRange")     num(key, val, def.attackRange);
        else if (key == "damage")          num(key, val, def.damage);
        else if (key == "anim_speed")      num(key, val, def.anim_speed);
        else if (key == "model_scale")     num(key, val, def.model_scale);
        else if (key == "model_y_offset")  num(key, val, def.model_y_offset);
        else if (key == "hover_amplitude") num(key, val, def.hover_amplitude);
        else if (key == "hover_speed")     num(key, val, def.hover_speed);
        else if (key == "maxHealth") {
            if (!ParseInt(val, def.maxHealth)) bad(key, val);
        }
    }

    if (name.empty()) return false;
    def.name = name;
    def.baseDir = baseDir;
    out = def;
    return true;
}

} // namespace oz::pawncfg
