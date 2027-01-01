// ============================================================================
// PawnPanel.cpp
//
// FRAGMENT - not a standalone translation unit. Included by ../UiShell.cpp,
// which is the single TU for the whole UI layer. That is deliberate: see
// UiShell.cpp for why the layer is built as a unity build rather than as 16
// separate objects.
// ============================================================================

#include <set>

// =====================================================================
// Pawn Manager â€” Hierarchical Tree View
// =====================================================================
static const int ID_PAWN_CLOSE     = 100;
static const int ID_PAWN_SPAWN     = 103;
static const int ID_PAWN_REFRESH   = 104;
static const int ID_PAWN_SHOW_HIDDEN = 106;
static const int ID_PAWN_TREE      = 105;
// Context menu on an Actor-Hierarchy leaf (right-click Properties / Open Script).
static const int ID_PAWN_CTX_PROPS  = 120;
static const int ID_PAWN_CTX_SCRIPT = 121;
static const int ID_PAWN_CTX_SPAWN  = 122;

static HTREEITEM AddTreeItem(HWND hTree, HTREEITEM hParent, const wchar_t* text, LPARAM lParam) {
    TVINSERTSTRUCTW tvis = {};
    tvis.hParent = hParent;
    tvis.hInsertAfter = TVI_LAST;
    tvis.itemex.mask = TVIF_TEXT | TVIF_PARAM;
    tvis.itemex.pszText = const_cast<wchar_t*>(text);
    tvis.itemex.lParam = lParam;
    return (HTREEITEM)SendMessage(hTree, TVM_INSERTITEMW, 0, (LPARAM)&tvis);
}

// Recursive tree filler. File scope, NOT a static member of a function-local
// struct: PopulateTreeView() rebuilt the whole tree on ID_PAWN_SHOW_HIDDEN and
// needed the same helper, and a struct declared inside PopulateTreeView was
// invisible from PawnMgrProc, so that call failed to compile.
static void AddChildren(HWND hTree, HTREEITEM hParent, const PawnTreeNode& node) {
    for (const auto& child : node.children) {
        std::wstring wlabel(child.label.begin(), child.label.end());
        // lParam encodes type + defName: "type|defName" or just "leaf|defName" or "category|"
        std::string paramStr = child.typeTag + "|" + child.defName;
        // Owned by the treeview and released with it (TVN_DESTROYED /
        // TVM_DELETEITEM reclaim it). Freed explicitly when the item is removed
        // via the destroy callback in InitActorHierarchy.
        LPARAM lParam = (LPARAM)_strdup(paramStr.c_str());
        HTREEITEM hItem = AddTreeItem(hTree, hParent, wlabel.c_str(), lParam);
        if (child.isExpanded)
            SendMessage(hTree, TVM_EXPAND, TVE_EXPAND, (LPARAM)hItem);
        AddChildren(hTree, hItem, child);
    }
}

// ---------------------------------------------------------------------------
// Tree state capture/restore
// ---------------------------------------------------------------------------
static std::string TreeLabelPath(const std::string& parent, const std::string& label) {
    return parent.empty() ? label : parent + '\x1f' + label;
}

static bool TreeItemText(HWND hTree, HTREEITEM hItem, std::wstring& text, UINT& state) {
    wchar_t buf[256] = {};
    TVITEMW item = {};
    item.hItem = hItem;
    item.mask = TVIF_HANDLE | TVIF_TEXT | TVIF_STATE;
    item.stateMask = TVIS_EXPANDED | TVIS_SELECTED;
    item.pszText = buf;
    item.cchTextMax = 256;
    if (!SendMessage(hTree, TVM_GETITEMW, 0, (LPARAM)&item)) return false;
    text.assign(buf);
    state = item.state;
    return true;
}

static void CaptureTreeState(HWND hTree, HTREEITEM hItem, const std::string& parent,
                             std::string& selected, std::set<std::string>& expanded) {
    for (HTREEITEM h = (HTREEITEM)SendMessage(hTree, TVM_GETNEXTITEM,
                 hItem ? TVGN_CHILD : TVGN_ROOT, (LPARAM)hItem);
         h;
         h = (HTREEITEM)SendMessage(hTree, TVM_GETNEXTITEM, TVGN_NEXT, (LPARAM)h)) {
        std::wstring wtext;
        UINT state = 0;
        if (!TreeItemText(hTree, h, wtext, state)) continue;
        const std::string path = TreeLabelPath(parent, std::string(wtext.begin(), wtext.end()));
        if (state & TVIS_EXPANDED) expanded.insert(path);
        if (state & TVIS_SELECTED) selected = path;
        CaptureTreeState(hTree, h, path, selected, expanded);
    }
}

static void RestoreTreeState(HWND hTree, HTREEITEM hItem, const std::string& parent,
                             const std::string& selected, const std::set<std::string>& expanded,
                             bool& selectedDone) {
    for (HTREEITEM h = (HTREEITEM)SendMessage(hTree, TVM_GETNEXTITEM,
                 hItem ? TVGN_CHILD : TVGN_ROOT, (LPARAM)hItem);
         h;
         h = (HTREEITEM)SendMessage(hTree, TVM_GETNEXTITEM, TVGN_NEXT, (LPARAM)h)) {
        std::wstring wtext;
        UINT state = 0;
        if (!TreeItemText(hTree, h, wtext, state)) continue;
        const std::string path = TreeLabelPath(parent, std::string(wtext.begin(), wtext.end()));
        if (expanded.count(path))
            SendMessage(hTree, TVM_EXPAND, TVE_EXPAND, (LPARAM)h);
        if (!selectedDone && path == selected) {
            SendMessage(hTree, TVM_SELECTITEM, TVGN_CARET, (LPARAM)h);
            selectedDone = true;
        }
        RestoreTreeState(hTree, h, path, selected, expanded, selectedDone);
    }
}

static void PopulateTreeView(HWND hTree) {
    // The panel rebuilds on Refresh AND on a hot reload of a def file. Tearing
    // every item out used to collapse the whole Actor hierarchy and drop the
    // selection, so an unrelated .ozls save looked like the panel had reset
    // itself. Capture expansion + selection by LABEL PATH first.
    //
    // Path, not lParam: lParam is "type|defName" and is not unique (a pickup and
    // a weapon can share a name), while a path also survives an unrelated
    // sibling appearing or disappearing.
    std::string selected;
    std::set<std::string> expanded;
    CaptureTreeState(hTree, nullptr, "", selected, expanded);

    SendMessage(hTree, TVM_DELETEITEM, 0, (LPARAM)TVI_ROOT);
    PawnTreeNode root = BuildPawnTree();
    AddChildren(hTree, TVI_ROOT, root);
    // Expand root
    HTREEITEM hRoot = (HTREEITEM)SendMessage(hTree, TVM_GETNEXTITEM, TVGN_ROOT, 0);
    if (hRoot) SendMessage(hTree, TVM_EXPAND, TVE_EXPAND, (LPARAM)hRoot);

    bool selectedDone = false;
    RestoreTreeState(hTree, nullptr, "", selected, expanded, selectedDone);
}

void ShowPawnManager(bool show) {
    g_editorPanels.showPawnMgr = show;
    if (g_editorPanels.hPawnMgr)
        ShowWindow((HWND)g_editorPanels.hPawnMgr, show ? SW_SHOW : SW_HIDE);
}

void RefreshPawnManager() {
    if (g_editorPanels.hPawnMgr)
        SendMessage((HWND)g_editorPanels.hPawnMgr, WM_USER + 50, 0, 0);
}

// Split a tree item's "typeTag|defName" lParam into its two parts WITHOUT
// mutating the stored buffer (mutating it broke every spawn after the first).
static void SplitTreeParam(const char* paramStr, std::string& typeTag, std::string& defName) {
    typeTag.clear();
    defName.clear();
    if (!paramStr) return;
    const char* pipe = strchr(paramStr, '|');
    if (!pipe) { typeTag = paramStr; return; }
    typeTag.assign(paramStr, pipe - paramStr);
    defName = pipe + 1;
}

void PawnManagerAddPawn(const char*, const char*) {
    // Legacy no-op â€” defs managed by PawnSystem
}

PawnTreeNode BuildPawnTree() {
    PawnTreeNode root;
    root.label = "Actor";
    root.isExpanded = true;

    // Pawn branch
    PawnTreeNode pawnBranch;
    pawnBranch.label = "Pawn";
    pawnBranch.isExpanded = true;
    pawnBranch.typeTag = "category";

    // PlayerPawn sub-branch
    PawnTreeNode playerBranch;
    playerBranch.label = "PlayerPawn";
    playerBranch.isExpanded = false;
    playerBranch.typeTag = "category";
    PawnTreeNode omegaPlayer;
    omegaPlayer.label = "AngelPlayer";
    omegaPlayer.defName = "AngelPlayer";  // Special: not in defs
    omegaPlayer.typeTag = "playerstart";
    playerBranch.children.push_back(omegaPlayer);
    pawnBranch.children.push_back(playerBranch);

    // EnemyPawn branch â€” populated from PawnSystem registered defs
    PawnTreeNode enemyBranch;
    enemyBranch.label = "EnemyPawn";
    enemyBranch.isExpanded = true;
    enemyBranch.typeTag = "category";
    const auto& defs = PawnSystem::Instance().GetDefs();
    for (const auto& def : defs) {
        PawnTreeNode leaf;
        leaf.label = def.name;
        leaf.defName = def.name;
        leaf.typeTag = "enemy";
        enemyBranch.children.push_back(leaf);
    }
    pawnBranch.children.push_back(enemyBranch);

    // InventoryPawn branch â€” pickups (data-driven from LightningScript entity registry)
    PawnTreeNode invBranch;
    invBranch.label = "InventoryPawn";
    invBranch.isExpanded = false;
    invBranch.typeTag = "category";

    PawnTreeNode pickupBranch;
    pickupBranch.label = "Pickups";
    pickupBranch.isExpanded = false;
    pickupBranch.typeTag = "category";
    {
        std::vector<const EntityDef*> pickupDefs;
        LightningEntityRegistry::Instance().FindByType(EntityType::PICKUP, pickupDefs);
        for (auto* def : pickupDefs) {
            PawnTreeNode leaf;
            leaf.label = def->name;
            leaf.defName = def->name;
            leaf.typeTag = "pickup";
            pickupBranch.children.push_back(leaf);
        }
    }
    invBranch.children.push_back(pickupBranch);

    // Weapons branch â€” weapon .ozls defs; placing one creates a weapon pickup
    // (world files represent weapons as `pickup <weaponDefName>`).
    PawnTreeNode weaponBranch;
    weaponBranch.label = "Weapons";
    weaponBranch.isExpanded = false;
    weaponBranch.typeTag = "category";
    {
        std::vector<const EntityDef*> weaponDefs;
        LightningEntityRegistry::Instance().FindByType(EntityType::WEAPON, weaponDefs);
        for (auto* def : weaponDefs) {
            PawnTreeNode leaf;
            leaf.label = def->name;
            leaf.defName = def->name;
            leaf.typeTag = "pickup";
            weaponBranch.children.push_back(leaf);
        }
    }
    pawnBranch.children.push_back(invBranch);
    pawnBranch.children.push_back(weaponBranch);

    // Volume & Node Markers branch
    PawnTreeNode volBranch;
    volBranch.label = "Volume & Node Markers";
    volBranch.isExpanded = false;
    volBranch.typeTag = "category";

    PawnTreeNode psNode;
    psNode.label = "PlayerStartNode";
    psNode.defName = "PlayerStartNode";
    psNode.typeTag = "playerstart";
    volBranch.children.push_back(psNode);

    PawnTreeNode emitBranch;
    emitBranch.label = "EmitterNode";
    emitBranch.isExpanded = false;
    emitBranch.typeTag = "category";
    const char* emitTypes[] = {"SoundEmitter", "MusicEmitter"};
    for (auto& et : emitTypes) {
        PawnTreeNode leaf;
        leaf.label = et;
        leaf.defName = et;
        leaf.typeTag = "emitter";
        emitBranch.children.push_back(leaf);
    }
    volBranch.children.push_back(emitBranch);

    PawnTreeNode zoneBranch;
    zoneBranch.label = "ZoneVolumeNode";
    zoneBranch.isExpanded = false;
    zoneBranch.typeTag = "category";
    const char* zoneTypes[] = {"ZONE_WATER", "ZONE_LADDER", "ZONE_SKY", "ZONE_REVERB",
                               "ZONE_GAMEPLAY_SOUND", "ZONE_GRAVITY", "ZONE_CRT"};
    for (auto& zt : zoneTypes) {
        PawnTreeNode leaf;
        leaf.label = zt;
        leaf.defName = zt;
        leaf.typeTag = "zone";
        zoneBranch.children.push_back(leaf);
    }
    volBranch.children.push_back(zoneBranch);

    // GameEngine.Mesh branch â€” places the model currently selected in the
    // Model Browser as a Mesh.Static / Mesh.Skeletal world object.
    PawnTreeNode meshBranch;
    meshBranch.label = "GameEngine.Mesh";
    meshBranch.isExpanded = false;
    meshBranch.typeTag = "category";
    {
        PawnTreeNode s;
        s.label = "Mesh.Static";
        s.defName = "Mesh.Static";
        s.typeTag = "mesh_static";
        meshBranch.children.push_back(s);
        PawnTreeNode k;
        k.label = "Mesh.Skeletal";
        k.defName = "Mesh.Skeletal";
        k.typeTag = "mesh_skeletal";
        meshBranch.children.push_back(k);
    }
    volBranch.children.push_back(meshBranch);

    // GameEngine.Light â€” light nodes. Placement writes an OZONE
    // `light <point|spot|directional>` line; every other property (colour,
    // intensity, radius, effect, flare, corona, spot cone) lives in the
    // Entity Properties panel on the selected light.
    PawnTreeNode lightBranch;
    lightBranch.label = "GameEngine.Light";
    lightBranch.isExpanded = false;
    lightBranch.typeTag = "category";
    {
        struct { const char* label; const char* defName; const char* typeTag; } lightLeaves[] = {
            { "Light.Directional", "Light.Directional", "light_directional" },
            { "Light.Point",       "Light.Point",       "light_point" },
            { "Light.Spot",        "Light.Spot",        "light_spot" },
        };
        for (auto& ll : lightLeaves) {
            PawnTreeNode leaf;
            leaf.label = ll.label;
            leaf.defName = ll.defName;
            leaf.typeTag = ll.typeTag;
            lightBranch.children.push_back(leaf);
        }
    }
    volBranch.children.push_back(lightBranch);

    // GameEngine.ParticleEmitter â€” local 3D particles (fire/sparks/smoke)
    PawnTreeNode particleLeaf;
    particleLeaf.label = "ParticleEmitter";
    particleLeaf.defName = "ParticleEmitter";
    particleLeaf.typeTag = "particle";
    volBranch.children.push_back(particleLeaf);

    // GameEngine.PathNode â€” NPC patrol waypoint
    PawnTreeNode pathLeaf;
    pathLeaf.label = "PathNode";
    pathLeaf.defName = "PathNode";
    pathLeaf.typeTag = "pathnode";
    volBranch.children.push_back(pathLeaf);

    // WindZone â€” foliage sway region
    PawnTreeNode windLeaf;
    windLeaf.label = "WindZone";
    windLeaf.defName = "WindZone";
    windLeaf.typeTag = "windzone";
    volBranch.children.push_back(windLeaf);

    pawnBranch.children.push_back(volBranch);

    // Metadata-only defs (EntityType::GAMETYPE). Not placeable; shown only
    // when the Pawn Manager's "Show Hidden" toggle is on so the tree stays
    // focused on placeable actors by default.
    if (g_editorPanels.showHidden) {
        PawnTreeNode metaBranch;
        metaBranch.label = "Metadata";
        metaBranch.isExpanded = false;
        metaBranch.typeTag = "category";
        std::vector<const EntityDef*> metaDefs;
        LightningEntityRegistry::Instance().FindByType(EntityType::GAMETYPE, metaDefs);
        for (auto* def : metaDefs) {
            PawnTreeNode leaf;
            leaf.label = def->name + " [metadata]";
            leaf.defName = def->name;
            leaf.typeTag = "metadata";
            metaBranch.children.push_back(leaf);
        }
        pawnBranch.children.push_back(metaBranch);
    }

    root.children.push_back(pawnBranch);
    return root;
}

// Map an Actor-Hierarchy typeTag to the event kind that places it.
//
// This is the whole placement vocabulary. An unrecognised tag falls through to
// SpawnPawn, which reproduces the old trailing `else { ps.Spawn(pos, defName); }`.
// That default is deliberate: an unknown tag used to spawn a pawn rather than do
// nothing, and silently refusing would be a behaviour change nobody asked for.
static ed::Ev PlacementKindForTag(const std::string& typeTag) {
    if (typeTag == "enemy")                            return ed::Ev::SpawnPawn;
    if (typeTag == "pickup")                           return ed::Ev::SpawnPickup;
    if (typeTag == "playerstart")                      return ed::Ev::SpawnPlayerStart;
    if (typeTag == "emitter")                          return ed::Ev::SpawnEmitter;
    if (typeTag == "zone")                             return ed::Ev::SpawnZone;
    if (typeTag == "mesh_static" || typeTag == "mesh_skeletal")
                                                      return ed::Ev::SpawnMesh;
    if (typeTag == "light_point" || typeTag == "light_spot" ||
        typeTag == "light_directional")                return ed::Ev::SpawnLight;
    if (typeTag == "particle")                         return ed::Ev::SpawnParticleEmitter;
    if (typeTag == "pathnode")                         return ed::Ev::SpawnPathNode;
    if (typeTag == "windzone")                         return ed::Ev::SpawnWindZone;
    return ed::Ev::SpawnPawn;
}

// Zone def name -> ZoneType. The six placeable zone kinds; ZONE_PORTAL has no
// placement leaf because portals are a separate entity (`portal` lines from
// ZoneManager), not a zone volume an author picks from this tree.
static int ZoneTypeForDef(const std::string& defName) {
    if (defName == "ZONE_LADDER")         return (int)ZoneType::ZONE_LADDER;
    if (defName == "ZONE_SKY")            return (int)ZoneType::ZONE_SKY;
    if (defName == "ZONE_REVERB")         return (int)ZoneType::ZONE_REVERB;
    if (defName == "ZONE_GAMEPLAY_SOUND") return (int)ZoneType::ZONE_GAMEPLAY_SOUND;
    if (defName == "ZONE_GRAVITY")        return (int)ZoneType::ZONE_GRAVITY;
    if (defName == "ZONE_CRT")            return (int)ZoneType::ZONE_CRT;
    return (int)ZoneType::ZONE_WATER;
}

// Light def name -> LitLightType.
static int LightTypeForDef(const std::string& defName) {
    if (defName == "Light.Spot")        return (int)LitLightType::SPOT;
    if (defName == "Light.Directional") return (int)LitLightType::DIRECTIONAL;
    return (int)LitLightType::POINT;
}

// Post a placement request for the currently selected Actor-Hierarchy leaf.
//
// The panel VALIDATES and POSTS; it no longer mutates the world. Everything that used
// to be a PawnSystem call from this file is now an ed::Spawn* event carrying its own
// position, so a tree rebuild or a selection change between the click and the frame
// cannot place a different entity. See Wiki/Editor-Architecture-Refactor.md, Invariants:
// "A panel posts an event; it never mutates the world directly."
//
// The validation deliberately stays HERE and stays synchronous: the caller drives a
// failure MessageBox off this function's return value, and a queued event cannot report
// back. So the panel answers "is this spawnable?" and ApplyPlacementSpawns answers
// "place it" - which is why the handler cannot fail on a bad key.
//
// Returns false when nothing could be posted: a category is selected, a metadata-only
// def was chosen, or no model is selected for a mesh.
static bool SpawnSelectedPawnTreeItem(HWND hTree) {
    TVITEMW item;
    item.hItem = (HTREEITEM)SendMessage(hTree, TVM_GETNEXTITEM, TVGN_CARET, 0);
    item.mask = TVIF_PARAM;
    if (!item.hItem || !SendMessage(hTree, TVM_GETITEMW, 0, (LPARAM)&item))
        return false;

    std::string typeTag, defName;
    SplitTreeParam((const char*)item.lParam, typeTag, defName);
    if (defName.empty()) return false;

    // Metadata-only defs (EntityType::GAMETYPE) are not placeable. Clicking one is a
    // no-op: no OZONE export entry, no placement.
    if (typeTag == "metadata") return false;

    ed::Ev kind = PlacementKindForTag(typeTag);
    ed::SpawnDesc d;
    d.key = defName;

    // spawnPos is refreshed from the camera aim point once per frame in Main.cpp, so
    // capturing it here captures where the user was looking when they clicked. There
    // is no separate "ghost position" - the camera aim point IS the placement point.
    d.at.x = g_editorPanels.spawnPos[0];
    d.at.y = g_editorPanels.spawnPos[1];
    d.at.z = g_editorPanels.spawnPos[2];

    if (kind == ed::Ev::SpawnZone) {
        d.kind  = ZoneTypeForDef(defName);
        d.at.w = 4.0f; d.at.h = 2.0f; d.at.d = 4.0f;        // half-extents
    } else if (kind == ed::Ev::SpawnWindZone) {
        d.at.w = 5.0f; d.at.h = 5.0f; d.at.d = 5.0f;        // half-extents
    } else if (kind == ed::Ev::SpawnMesh) {
        // The mesh PATH and the skeletal flag are resolved here, from the same
        // selectedModel the Model Browser owns, rather than sent as an index for the
        // handler to resolve later against a list that may since have been rebuilt.
        int idx = g_editorPanels.selectedModel;
        if (idx < 0 || idx >= (int)g_editorPanels.modelEntries.size()) return false;
        d.key = g_editorPanels.modelEntries[idx].path;
        d.skeletal = (typeTag == "mesh_skeletal");
        d.at.yaw = 0.0f;
    } else if (kind == ed::Ev::SpawnLight) {
        d.lightType = LightTypeForDef(defName);
    }

    ed::EventBus::instance().post(kind, d);
    return true;
}

// Read a tree item's "typeTag|defName" lParam. Returns false for a category or
// an unreadable item.
static bool PawnTreeItemParam(HWND hTree, HTREEITEM hItem,
                              std::string& typeTag, std::string& defName) {
    typeTag.clear();
    defName.clear();
    if (!hTree || !hItem) return false;
    TVITEMW item = {};
    item.hItem = hItem;
    item.mask = TVIF_PARAM;
    if (!SendMessage(hTree, TVM_GETITEMW, 0, (LPARAM)&item)) return false;
    SplitTreeParam((const char*)item.lParam, typeTag, defName);
    return true;
}

// The def whose Properties / script a leaf opens. A player start is placed as
// the "AngelPlayer" pseudo-leaf but its def is Player.ozls.
static std::string LeafDefName(const std::string& typeTag, const std::string& defName) {
    if (typeTag == "playerstart") return "Player";
    return defName;
}

// Leaves backed by an .ozls def (or a PawnDefs/*.cfg fallback) can open
// Properties and a script. Categories and engine-only markers cannot.
static bool LeafHasDef(const std::string& typeTag, const std::string& defName) {
    if (defName.empty()) return false;
    if (typeTag == "playerstart") return true;   // the Player def
    if (typeTag == "pickup" || typeTag == "metadata")
        return LightningEntityRegistry::Instance().Find(defName) != nullptr;
    if (typeTag == "enemy") {
        // EnemyPawn leaves come from PawnDefs/*.cfg; most also have a script def.
        if (LightningEntityRegistry::Instance().Find(defName) != nullptr) return true;
        for (const auto& pd : PawnSystem::Instance().GetDefs())
            if (pd.name == defName) return true;
        return fs::exists(fs::current_path() / "GameData" / "Pawn" / "PawnDefs" / (defName + ".cfg"));
    }
    return false;
}

static void ShowPawnLeafMenu(HWND hwnd, HWND hTree, HTREEITEM hItem, POINT screenPt) {
    if (!hItem) return;
    SendMessage(hTree, TVM_SELECTITEM, TVGN_CARET, (LPARAM)hItem);
    std::string typeTag, defName;
    if (!PawnTreeItemParam(hTree, hItem, typeTag, defName) || !LeafHasDef(typeTag, defName))
        return;

    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, ID_PAWN_CTX_PROPS, L"Properties");
    AppendMenuW(menu, MF_STRING, ID_PAWN_CTX_SCRIPT, L"Open Script");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, ID_PAWN_CTX_SPAWN, L"Spawn Selected");
    SetMenuDefaultItem(menu, ID_PAWN_CTX_PROPS, FALSE);

    // TrackPopupMenu dismisses itself immediately unless its owner is foreground.
    SetForegroundWindow(hwnd);
    const int cmd = (int)TrackPopupMenu(menu,
        TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_LEFTALIGN, screenPt.x, screenPt.y, 0, hwnd, nullptr);
    DestroyMenu(menu);
    PostMessage(hwnd, WM_NULL, 0, 0);

    const std::string target = LeafDefName(typeTag, defName);
    if (cmd == ID_PAWN_CTX_PROPS) {
        ShowDefPropertiesFor(target);
    } else if (cmd == ID_PAWN_CTX_SCRIPT) {
        if (!OpenScriptForDef(target)) {
            MessageBoxA(hwnd, ("No script source found for '" + defName + "'.").c_str(),
                        "Open Script", MB_OK | MB_ICONINFORMATION);
        }
    } else if (cmd == ID_PAWN_CTX_SPAWN) {
        if (!SpawnSelectedPawnTreeItem(hTree)) {
            MessageBoxA(hwnd, "Select a leaf (and, for meshes, a model in the\n"
                              "Model Browser) before spawning.", "Spawn", MB_OK | MB_ICONINFORMATION);
        }
    }
}

// Lay the Actor-Hierarchy controls out to fill the current client area so the
// tree (and buttons) track window resizes.
//
// The "Show Hidden" checkbox was created with a hard-coded rect and never passed in
// here, so on WM_SIZE it stayed at y=228 while the tree and the three buttons all
// re-flowed to y = 41 + treeH - a visible 9px desync at the default size. It also
// shared its control ID (105) with the treeview, so it could not be addressed at all.
static void LayoutPawnMgr(HWND hwnd, HWND hLabel, HWND hTree, HWND hShowHidden,
                          HWND hSpawn, HWND hRefresh, HWND hClose) {
    if (!hwnd) return;
    RECT rc; GetClientRect(hwnd, &rc);
    int W = rc.right - rc.left, H = rc.bottom - rc.top;
    if (hLabel) MoveWindow(hLabel, 10, 10, W - 20, 20, TRUE);
    int top = 35, btnH = 26, pad = 10;
    int treeH = H - top - (btnH + 12) - pad;
    if (treeH < 60) treeH = 60;
    if (hTree) MoveWindow(hTree, 10, top, W - 28, treeH, TRUE);
    int by = top + treeH + 6;
    if (hSpawn)   MoveWindow(hSpawn,   10, by, 110, btnH, TRUE);
    if (hRefresh) MoveWindow(hRefresh, 128, by, 80, btnH, TRUE);
    if (hShowHidden) MoveWindow(hShowHidden, 216, by, 110, btnH, TRUE);
    // Close is right-aligned, and only falls back to the fixed slot when the window is
    // too narrow to fit it - which is also when it would collide with the checkbox.
    if (hClose) {
        int cx = W - 10 - 80;
        if (cx < 334) cx = 216;
        MoveWindow(hClose, cx, by, 80, btnH, TRUE);
    }
}

static LRESULT CALLBACK PawnMgrProc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    static HWND hTree, hLabel, hSpawn, hRefresh, hClose, hShowHidden;
    switch (msg) {
    case WM_CREATE: {
        hLabel = CreateLabel(hwnd, L"Actor Hierarchy (select a leaf, then Spawn Selected):", 10, 10, 360, 20, 1);
        hTree = CreateWindowEx(WS_EX_CLIENTEDGE, WC_TREEVIEW, L"",
            WS_CHILD | WS_VISIBLE | WS_BORDER | TVS_HASLINES | TVS_HASBUTTONS | TVS_LINESATROOT | TVS_SHOWSELALWAYS | WS_TABSTOP,
            10, 35, 370, 185, hwnd, (HMENU)(INT_PTR)ID_PAWN_TREE, g_hInst, nullptr);
        hSpawn   = CreateButton(hwnd, L"Spawn Selected", 10, 228, 110, 28, ID_PAWN_SPAWN);
        hRefresh = CreateButton(hwnd, L"Refresh", 128, 228, 80, 28, ID_PAWN_REFRESH);
        hClose   = CreateButton(hwnd, L"Close", 216, 228, 80, 28, ID_PAWN_CLOSE);
        CreateCtrl(hwnd, L"BUTTON", L"Show Hidden", 216, 228, 110, 24, ID_PAWN_SHOW_HIDDEN, BS_AUTOCHECKBOX);
        hShowHidden = GetDlgItem(hwnd, ID_PAWN_SHOW_HIDDEN);
        if (hShowHidden)
            SendMessage(hShowHidden, BM_SETCHECK,
                        g_editorPanels.showHidden ? BST_CHECKED : BST_UNCHECKED, 0);
        LayoutPawnMgr(hwnd, hLabel, hTree, hShowHidden, hSpawn, hRefresh, hClose);
        SendMessage(hwnd, WM_USER + 50, 0, 0);
        break;
    }
    case WM_SIZE:
        LayoutPawnMgr(hwnd, hLabel, hTree, hShowHidden, hSpawn, hRefresh, hClose);
        break;
    case WM_USER + 50: {
        PopulateTreeView(hTree);
        break;
    }
    case WM_NOTIFY: {
        NMHDR* nm = (NMHDR*)l;
        if (nm->idFrom == ID_PAWN_TREE && nm->code == NM_DBLCLK) {
            // Hit-test the cursor for the real item handle (iItem in
            // NMITEMACTIVATE is not an HTREEITEM on 64-bit Windows, and
            // ptAction is not reliable across comctl versions).
            POINT pt;
            GetCursorPos(&pt);
            ScreenToClient(hTree, &pt);
            TVHITTESTINFO ht = {};
            ht.pt = pt;
            HTREEITEM hItem = (HTREEITEM)SendMessage(hTree, TVM_HITTEST, 0, (LPARAM)&ht);
            if (!hItem)
                hItem = (HTREEITEM)SendMessage(hTree, TVM_GETNEXTITEM, TVGN_CARET, 0);
            if (!hItem) break;

            // Double-click opens the pawn's script in the Script Manager
            // instead of the old informational MessageBox.
            SendMessage(hTree, TVM_SELECTITEM, TVGN_CARET, (LPARAM)hItem);
            std::string typeTag, defName;
            if (!PawnTreeItemParam(hTree, hItem, typeTag, defName) ||
                !LeafHasDef(typeTag, defName))
                break;
            const std::string target = LeafDefName(typeTag, defName);
            if (!OpenScriptForDef(target)) {
                MessageBoxA(hwnd, ("No script source found for '" + defName + "'.").c_str(),
                            "Open Script", MB_OK | MB_ICONINFORMATION);
            }
        }
        break;
    }
    case WM_CONTEXTMENU: {
        // The tree-view's DefWindowProc forwards WM_CONTEXTMENU here with the
        // cursor position in SCREEN coordinates. Handling it here (rather than
        // NM_RCLICK) is what makes right-click reliable for a selected leaf.
        HWND from = (HWND)w;
        if (from != hTree && from != hwnd) break;
        POINT screen;
        if (l == (LPARAM)-1) {
            // Keyboard menu key / Shift+F10: anchor at the selected row.
            HTREEITEM sel = (HTREEITEM)SendMessage(hTree, TVM_GETNEXTITEM, TVGN_CARET, 0);
            RECT row = {};
            if (!sel || !SendMessage(hTree, TVM_GETITEMRECT, TRUE, (LPARAM)&row))
                return 0;
            screen.x = row.left;
            screen.y = row.bottom;
            ClientToScreen(hTree, &screen);
        } else {
            screen.x = (short)LOWORD(l);
            screen.y = (short)HIWORD(l);
        }
        POINT client = screen;
        ScreenToClient(hTree, &client);
        TVHITTESTINFO ht = {};
        ht.pt = client;
        HTREEITEM hItem = (HTREEITEM)SendMessage(hTree, TVM_HITTEST, 0, (LPARAM)&ht);
        if (hItem) ShowPawnLeafMenu(hwnd, hTree, hItem, screen);
        return 0;
    }
    case WM_COMMAND: {
        int id = LOWORD(w);
        if (id == ID_PAWN_CLOSE) ShowPawnManager(false);
        else if (id == ID_PAWN_SHOW_HIDDEN) {
            g_editorPanels.showHidden = (SendMessage((HWND)l, BM_GETCHECK, 0, 0) == BST_CHECKED);
            PopulateTreeView(hTree);
        }
        else if (id == ID_PAWN_REFRESH) {
            SendMessage(hwnd, WM_USER + 50, 0, 0);
        } else if (id == ID_PAWN_SPAWN) {
            if (!SpawnSelectedPawnTreeItem(hTree))
                MessageBoxA(hwnd, "Select a leaf (and, for meshes, a model in the\n"
                                  "Model Browser) before spawning.", "Spawn", MB_OK | MB_ICONINFORMATION);
        }
        break;
    }
    case WM_CLOSE:
        ShowPawnManager(false);
        break;
    case WM_DESTROY:
        g_editorPanels.hPawnMgr = nullptr;
        break;
    default:
        return DefWindowProc(hwnd, msg, w, l);
    }
    return 0;
}

