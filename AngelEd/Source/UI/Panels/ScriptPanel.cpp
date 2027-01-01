// ============================================================================
// ScriptPanel.cpp
//
// FRAGMENT - not a standalone translation unit. Included by ../UiShell.cpp,
// which is the single TU for the whole UI layer. That is deliberate: see
// UiShell.cpp for why the layer is built as a unity build rather than as 16
// separate objects.
// ============================================================================

// =====================================================================
// Script Manager â€” LightningScript (.ozls) browser + editor launcher
// =====================================================================
static const int ID_SCRIPT_CLOSE  = 100;
static const int ID_SCRIPT_LIST   = 101;
static const int ID_SCRIPT_REFRESH = 102;
static const int ID_SCRIPT_EDIT   = 103;
static const int ID_SCRIPT_NEW    = 104;
static const int ID_SCRIPT_DELETE = 105;
static const int ID_SCRIPT_RELOAD = 106;
static const int ID_SCRIPT_DETAIL = 107;
static const int ID_SCRIPT_NEWNAME = 108;
static const int ID_SCRIPT_NEWTYPE = 109;
static const int ID_SCRIPT_NEWCREATE = 110;
// Opens the Entity Properties panel on the selected def. This is the only route
// to a def with no world instance - Player.ozls is exactly that, and its
// jump_sound / hurt_sound stats have to be editable somewhere.
static const int ID_SCRIPT_PROPS  = 111;
static const int ID_SCRIPT_CHILD  = 113;
// Was 111 too - the same value as ID_SCRIPT_PROPS. The Properties button hit the
// NEWCANCEL branch below first and merely closed the (inactive) new-script form,
// so Properties never worked. Keep every control ID in this panel distinct.
static const int ID_SCRIPT_NEWCANCEL = 112;

struct ScriptListEntry {
    std::string name;
    std::string typeName;   // EntityTypeName() or "?" for unparsed files
    int actionCount = 0;
    std::string path;
    int defIndex = -1;      // index into LightningEntityRegistry::GetAllDefs(), -1 = parse error
};

static std::vector<ScriptListEntry> g_scripts;
static bool s_scriptNewMode = false;

// Folder for newly created defs, by entity type. Paths are relative to GameData.
// Skyzones are handled at the call site: they belong to the world being edited.
static const char* ScriptFolderForType(const std::string& type) {
    if (type == "weapon") return "Global/Gun";
    if (type == "pawn") return "Pawn/Pawns";
    if (type == "game" || type == "campaign") return "Game/Angels95";
    if (type == "sector")    return "Game/Angels95/Sectors";
    if (type == "mission")   return "Game/Angels95/Missions";
    if (type == "objective") return "Game/Angels95/Objectives";
    if (type == "trigger")   return "Game/Angels95/Triggers";
    if (type == "event")     return "Game/Angels95/Events";
    return "Global/Items"; // pickup / consumable / upgrade / armor
}

// Minimal .ozls skeleton per type
static std::string ScriptTemplate(const std::string& name, const std::string& type) {
    if (type == "weapon")
        return "entity \"" + name + "\" : weapon {\n"
               "    stats {\n        damage = 10\n        fire_rate = 0.4\n"
               "        projectile_speed = 20\n        projectile_lifetime = 2.0\n"
               "        magazine = 12\n        reload_time = 2.0\n    }\n"
               "    actions {\n        on_fire {\n            say \"Bang!\"\n        }\n"
               "        on_reload {\n            say \"Reloading...\"\n        }\n    }\n}\n";
    if (type == "pickup")
        return "entity \"" + name + "\" : pickup {\n"
               "    stats {\n        item_id = 0\n        respawn_time = 30\n    }\n"
               "    actions {\n        on_collect {\n            msg \"Picked up\"\n        }\n    }\n}\n";
    if (type == "pawn")
        return "entity \"" + name + "\" : pawn {\n"
               "    actions {\n        on_death {\n            msg \"Enemy down.\"\n        }\n    }\n}\n";
    if (type == "skyzone")
        return "entity \"" + name + "\" : skyzone {\n"
               "    actions {\n        on_enter {\n            msg \"Entered zone.\"\n        }\n"
               "        on_exit {\n            msg \"Left zone.\"\n        }\n    }\n}\n";
    if (type == "consumable")
        return "entity \"" + name + "\" : consumable {\n"
               "    stats {\n        value = 25\n    }\n"
               "    actions {\n        on_use {\n            playerstat health += 25\n            consume\n        }\n    }\n}\n";
    // --- Game-hierarchy types (see Wiki/Game-Hierarchy.md) ---
    if (type == "game")
        return "entity \"" + name + "\" : game {\n"
               "    stats {\n        modes = campaign,cooperative\n"
               "        start_sector = Sefirah_1_TerranPrime\n        save_enabled = 1\n    }\n}\n";
    if (type == "campaign")
        return "entity \"" + name + "\" : campaign {\n"
               "    stats {\n        game = Angels95\n        sectors = \n    }\n}\n";
    if (type == "sector")
        return "entity \"" + name + "\" : sector {\n"
               "    stats {\n        numerology = 1\n        theme = \n        role = \n"
               "        skybox = GameData/Global/Sky/sky_day.png\n        missions = \n    }\n}\n";
    if (type == "mission")
        return "entity \"" + name + "\" : mission {\n"
               "    stats {\n        sector = \n        world = \n        mode = campaign\n"
               "        objectives = \n    }\n"
               "    actions {\n        on_start { msg \"Mission start\" }\n"
               "        on_complete { msg \"Mission complete\" }\n    }\n}\n";
    if (type == "objective")
        return "entity \"" + name + "\" : objective {\n"
               "    stats {\n        type = kill\n        target = Walker\n        count = 5\n    }\n"
               "    actions {\n        on_complete { msg \"Objective complete\" }\n    }\n}\n";
    if (type == "trigger")
        return "entity \"" + name + "\" : trigger {\n"
               "    stats {\n        topic = trigger.enter\n        once = 1\n        team = 0\n    }\n"
               "    actions {\n        on_enter { msg \"Triggered\" }\n    }\n}\n";
    if (type == "event")
        return "entity \"" + name + "\" : event {\n"
               "    actions {\n        on_emit { msg \"Event\" }\n    }\n}\n";
    return "entity \"" + name + "\" : upgrade {\n    stats {\n    }\n    actions {\n    }\n}\n";
}

// Registry-driven .ozls list: parsed defs first, then files that failed to parse
static void ScanScriptFiles() {
    g_scripts.clear();
    auto& registry = LightningEntityRegistry::Instance();
    const auto& defs = registry.GetAllDefs();
    for (size_t i = 0; i < defs.size(); i++) {
        const EntityDef& def = defs[i];
        ScriptListEntry e;
        e.name = def.name;
        e.typeName = EntityTypeName(def.type);
        e.actionCount = (int)def.actions.size();
        e.path = def.sourcePath;
        e.defIndex = (int)i;
        g_scripts.push_back(e);
    }
    // Filesystem fallback: .ozls files that produced no def (parse errors)
    fs::path gd = fs::current_path() / "GameData";
    if (fs::exists(gd)) {
        for (auto& entry : fs::recursive_directory_iterator(gd)) {
            if (!entry.is_regular_file()) continue;
            std::string ext = entry.path().extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
            if (ext != ".ozls") continue;
            std::string p = entry.path().string();
            bool known = false;
            for (auto& s : g_scripts) if (s.path == p) { known = true; break; }
            if (!known) {
                ScriptListEntry e;
                e.name = entry.path().stem().string();
                e.typeName = "?";
                e.path = p;
                g_scripts.push_back(e);
            }
        }
    }
    std::sort(g_scripts.begin(), g_scripts.end(),
              [](const ScriptListEntry& a, const ScriptListEntry& b) { return a.name < b.name; });
    if (g_editorPanels.hScriptMgr)
        SendMessage((HWND)g_editorPanels.hScriptMgr, WM_USER + 50, 0, 0);
}

// Read-only detail text for the selected script (def stats + actions)
static void BuildDefSummary(const EntityDef& def, const std::string& sourcePath,
                            int actionCountHint, std::string& out);
static void BuildScriptDetail(int sel, std::string& out) {
    out.clear();
    if (sel < 0 || sel >= (int)g_scripts.size()) return;
    const ScriptListEntry& e = g_scripts[sel];
    if (e.defIndex < 0) {
        out += e.name + "  [" + e.typeName + "]\n";
        out += "source: " + e.path + "\n";
        out += "\n(parse error - file did not produce an entity definition)\n";
        return;
    }
    auto& defs = LightningEntityRegistry::Instance().GetAllDefs();
    if (e.defIndex >= (int)defs.size()) return;
    BuildDefSummary(defs[e.defIndex], e.path, -1, out);
}

// ---------------------------------------------------------------------------
// Script source viewer
//
// The detail pane is a RichEdit control (Msftedit.dll) so the Script Manager
// shows the REAL .ozls source, black background and white text, with a
// Dark+-style token palette matching the VS Code extension's grammar. Packaged
// defs without a source file keep the plain-text summary fallback.
// ---------------------------------------------------------------------------
static HBRUSH ScriptDarkBrush() {
    static HBRUSH brush = CreateSolidBrush(RGB(10, 10, 12));
    return brush;
}

static bool ScriptRichEditAvailable() {
    static int state = 0;   // 0 untried, 1 loaded, 2 unavailable
    if (state == 0) state = LoadLibraryW(L"Msftedit.dll") ? 1 : 2;
    return state == 1;
}

static const COLORREF kScriptText    = RGB(235, 235, 235);
static const COLORREF kScriptComment = RGB(106, 153, 85);
static const COLORREF kScriptKeyword = RGB(86, 156, 214);
static const COLORREF kScriptControl = RGB(197, 134, 192);
static const COLORREF kScriptString  = RGB(206, 145, 120);
static const COLORREF kScriptNumber  = RGB(181, 206, 168);
static const COLORREF kScriptKey     = RGB(156, 220, 254);
static const COLORREF kScriptFunc    = RGB(220, 220, 170);
static const COLORREF kScriptType    = RGB(78, 201, 176);
static const COLORREF kScriptVar     = RGB(156, 220, 254);
static const COLORREF kScriptBad     = RGB(244, 71, 71);
static const COLORREF kScriptLabel   = RGB(200, 200, 200);

struct ScriptToken {
    size_t start = 0;
    size_t len = 0;
    COLORREF color = kScriptText;
};

static bool ScriptWordStart(wchar_t c) {
    return (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z') || c == L'_';
}

static bool ScriptWordChar(wchar_t c) {
    return ScriptWordStart(c) || (c >= L'0' && c <= L'9') || c == L'.' || c == L'-';
}

static bool ScriptSpace(wchar_t c) {
    return c == L' ' || c == L'\t' || c == L'\r';
}

static bool ScriptIsEntityType(const std::wstring& w) {
    static const wchar_t* kTypes[] = {
        L"weapon", L"armor", L"consumable", L"upgrade", L"pickup", L"projectile",
        L"skyzone", L"pawn", L"Mesh.Static", L"Mesh.Skeletal", L"ParticleEmitter",
        L"WindZone", L"skill", L"GameUI", L"light", L"gametype", L"spell",
        L"game", L"campaign", L"sector", L"mission", L"objective", L"trigger",
        L"event", L"item", L"gearset", L"gearrules", L"equipslot", L"hudelement",
        L"gearfit", L"character", L"dialogue", L"quest", L"catalog", L"loot",
        L"gather", L"route", L"hub"
    };
    for (const wchar_t* t : kTypes) if (w == t) return true;
    return false;
}

static bool ScriptIsTopKey(const std::wstring& w) {
    static const wchar_t* kKeys[] = {
        L"title", L"description", L"abstract", L"mesh", L"texture", L"icon",
        L"skybox", L"music", L"mesh_type", L"anim_idle", L"anim_patrol",
        L"anim_chase", L"anim_return", L"anim_death", L"anim_speed",
        L"movement_speed", L"fog_color", L"ambient_light", L"fog_density",
        L"mesh_override", L"texture_override"
    };
    for (const wchar_t* k : kKeys) if (w == k) return true;
    return false;
}

static bool ScriptIsOpcode(const std::wstring& w) {
    static const wchar_t* kOps[] = {
        L"var", L"if", L"else", L"endif", L"goto", L"jump", L"stop", L"end",
        L"say", L"msg", L"wtflag", L"rtflag", L"toggle_flag", L"set_cooldown",
        L"play_sound", L"set_fog", L"restore_fog", L"set_ambient",
        L"restore_ambient", L"set_skybox", L"restore_skybox", L"spawn_pawn",
        L"spawn_pickup", L"heal", L"damage", L"playerstat", L"consume",
        L"emit_event", L"objective", L"set_worldflag", L"get_worldflag",
        L"give_xp", L"teleport", L"change_world", L"grant_item",
        L"apply_area_damage", L"spawn_projectile", L"play_clip"
    };
    for (const wchar_t* op : kOps) if (w == op) return true;
    return false;
}

static void ScriptApplyRange(HWND hDetail, size_t start, size_t len, COLORREF color) {
    if (!len) return;
    CHARRANGE cr;
    cr.cpMin = (LONG)start;
    cr.cpMax = (LONG)(start + len);
    SendMessageW(hDetail, EM_EXSETSEL, 0, (LPARAM)&cr);
    CHARFORMAT2W cf = {};
    cf.cbSize = sizeof(cf);
    cf.dwMask = CFM_COLOR;
    cf.crTextColor = color;
    SendMessageW(hDetail, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
}

// Tokenize the source line by line. `text` uses single-LF line endings: RichEdit
// stores every paragraph break as ONE character internally (even when it returns
// CRLF from WM_GETTEXT), so LF offsets are the character indices EM_EXSETSEL uses.
static void ScriptHighlightOzls(HWND hDetail, const std::wstring& text) {
    std::vector<std::wstring> blocks;   // stats / actions / variants / hook / variant
    size_t pos = 0;
    while (pos <= text.size()) {
        const size_t eol = text.find(L'\n', pos);
        const size_t end = (eol == std::wstring::npos) ? text.size() : eol;
        const std::wstring line = text.substr(pos, end - pos);
        const size_t lineStart = pos;

        size_t first = 0;
        while (first < line.size() && ScriptSpace(line[first])) ++first;
        const bool entityHeader =
            first + 6 <= line.size() && line.compare(first, 6, L"entity") == 0 &&
            (first + 6 == line.size() || !ScriptWordChar(line[first + 6]));
        bool typeSeen = false;
        std::wstring pendingBlock;
        std::vector<ScriptToken> tokens;

        size_t i = 0;
        while (i < line.size()) {
            const wchar_t c = line[i];
            if (ScriptSpace(c)) { ++i; continue; }

            // Comment: `#` or `//` at a token start (same rule as the parser).
            if ((c == L'#' || (c == L'/' && i + 1 < line.size() && line[i + 1] == L'/')) &&
                (i == 0 || ScriptSpace(line[i - 1]))) {
                tokens.push_back({lineStart + i, line.size() - i, kScriptComment});
                break;
            }

            // Quoted string.
            if (c == L'"') {
                size_t j = i + 1;
                while (j < line.size() && line[j] != L'"') ++j;
                if (j < line.size()) ++j;
                size_t after = j;
                while (after < line.size() && ScriptSpace(line[after])) ++after;
                const std::wstring top = blocks.empty() ? L"" : blocks.back();
                COLORREF col = kScriptString;
                if (entityHeader) {
                    col = kScriptType;
                } else if (top == L"variants") {
                    col = kScriptType;
                    if (after < line.size() && line[after] == L'{') pendingBlock = L"variant";
                }
                tokens.push_back({lineStart + i, j - i, col});
                i = j;
                continue;
            }

            // $variable
            if (c == L'$') {
                size_t j = i + 1;
                while (j < line.size() && ScriptWordChar(line[j])) ++j;
                tokens.push_back({lineStart + i, j - i, kScriptVar});
                i = j;
                continue;
            }

            // Number (including a leading minus that is not part of a word).
            const bool prevWord = i > 0 &&
                (ScriptWordChar(line[i - 1]) || line[i - 1] == L'$' || line[i - 1] == L'.');
            const bool digit = c >= L'0' && c <= L'9';
            const bool negDigit = c == L'-' && i + 1 < line.size() &&
                                  line[i + 1] >= L'0' && line[i + 1] <= L'9' && !prevWord;
            if ((digit && !prevWord) || negDigit) {
                size_t j = i;
                if (line[j] == L'-') ++j;
                while (j < line.size() && line[j] >= L'0' && line[j] <= L'9') ++j;
                if (j < line.size() && line[j] == L'.') {
                    ++j;
                    while (j < line.size() && line[j] >= L'0' && line[j] <= L'9') ++j;
                }
                if (j < line.size() && (line[j] == L'e' || line[j] == L'E')) {
                    size_t k = j + 1;
                    if (k < line.size() && (line[k] == L'+' || line[k] == L'-')) ++k;
                    if (k < line.size() && line[k] >= L'0' && line[k] <= L'9') {
                        j = k;
                        while (j < line.size() && line[j] >= L'0' && line[j] <= L'9') ++j;
                    }
                }
                tokens.push_back({lineStart + i, j - i, kScriptNumber});
                i = j;
                continue;
            }

            // Identifier / keyword / key.
            if (ScriptWordStart(c)) {
                size_t j = i + 1;
                while (j < line.size() && ScriptWordChar(line[j])) ++j;
                const std::wstring w = line.substr(i, j - i);
                size_t after = j;
                while (after < line.size() && ScriptSpace(line[after])) ++after;
                const wchar_t next = after < line.size() ? line[after] : L'\0';
                const bool isAssign = next == L'=' &&
                    !(after + 1 < line.size() && line[after + 1] == L'=');
                const std::wstring top = blocks.empty() ? L"" : blocks.back();
                COLORREF col = kScriptText;

                if (w == L"entity" || w == L"extends") {
                    col = kScriptKeyword;
                } else if ((w == L"stats" || w == L"actions" || w == L"variants") && next == L'{') {
                    col = kScriptKeyword;
                    pendingBlock = w;
                } else if (w == L"true" || w == L"false") {
                    col = kScriptKeyword;
                } else if (entityHeader) {
                    if (!typeSeen && w != L"entity" && w != L"extends") {
                        col = ScriptIsEntityType(w) ? kScriptType : kScriptBad;
                        typeSeen = true;
                    }
                } else if (top == L"actions" || top == L"hook") {
                    if (ScriptIsOpcode(w)) {
                        col = kScriptControl;
                        if ((w == L"if" || w == L"else") && next == L'{') pendingBlock = L"hook";
                    } else if (next == L'{') {
                        col = kScriptFunc;
                        pendingBlock = L"hook";
                    } else if (top == L"hook" && next == L':') {
                        col = kScriptLabel;
                    } else if (w.size() > 3 && w.compare(0, 3, L"on_") == 0) {
                        col = kScriptFunc;
                    }
                } else if (top == L"variants") {
                    if (next == L'{') {
                        col = kScriptType;
                        pendingBlock = L"variant";
                    } else if (isAssign) {
                        col = kScriptKey;
                    }
                } else {
                    if (isAssign) col = kScriptKey;
                    else if (w.size() > 3 && w.compare(0, 3, L"on_") == 0) col = kScriptFunc;
                    else if (top.empty() && ScriptIsTopKey(w)) col = kScriptKey;
                }

                tokens.push_back({lineStart + i, j - i, col});
                i = j;
                continue;
            }

            // Block structure. Braces inside the entity header only open the
            // entity body; named blocks are pushed from the pending keyword.
            if (c == L'{') {
                if (!pendingBlock.empty()) {
                    blocks.push_back(pendingBlock);
                    pendingBlock.clear();
                }
                ++i;
                continue;
            }
            if (c == L'}') {
                if (!blocks.empty()) blocks.pop_back();
                ++i;
                continue;
            }
            ++i;
        }

        // Merge adjacent same-colour runs, then apply every non-default run.
        size_t t = 0;
        while (t < tokens.size()) {
            size_t u = t + 1;
            while (u < tokens.size() && tokens[u].color == tokens[t].color &&
                   tokens[u].start == tokens[u - 1].start + tokens[u - 1].len) {
                tokens[t].len += tokens[u].len;
                ++u;
            }
            if (tokens[t].color != kScriptText)
                ScriptApplyRange(hDetail, tokens[t].start, tokens[t].len, tokens[t].color);
            t = u;
        }

        if (eol == std::wstring::npos) break;
        pos = eol + 1;
    }
}

static std::wstring ScriptUtf8ToWide(const std::string& input) {
    if (input.empty()) return {};
    std::string src = input;
    if (src.size() >= 3 && (unsigned char)src[0] == 0xEF &&
        (unsigned char)src[1] == 0xBB && (unsigned char)src[2] == 0xBF) {
        src.erase(0, 3);   // UTF-8 BOM would show as a stray glyph in RichEdit
    }
    UINT cp = CP_UTF8;
    int n = MultiByteToWideChar(cp, 0, src.data(), (int)src.size(), nullptr, 0);
    if (n <= 0) {
        cp = CP_ACP;
        n = MultiByteToWideChar(cp, 0, src.data(), (int)src.size(), nullptr, 0);
    }
    if (n <= 0) return {};
    std::wstring out((size_t)n, L'\0');
    MultiByteToWideChar(cp, 0, src.data(), (int)src.size(), out.data(), n);
    return out;
}

static bool ScriptReadFileText(const std::string& path, std::string& out) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) return false;
    std::ostringstream ss;
    ss << ifs.rdbuf();
    out = ss.str();
    return true;
}

// Put UTF-8 source into the RichEdit pane: black background, Consolas white
// text, then colour every token. The text is normalised to single-LF line
// endings first so the highlighter's offsets and RichEdit's character positions
// agree (RichEdit counts each paragraph break as one character, even though it
// returns CRLF from WM_GETTEXT). The standard-EDIT fallback gets CRLF.
static void ScriptSetDetailText(HWND hDetail, const std::string& utf8) {
    if (!hDetail) return;
    const std::wstring wide = ScriptUtf8ToWide(utf8);
    std::wstring text;
    text.reserve(wide.size() + 64);
    for (size_t i = 0; i < wide.size(); ++i) {
        const wchar_t c = wide[i];
        if (c == L'\r') {
            if (i + 1 < wide.size() && wide[i + 1] == L'\n') ++i;
            text += L'\n';
        } else {
            text += c;
        }
    }

    const bool rich = ScriptRichEditAvailable();
    SendMessageW(hDetail, WM_SETREDRAW, FALSE, 0);
    if (rich) {
        SendMessageW(hDetail, EM_SETBKGNDCOLOR, 0, (LPARAM)RGB(0, 0, 0));
        SetWindowTextW(hDetail, text.c_str());
    } else {
        std::wstring crlf;
        crlf.reserve(text.size() + 64);
        for (wchar_t c : text) {
            if (c == L'\n') crlf += L"\r\n";
            else crlf += c;
        }
        SetWindowTextW(hDetail, crlf.c_str());
    }
    if (rich) {
        const LONG len = (LONG)text.size();
        CHARRANGE all = { 0, len };
        SendMessageW(hDetail, EM_EXSETSEL, 0, (LPARAM)&all);
        CHARFORMAT2W cf = {};
        cf.cbSize = sizeof(cf);
        cf.dwMask = CFM_FACE | CFM_SIZE | CFM_COLOR | CFM_BOLD | CFM_ITALIC;
        cf.dwEffects = 0;
        cf.yHeight = 200;              // 10 pt
        cf.crTextColor = kScriptText;
        wcscpy(cf.szFaceName, L"Consolas");
        SendMessageW(hDetail, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
        ScriptHighlightOzls(hDetail, text);
        CHARRANGE zero = { 0, 0 };
        SendMessageW(hDetail, EM_EXSETSEL, 0, (LPARAM)&zero);
    }
    SendMessageW(hDetail, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(hDetail, nullptr, TRUE);
    if (rich) SendMessageW(hDetail, EM_SCROLLCARET, 0, 0);
}

static void ScriptLoadDetailForSelection(HWND hDetail, int sel) {
    if (!hDetail) return;
    if (sel < 0 || sel >= (int)g_scripts.size()) {
        ScriptSetDetailText(hDetail, "");
        return;
    }
    const ScriptListEntry& e = g_scripts[sel];
    std::string source;
    if (!e.path.empty() && fs::exists(e.path) && ScriptReadFileText(e.path, source)) {
        ScriptSetDetailText(hDetail, source);
        return;
    }
    // Packaged def (or unreadable source): keep the formatted summary fallback.
    std::string summary;
    BuildScriptDetail(sel, summary);
    ScriptSetDetailText(hDetail, summary);
}

void RefreshScriptManager() {
    std::string keep;
    HWND list = g_editorPanels.hScriptMgr
        ? GetDlgItem((HWND)g_editorPanels.hScriptMgr, ID_SCRIPT_LIST) : nullptr;
    HWND detail = g_editorPanels.hScriptMgr
        ? GetDlgItem((HWND)g_editorPanels.hScriptMgr, ID_SCRIPT_DETAIL) : nullptr;
    if (list) {
        const int sel = (int)SendMessage(list, LB_GETCURSEL, 0, 0);
        if (sel >= 0 && sel < (int)g_scripts.size()) keep = g_scripts[sel].name;
    }

    ScanScriptFiles();   // repopulates the listbox via WM_USER + 50

    if (list && !keep.empty()) {
        // LB_RESETCONTENT drops the selection, and a programmatic LB_SETCURSEL
        // does not send LBN_SELCHANGE - so restore BOTH the row and the detail
        // text here. Without this a hot reload makes the next "Edit" act on a
        // different def while the detail pane still describes the old one.
        for (int i = 0; i < (int)g_scripts.size(); i++) {
            if (g_scripts[i].name != keep) continue;
            SendMessage(list, LB_SETCURSEL, i, 0);
            ScriptLoadDetailForSelection(detail, i);
            break;
        }
    }
}

void ShowScriptManager(bool show) {
    g_editorPanels.showScriptMgr = show;
    if (g_editorPanels.hScriptMgr) {
        // Reopening is also the moment a def created/edited OUTSIDE the editor
        // first becomes visible, so rescan rather than repainting a stale list.
        if (show) RefreshScriptManager();
        ShowWindow((HWND)g_editorPanels.hScriptMgr, show ? SW_SHOW : SW_HIDE);
    }
}

// Open the Script Manager on a def's source. Prefers the .ozls entry in the
// list (including parse-error files found by the filesystem fallback); when a
// PawnDefs-only pawn has no .ozls, shows its .cfg instead. Used by the Pawn
// Manager's double-click and context menu so a pawn's script is one gesture away.
bool OpenScriptForDef(const std::string& defName) {
    if (!g_editorPanels.hScriptMgr) return false;
    HWND hwnd = (HWND)g_editorPanels.hScriptMgr;
    if (s_scriptNewMode)
        SendMessage(hwnd, WM_COMMAND, ID_SCRIPT_NEWCANCEL, 0);
    ShowScriptManager(true);
    HWND list = GetDlgItem(hwnd, ID_SCRIPT_LIST);
    HWND detail = GetDlgItem(hwnd, ID_SCRIPT_DETAIL);
    if (!list || !detail) return false;

    int idx = -1;
    for (int i = 0; i < (int)g_scripts.size(); i++) {
        if (g_scripts[i].name == defName) { idx = i; break; }
    }
    if (idx >= 0) {
        SendMessage(list, LB_SETCURSEL, idx, 0);
        ScriptLoadDetailForSelection(detail, idx);
        SetForegroundWindow(hwnd);
        SetFocus(list);
        return true;
    }

    fs::path cfg = fs::current_path() / "GameData" / "Pawn" / "PawnDefs" / (defName + ".cfg");
    if (fs::exists(cfg)) {
        SendMessage(list, LB_SETCURSEL, (WPARAM)-1, 0);
        std::string source;
        if (ScriptReadFileText(cfg.string(), source)) {
            ScriptSetDetailText(detail, source);
            SetForegroundWindow(hwnd);
            SetFocus(list);
            return true;
        }
    }
    return false;
}

static LRESULT CALLBACK ScriptMgrProc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    static HWND hList = nullptr;
    static HWND hDetail = nullptr;

    // Reflow for the normal (list + detail) mode. The new-script form is a small
    // fixed dialog and is left alone. Called after every rebuild and on WM_SIZE.
    auto applyLayout = [&]() {
        RECT rc;
        GetClientRect(hwnd, &rc);
        HWND list = GetDlgItem(hwnd, ID_SCRIPT_LIST);
        HWND detail = GetDlgItem(hwnd, ID_SCRIPT_DETAIL);
        if (!list || !detail) return;

        const int m = 10, btnH = 28;
        const int top = 32;
        const int avail = rc.bottom - top - btnH - 3 * m;
        int listH = avail * 38 / 100;
        if (listH < 60) listH = 60;
        MoveWindow(list, m, top, rc.right - 2 * m, listH, TRUE);
        int detailH = avail - listH - 8;
        if (detailH < 40) detailH = 40;
        MoveWindow(detail, m, top + listH + 8, rc.right - 2 * m, detailH, TRUE);

        const int by = rc.bottom - m - btnH;
        struct Btn { int id; int w; };
        const Btn btns[] = {
            {ID_SCRIPT_EDIT, 70}, {ID_SCRIPT_PROPS, 80}, {ID_SCRIPT_NEW, 90},
            {ID_SCRIPT_CHILD, 80}, {ID_SCRIPT_DELETE, 70}, {ID_SCRIPT_RELOAD, 70}, {ID_SCRIPT_CLOSE, 70},
        };
        int x = m;
        for (const auto& b : btns) {
            if (HWND h = GetDlgItem(hwnd, b.id))
                MoveWindow(h, x, by, b.w, btnH, TRUE);
            x += b.w + 6;
        }
    };

    // Builds the panel contents for the current mode (normal / new-script form).
    // Destroy-and-rebuild follows the house PopulatePropertiesPanel pattern.
    auto buildPanel = [&]() {
        HWND child = GetWindow(hwnd, GW_CHILD);
        while (child) {
            HWND next = GetWindow(child, GW_HWNDNEXT);
            DestroyWindow(child);
            child = next;
        }
        hList = nullptr;
        hDetail = nullptr;
        SendMessage(hwnd, WM_SETREDRAW, FALSE, 0);
        if (s_scriptNewMode) {
            CreateLabel(hwnd, L"New Script Name:", 10, 14, 120, 20, 0);
            CreateWindowEx(WS_EX_CLIENTEDGE, L"EDIT", L"my_script",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                130, 10, 180, 22, hwnd, (HMENU)(INT_PTR)ID_SCRIPT_NEWNAME, g_hInst, nullptr);
            CreateLabel(hwnd, L"Type:", 10, 42, 120, 20, 0);
            HWND hCombo = CreateWindowEx(0, L"COMBOBOX", L"",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST,
                130, 38, 180, 200, hwnd, (HMENU)(INT_PTR)ID_SCRIPT_NEWTYPE, g_hInst, nullptr);
            const wchar_t* types[] = { L"weapon", L"pickup", L"pawn", L"skyzone", L"consumable", L"upgrade",
                                       L"game", L"campaign", L"sector", L"mission", L"objective", L"trigger", L"event" };
            for (auto* t : types) SendMessage(hCombo, CB_ADDSTRING, 0, (LPARAM)t);
            SendMessage(hCombo, CB_SETCURSEL, 0, 0);
            CreateButton(hwnd, L"Create", 320, 10, 90, 26, ID_SCRIPT_NEWCREATE);
            CreateButton(hwnd, L"Cancel", 320, 40, 90, 26, ID_SCRIPT_NEWCANCEL);
            CreateLabel(hwnd, L"Folder: the type's home under GameData (skyzones: the open world)  â€”  opened in your editor after creation.",
                        10, 72, 500, 20, 0);
        } else {
            CreateLabel(hwnd, L"LightningScript files (.ozls - GameData/ + packages):", 10, 10, 520, 20, 1);
            hList = CreateListBox(hwnd, 10, 32, 520, 170, ID_SCRIPT_LIST);
            const bool rich = ScriptRichEditAvailable();
            hDetail = CreateWindowExW(WS_EX_CLIENTEDGE, rich ? MSFTEDIT_CLASS : L"EDIT", L"",
                WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL | WS_TABSTOP |
                ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | ES_AUTOHSCROLL,
                10, 210, 520, 160, hwnd, (HMENU)(INT_PTR)ID_SCRIPT_DETAIL, g_hInst, nullptr);
            if (hDetail && rich)
                SendMessageW(hDetail, EM_SETBKGNDCOLOR, 0, (LPARAM)RGB(0, 0, 0));
            CreateButton(hwnd, L"Edit", 10, 378, 90, 28, ID_SCRIPT_EDIT);
            CreateButton(hwnd, L"Properties", 106, 378, 90, 28, ID_SCRIPT_PROPS);
            CreateButton(hwnd, L"New Script...", 202, 378, 110, 28, ID_SCRIPT_NEW);
            CreateButton(hwnd, L"Delete", 318, 378, 90, 28, ID_SCRIPT_DELETE);
            CreateButton(hwnd, L"Reload", 414, 378, 90, 28, ID_SCRIPT_RELOAD);
            CreateButton(hwnd, L"Close", 510, 378, 90, 28, ID_SCRIPT_CLOSE);
            CreateButton(hwnd, L"New Child", 606, 378, 90, 28, ID_SCRIPT_CHILD);
        }
        SendMessage(hwnd, WM_SETREDRAW, TRUE, 0);
        applyLayout();
        InvalidateRect(hwnd, nullptr, TRUE);
    };

    switch (msg) {
    case WM_CREATE:
        buildPanel();
        if (!s_scriptNewMode) {
            ScanScriptFiles();
            SendMessage(hwnd, WM_USER + 50, 0, 0); // fill list (hScriptMgr not set yet during WM_CREATE)
        }
        break;
    case WM_USER + 50: {
        if (s_scriptNewMode || !hList) break;
        SendMessage(hList, LB_RESETCONTENT, 0, 0);
        for (const auto& scr : g_scripts) {
            char line[320];
            snprintf(line, sizeof(line), "%s  [%s]%s", scr.name.c_str(), scr.typeName.c_str(),
                     scr.defIndex < 0 ? "  (parse error)" :
                     (scr.actionCount > 0 ? "" : "  (no actions)"));
            SendMessageA(hList, LB_ADDSTRING, 0, (LPARAM)line);
        }
        break;
    }
    case WM_COMMAND: {
        int id = LOWORD(w);
        if (id == ID_SCRIPT_CLOSE) {
            ShowScriptManager(false);
        } else if (id == ID_SCRIPT_NEW) {
            s_scriptNewMode = true;
            buildPanel();
        } else if (id == ID_SCRIPT_CHILD) {
            // A def that extends the selected one: the way to add an item, gear
            // piece, HUD button, bar or character fit without touching C++.
            const int sel = (int)SendMessage(hList, LB_GETCURSEL, 0, 0);
            auto& reg = LightningEntityRegistry::Instance();
            const EntityDef* parent = sel >= 0 && sel < (int)g_scripts.size()
                                          ? reg.Find(g_scripts[sel].name) : nullptr;
            if (!parent) {
                MessageBoxA(hwnd, "Select the definition to inherit from first.", "New Child", MB_OK);
                break;
            }
            // Next to the parent's source; a packaged parent has no folder here.
            const fs::path dir = fs::exists(parent->sourcePath)
                ? fs::path(parent->sourcePath).parent_path()
                : fs::current_path() / "GameData" / "Global" / "Defs";
            std::error_code ec;
            fs::create_directories(dir, ec);
            std::string name;
            fs::path out;
            for (int n = 1;; n++) {
                name = parent->name + "_" + std::to_string(n);
                out = dir / (name + ".ozls");
                if (!reg.Find(name) && !fs::exists(out)) break;
            }
            const std::string text = ozls::ChildTemplate(*parent, name);
            std::ofstream ofs(out, std::ios::binary);
            if (!ofs) {
                MessageBoxA(hwnd, ("Could not write: " + out.string()).c_str(), "New Child", MB_OK);
                break;
            }
            ofs << text;
            ofs.close();
            reg.ReloadFile(out.string());   // never Init(), see New Script below
            ScanScriptFiles();
            SendMessage(hwnd, WM_USER + 50, 0, 0);
            ShellExecuteA(hwnd, "open", out.string().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        } else if (id == ID_SCRIPT_NEWCANCEL) {
            s_scriptNewMode = false;
            buildPanel();
            ScanScriptFiles();
        } else if (id == ID_SCRIPT_NEWCREATE) {
            wchar_t nameBuf[128] = {0};
            GetWindowTextW(GetDlgItem(hwnd, ID_SCRIPT_NEWNAME), nameBuf, 128);
            char nameA[128] = {0};
            WideCharToMultiByte(CP_UTF8, 0, nameBuf, -1, nameA, 128, nullptr, nullptr);
            int typeSel = (int)SendMessage(GetDlgItem(hwnd, ID_SCRIPT_NEWTYPE), CB_GETCURSEL, 0, 0);
            static const char* types[] = { "weapon", "pickup", "pawn", "skyzone", "consumable", "upgrade",
                                           "game", "campaign", "sector", "mission", "objective", "trigger", "event" };
            const int typeCount = (int)(sizeof(types) / sizeof(types[0]));
            std::string type = (typeSel >= 0 && typeSel < typeCount) ? types[typeSel] : "pickup";
            std::string name = nameA;
            while (!name.empty() && (name.front() == ' ' || name.front() == '\t')) name.erase(0, 1);
            while (!name.empty() && (name.back() == ' ' || name.back() == '\t')) name.pop_back();
            for (auto& c : name) if (c == ' ' || c == '\\' || c == '/' || c == ':') c = '_';
            if (name.empty()) {
                MessageBoxA(hwnd, "Script name must not be empty.", "New Script", MB_OK);
                break;
            }
            // A skyzone def describes the open world's sky, so it is written next to
            // World.ozone - LoadWorldOverrides resolves world defs by their path.
            fs::path dir;
            if (type == "skyzone") {
                std::string worldDir = Editor_GetCurrentWorldDir();
                dir = worldDir.empty() ? (fs::current_path() / "GameData" / "Worlds")
                                       : fs::path(worldDir);
            } else {
                dir = fs::current_path() / "GameData" / ScriptFolderForType(type);
            }
            std::error_code ec;
            fs::create_directories(dir, ec);
            fs::path out = dir / (name + ".ozls");
            if (fs::exists(out)) {
                MessageBoxA(hwnd, ("Already exists: " + out.string()).c_str(), "New Script", MB_OK);
                break;
            }
            std::ofstream ofs(out, std::ios::binary);
            if (!ofs) {
                MessageBoxA(hwnd, ("Could not write: " + out.string()).c_str(), "New Script", MB_OK);
                break;
            }
            ofs << ScriptTemplate(name, type);
            ofs.close();
            // ReloadFile, never Init(): Init() rebuilds the registry containers
            // and can relocate every EntityDef, while LightningEntityManager
            // instances, SkyZoneNode::def and the open Properties panel hold raw
            // EntityDef* for the session. That is a use-after-free triggered from
            // the UI, and the hot-reload subsystem exists precisely to avoid it.
            LightningEntityRegistry::Instance().ReloadFile(out.string());
            if (g_editorPanels.hPawnMgr)
                SendMessage((HWND)g_editorPanels.hPawnMgr, WM_USER + 50, 0, 0);
            ShellExecuteA(hwnd, "open", out.string().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            s_scriptNewMode = false;
            buildPanel();
            ScanScriptFiles();
        } else if (id == ID_SCRIPT_REFRESH) {
            ScanScriptFiles();
        } else if (id == ID_SCRIPT_RELOAD) {
            // In-place per-file reload (see the New Script comment above).
            for (const auto& se : g_scripts)
                LightningEntityRegistry::Instance().ReloadFile(se.path);
            ScanScriptFiles();
            if (g_editorPanels.hPawnMgr)
                SendMessage((HWND)g_editorPanels.hPawnMgr, WM_USER + 50, 0, 0);
            OZ_INFO("Script registry reloaded (%zu defs)", g_scripts.size());
        } else if (id == ID_SCRIPT_DELETE) {
            int sel = (int)SendMessage(hList, LB_GETCURSEL, 0, 0);
            if (sel >= 0 && sel < (int)g_scripts.size()) {
                const ScriptListEntry& e = g_scripts[sel];
                if (!fs::exists(e.path)) {
                    MessageBoxA(hwnd,
                        "This script lives inside a package.\nEdit the source .ozls and repack to change it.",
                        "Delete Script", MB_OK | MB_ICONINFORMATION);
                    break;
                }
                std::string q = "Delete '" + e.name + "'?\n" + e.path;
                if (MessageBoxA(hwnd, q.c_str(), "Delete Script", MB_YESNO | MB_ICONWARNING) == IDYES) {
                    std::error_code ec;
                    fs::remove(e.path, ec);
                    // A deleted file removes the entry in place (see ReloadFile);
                    // Init() here would relocate every live EntityDef*.
                    LightningEntityRegistry::Instance().ReloadFile(e.path);
                    ScanScriptFiles();
                    if (g_editorPanels.hPawnMgr)
                        SendMessage((HWND)g_editorPanels.hPawnMgr, WM_USER + 50, 0, 0);
                }
            }
        } else if (id == ID_SCRIPT_EDIT ||
                   (id == ID_SCRIPT_LIST && HIWORD(w) == LBN_DBLCLK)) {
            int sel = (int)SendMessage(hList, LB_GETCURSEL, 0, 0);
            if (sel >= 0 && sel < (int)g_scripts.size()) {
                const std::string& p = g_scripts[sel].path;
                if (!fs::exists(p)) {
                    std::string msg = "Script is packaged (no editable source file):\n" + p +
                                      "\n\nEdit the GameData source .ozls and repack.";
                    MessageBoxA(hwnd, msg.c_str(), "Edit Script", MB_OK | MB_ICONINFORMATION);
                } else {
                    ShellExecuteA(hwnd, "open", p.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                }
            }
        } else if (id == ID_SCRIPT_PROPS ||
                   (id == ID_SCRIPT_LIST && HIWORD(w) == LBN_DBLCLK &&
                    SendMessage(hList, LB_GETCURSEL, 0, 0) < 0)) {
            // Open the Entity Properties panel on the selected def. Uses a
            // def-name target rather than a world-instance selection, so this
            // works for defs with no instance in the open world (Player.ozls).
            int sel = (int)SendMessage(hList, LB_GETCURSEL, 0, 0);
            if (sel >= 0 && sel < (int)g_scripts.size()) {
                const std::string& defName = g_scripts[sel].name;
                ShowDefPropertiesFor(defName);
            }
        } else if (id == ID_SCRIPT_LIST && HIWORD(w) == LBN_SELCHANGE) {
            int sel = (int)SendMessage(hList, LB_GETCURSEL, 0, 0);
            ScriptLoadDetailForSelection(hDetail ? hDetail : GetDlgItem(hwnd, ID_SCRIPT_DETAIL), sel);
        }
        break;
    }
    case WM_CTLCOLORSTATIC: {
        HDC hdc = (HDC)w;
        SetTextColor(hdc, RGB(235, 235, 235));
        SetBkColor(hdc, RGB(10, 10, 12));
        return (LRESULT)ScriptDarkBrush();
    }
    case WM_CTLCOLORLISTBOX: {
        HDC hdc = (HDC)w;
        SetTextColor(hdc, RGB(235, 235, 235));
        SetBkColor(hdc, RGB(0, 0, 0));
        return (LRESULT)ScriptDarkBrush();
    }
    case WM_ERASEBKGND: {
        RECT rc;
        GetClientRect(hwnd, &rc);
        FillRect((HDC)w, &rc, ScriptDarkBrush());
        return 1;
    }
    case WM_SIZE:
        applyLayout();
        break;
    case WM_GETMINMAXINFO:
        EnforceMinTrackSize(l, 620, 440);
        break;
    case WM_CLOSE:
        s_scriptNewMode = false;
        ShowScriptManager(false);
        break;
    case WM_DESTROY:
        g_editorPanels.hScriptMgr = nullptr;
        break;
    default:
        return DefWindowProc(hwnd, msg, w, l);
    }
    return 0;
}

