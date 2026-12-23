#include "LightningEntityRegistry.hpp"
#include "LightningScriptParser.hpp"
#include "EntityInherit.hpp"
#include "../Log.hpp"
#include "../Package/PackageAssetLoader.hpp"
#include <filesystem>
#include <fstream>
#include <algorithm>
#include <cctype>
#include <cstring>
#include <unordered_set>

namespace fs = std::filesystem;

// ---------------------------------------------------------------------------
// Init — scan packages + GameData/ for *.ozls files
// ---------------------------------------------------------------------------
void InitEntityContentSources() {
    // The package readers are what `System/Data` contributes: an installed
    // server has NO GameData tree, so without this its registry/log/report says
    // "loaded 0 entity definitions" and every packaged pickup/weapon/NPC def is
    // missing. Init() is idempotent (see PackageAssetLoader), so the client's
    // own startup call and this one cannot double-scan.
    PackageAssetLoader::Instance().Init();
}

void LightningEntityRegistry::Init() {
    InitEntityContentSources();
    m_defs.clear();
    m_allDefs.clear();
    // Every by-name lookup can resolve differently from here on.
    ++m_revision;
    // Init() produces the UNFILTERED view (every world's defs, last-writer-wins).
    // LoadWorldOverrides() re-establishes the world policy; until it runs there is
    // no world to filter against. ReloadFile() reads this.
    m_worldDir.clear();
    std::vector<std::string> contents;
    std::vector<std::string> paths;

    // Basenames already loaded from the filesystem; package copies of the same
    // file are skipped so defs are not duplicated (filesystem is authoritative).
    std::unordered_set<std::string> seenBasenames;

    // Scan GameData/ recursively for .ozls
    fs::path gd = fs::current_path() / "GameData";
    if (fs::exists(gd)) {
        for (auto& entry : fs::recursive_directory_iterator(gd)) {
            if (entry.is_regular_file()) {
                std::string ext = entry.path().extension().string();
                std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
                if (ext == ".ozls") {
                    std::ifstream file(entry.path());
                    if (file.is_open()) {
                        std::string content((std::istreambuf_iterator<char>(file)),
                                             std::istreambuf_iterator<char>());
                        contents.push_back(content);
                        paths.push_back(entry.path().string());
                        seenBasenames.insert(entry.path().filename().string());
                    }
                }
            }
        }
    }

    // Scan packages for .ozls entries (skip filesystem duplicates/dedup packages)
    std::vector<std::string> pkgFiles;
    PackageAssetLoader::Instance().ListAllFiles(pkgFiles);
    for (const auto& pkgPath : pkgFiles) {
        std::string ext = pkgPath.substr(pkgPath.rfind('.'));
        std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
        if (ext != ".ozls") continue;
        std::string base = pkgPath.substr(pkgPath.rfind('/') + 1);
        if (seenBasenames.count(base)) continue;
        seenBasenames.insert(base);
        size_t sz;
        const uint8_t* data = PackageAssetLoader::Instance().Find(pkgPath.c_str(), sz);
        if (data) {
            contents.push_back(std::string((const char*)data, sz));
            paths.push_back(pkgPath);
        }
    }

    // Parse all found .ozls files
    auto defs = LightningScriptParser::ParseAll(contents, paths);
    // Keep every parsed def so world-local defs with colliding names
    // (e.g. "zone_sky_0" in each world) stay resolvable by world dir.
    // Copy into m_allDefs BEFORE moving into the map (moved-from defs are empty).
    m_rawDefs = std::move(defs);
    Resolve();
    for (const auto& def : m_allDefs) {
        m_defs[def.name] = def;
    }

    OZ_INFO("LightningRegistry: loaded %zu entity definitions%s",
            m_defs.size(),
            m_defs.size() > 0 ? "" : " (no .ozls files found)");
}

// ---------------------------------------------------------------------------
// Find — look up by exact name
// ---------------------------------------------------------------------------
const EntityDef* LightningEntityRegistry::Find(const std::string& name) const {
    auto it = m_defs.find(name);
    if (it != m_defs.end()) return &it->second;
    return nullptr;
}

// ---------------------------------------------------------------------------
// FindByType — collect all defs of a given type (includes every world's defs)
// ---------------------------------------------------------------------------
void LightningEntityRegistry::FindByType(EntityType type, std::vector<const EntityDef*>& out) const {
    out.clear();
    for (auto& def : m_allDefs) {
        if (def.type == type && !def.isAbstract) out.push_back(&def);
    }
}

// ---------------------------------------------------------------------------
// Register — add or update a single definition (used by editor live reload)
// ---------------------------------------------------------------------------
bool LightningEntityRegistry::Register(const EntityDef& def) {
    if (def.name.empty() || def.type == EntityType::UNKNOWN) return false;
    ++m_revision;
    bool replaced = false;
    for (auto& d : m_rawDefs) {
        if (d.name == def.name) { d = def; replaced = true; break; }
    }
    if (!replaced) m_rawDefs.push_back(def);
    Resolve();
    // Republish everything built on this def, not only the def itself.
    for (const auto& d : m_allDefs)
        if (IsA(d, def.name)) m_defs[d.name] = d;
    return true;
}

// ---------------------------------------------------------------------------
// LoadWorldOverrides — make the by-name map world-correct
// ---------------------------------------------------------------------------
namespace {

std::string Slashes(std::string s) {
    std::replace(s.begin(), s.end(), '\\', '/');
    return s;
}

// Strip trailing separators so "…/Dust_Ravine/" and "…/Dust_Ravine" agree.
std::string StripTrailingSlash(std::string s) {
    while (!s.empty() && (s.back() == '/' || s.back() == '\\')) s.pop_back();
    return s;
}

// Compare two asset paths the way the two producers spell them: Init() records
// the absolute path from a filesystem_iterator, while the editor's watcher hands
// over a path built from the watched root. Normalise separators and case (the
// filesystem is case-insensitive on the only platform AngelEd builds for) and
// make both absolute so a relative spelling still matches.
bool SameAssetPath(const std::string& a, const std::string& b) {
    if (a.empty() || b.empty()) return false;
    auto norm = [](const std::string& s) {
        std::error_code ec;
        fs::path p = fs::absolute(fs::path(s), ec);
        std::string out = ec ? s : p.lexically_normal().string();
        for (auto& c : out) {
            if (c == '\\') c = '/';
            c = (char)::tolower((unsigned char)c);
        }
        return out;
    };
    return norm(a) == norm(b);
}

// The world NAME a def was parsed from, or "" when the def is global
// (a category folder such as Pawn/Pawns or Global/Gun, or a package)
// Comparing names rather than full paths keeps this working for the absolute
// paths the .ozls scanner records and for packaged worlds.
std::string WorldNameOfDef(const std::string& sourcePath) {
    std::string sp = Slashes(sourcePath);

    // Packaged worlds: System/Data/Zones/world_<Name>.ozone
    const size_t zones = sp.find("System/Data/Zones/world_");
    if (zones != std::string::npos) {
        sp = sp.substr(zones + std::strlen("System/Data/Zones/world_"));
        const size_t dot = sp.find_first_of(".\\");
        return (dot == std::string::npos) ? sp : sp.substr(0, dot);
    }

    static const char* kRoot = "GameData/Worlds/";
    const size_t at = sp.find(kRoot);
    if (at == std::string::npos)
        return "";
    sp = sp.substr(at + std::strlen(kRoot));
    const size_t slash = sp.find('/');
    return (slash == std::string::npos) ? sp : sp.substr(0, slash);
}

// TRUE when defs of this type are GLOBAL regardless of source path.
//
// The game hierarchy (`: game/: campaign/: sector/: mission/: objective`) and
// the named volume/event templates (`: trigger/: event`) are referenced by
// name from ANY world, so a source path inside GameData/Worlds/ (or an
// unexpected package layout) must not make them world-scoped — path-based
// classification (WorldNameOfDef) would otherwise drop them for every world
// except the one folder they happen to live in. Type-based classification is
// the authority here; path-based stays in effect for everything else.
bool IsGlobalDefType(EntityType t) {
    switch (t) {
        case EntityType::GAME:
        case EntityType::CAMPAIGN:
        case EntityType::SECTOR:
        case EntityType::MISSION:
        case EntityType::OBJECTIVE:
        case EntityType::TRIGGER:
        case EntityType::EVENT:
        case EntityType::ITEM:
        case EntityType::GEARSET:
        case EntityType::GEARRULES:
        case EntityType::EQUIPSLOT:
        case EntityType::HUDELEMENT:
        case EntityType::GEARFIT:
            return true;
        default:
            return false;
    }
}

// The world NAME a LoadWorld asset prefix refers to. Handles both
// "GameData/Worlds/<Name>/" and a direct .ozone path (editor playtest), whose
// world name is its containing folder.
std::string WorldNameFromPrefix(const std::string& assetPrefix) {
    const std::string s = StripTrailingSlash(Slashes(assetPrefix));
    static const char* kRoot = "GameData/Worlds/";
    const size_t at = s.find(kRoot);
    if (at != std::string::npos) {
        const std::string rest = s.substr(at + std::strlen(kRoot));
        const size_t slash = rest.find('/');
        return (slash == std::string::npos) ? rest : rest.substr(0, slash);
    }
    const size_t slash = s.find_last_of('/');
    if (slash == std::string::npos) return "";
    const std::string last = s.substr(slash + 1);
    if (last.find('.') != std::string::npos)
        return "";   // a bare filename, not a world directory
    return last;
}

} // namespace

void LightningEntityRegistry::LoadWorldOverrides(const std::string& worldDir) {
    m_worldDir = worldDir;
    ++m_revision;   // the world policy can promote/drop defs below
    const std::string want = WorldNameFromPrefix(worldDir);
    if (want.empty())
        return;

    int promoted = 0, dropped = 0;
    for (auto it = m_defs.begin(); it != m_defs.end(); ) {
        // Type-based classification first: game-hierarchy and trigger/event
        // defs are global no matter where they were parsed from (see
        // IsGlobalDefType). Path-based classification (WorldNameOfDef) applies
        // to the remaining, world-scoped types.
        if (IsGlobalDefType(it->second.type)) {
            ++it;
            continue;
        }
        const std::string owner = WorldNameOfDef(it->second.sourcePath);
        if (owner.empty() || owner == want) {   // global def, or already ours
            ++it;
            continue;
        }
        // This name is currently held by another world's def. Promote this
        // world's version if it defines the same name, otherwise remove it so
        // the other world cannot leak into this one.
        const EntityDef* mine = nullptr;
        for (const auto& d : m_allDefs) {
            if (d.name == it->first && WorldNameOfDef(d.sourcePath) == want) {
                mine = &d;
                break;
            }
        }
        if (mine) {
            it->second = *mine;
            ++promoted;
            ++it;
        } else {
            OZ_DEBUG("Registry: world '%s' does not define '%s'; dropping %s's copy",
                     want.c_str(), it->first.c_str(), owner.c_str());
            it = m_defs.erase(it);
            ++dropped;
        }
    }
    if (promoted || dropped)
        OZ_INFO("Registry: world overrides for '%s' (%d promoted, %d dropped)",
                want.c_str(), promoted, dropped);

    // The pass above can only RE-POINT names that are already in m_defs. A
    // previous world's load DROPS the names it does not define, and Init() is
    // startup-only - so without this, a name that only this world defines could
    // never reappear after one visit to another world. One linear scan; it also
    // makes a hot-reloaded def from a world you have not opened yet resolvable
    // the moment you open that world.
    std::unordered_set<std::string> missing;
    for (const auto& d : m_allDefs) {
        if (m_defs.count(d.name)) continue;
        const std::string owner = WorldNameOfDef(d.sourcePath);
        if (IsGlobalDefType(d.type) || owner.empty() || owner == want)
            missing.insert(d.name);
    }
    for (const auto& name : missing) RepublishName(name);
}

// ---------------------------------------------------------------------------
// RepublishName — re-derive one by-name entry from m_allDefs
// ---------------------------------------------------------------------------
bool LightningEntityRegistry::RepublishName(const std::string& name) {
    const std::string want = WorldNameFromPrefix(m_worldDir);

    // Last match wins, mirroring Init(). Crucially this loops m_allDefs rather
    // than trusting the current m_defs entry, so a definition that was replaced
    // on disk is picked up even when Init() would have ordered it differently.
    const EntityDef* best = nullptr;
    for (const auto& d : m_allDefs) {
        if (d.name != name) continue;
        if (!want.empty() && !IsGlobalDefType(d.type)) {
            const std::string owner = WorldNameOfDef(d.sourcePath);
            if (!owner.empty() && owner != want) continue;
        }
        best = &d;
    }

    if (best) {
        auto it = m_defs.find(name);
        if (it != m_defs.end()) it->second = *best;   // same node: Find() pointers stay valid
        else m_defs.emplace(name, *best);
        return true;
    }

    // Nothing visible for this world. Erase the by-name entry: leaving it would
    // keep a deleted definition spawnable. (A holder of a pointer to it is a
    // dangling reference, but the def is gone from the author's content, so
    // there is no correct value to hand back.)
    m_defs.erase(name);
    return false;
}

// ---------------------------------------------------------------------------
// Inheritance
// ---------------------------------------------------------------------------
void LightningEntityRegistry::Resolve() {
    m_allDefs = ozls::ResolveAll(m_rawDefs, [](const EntityDef& d) {
        return IsGlobalDefType(d.type) ? std::string() : WorldNameOfDef(d.sourcePath);
    });
}

bool LightningEntityRegistry::IsA(const EntityDef& def, const std::string& base) const {
    return ozls::DerivesFrom(m_allDefs, def, base);
}

void LightningEntityRegistry::FindDerived(const std::string& base,
                                          std::vector<const EntityDef*>& out) const {
    out.clear();
    for (const auto& kv : m_defs)
        if (!kv.second.isAbstract && kv.first != base && IsA(kv.second, base)) out.push_back(&kv.second);
    std::sort(out.begin(), out.end(),
              [](const EntityDef* a, const EntityDef* b) { return a->name < b->name; });
}

// ---------------------------------------------------------------------------
// ReloadFile — in-place hot reload of one loose .ozls file
// ---------------------------------------------------------------------------
LightningEntityRegistry::FileReload
LightningEntityRegistry::ReloadFile(const std::string& pathIn) {
    FileReload out;

    std::error_code ec;
    const fs::path abs = fs::absolute(fs::path(pathIn), ec);
    const std::string path = (ec ? fs::path(pathIn) : abs).lexically_normal().string();

    // What this file defines right now (a copy, so the parse-failure rollback
    // below does not need to touch the containers at all).
    std::vector<EntityDef> oldDefs;
    for (const auto& d : m_rawDefs)
        if (SameAssetPath(d.sourcePath, path)) oldDefs.push_back(d);
    std::vector<std::string> oldNames;
    oldNames.reserve(oldDefs.size());
    for (const auto& d : oldDefs) oldNames.push_back(d.name);

    std::string content;
    {
        std::ifstream file(path, std::ios::binary);
        if (file.is_open())
            content.assign((std::istreambuf_iterator<char>(file)),
                            std::istreambuf_iterator<char>());
    }

    std::vector<EntityDef> fresh;
    if (!content.empty())
        fresh = LightningScriptParser::ParseAll({content}, {path});

    // A non-empty file that yields no def is a PARSE ERROR (a half-typed entity,
    // a syntax mistake), not a deletion: keep the last good definition. An empty
    // or missing file is a deliberate disable and falls through to the removal
    // path. Nothing has been mutated at this point.
    if (!content.empty() && fresh.empty() && !oldDefs.empty()) {
        OZ_WARN("Registry: '%s' no longer parses; keeping the previous definition",
                path.c_str());
        out.ok = false;
        return out;
    }

    // Replace this file's entries.
    for (auto it = m_rawDefs.begin(); it != m_rawDefs.end(); ) {
        if (SameAssetPath(it->sourcePath, path)) it = m_rawDefs.erase(it);
        else ++it;
    }
    std::vector<std::string> newNames;
    newNames.reserve(fresh.size());
    for (auto& d : fresh) {
        d.sourcePath = path;
        newNames.push_back(d.name);
        m_rawDefs.push_back(std::move(d));
    }
    Resolve();

    // Names this edit could have changed, in a stable order for the log.
    std::vector<std::string> names = oldNames;
    names.insert(names.end(), newNames.begin(), newNames.end());
    // A changed base changes every def that extends it.
    const size_t own = names.size();
    for (const auto& d : m_allDefs)
        for (size_t i = 0; i < own; i++)
            if (d.name != names[i] && IsA(d, names[i])) { names.push_back(d.name); break; }
    std::sort(names.begin(), names.end());
    names.erase(std::unique(names.begin(), names.end()), names.end());

    auto has = [](const std::vector<std::string>& v, const std::string& n) {
        return std::find(v.begin(), v.end(), n) != v.end();
    };
    for (const auto& n : names) {
        const bool visible = RepublishName(n);
        const bool was = has(oldNames, n);
        const bool is  = has(newNames, n);
        if (is && !was) out.added.push_back(n);
        else if (was && !is) {
            // Another file may still define the same name; only a name with no
            // surviving candidate is actually gone from the registry.
            if (visible) out.changed.push_back(n);
            else         out.removed.push_back(n);
        } else if (visible) {
            out.changed.push_back(n);
        }
    }

    out.ok = true;
    ++m_revision;   // one bump covers every name this file added/changed/removed
    OZ_INFO("Registry: reloaded '%s' (%zu added, %zu changed, %zu removed)",
            path.c_str(), out.added.size(), out.changed.size(), out.removed.size());
    return out;
}
