#pragma once
#include "raylib.h"
#include <functional>
#include <string>

// InventoryBehaviour — HUD + inventory overlay + item/weapon pickup handling for
// the AngelPlayer. Part of the AngelPlayer player stack.
//
// Core.hpp / Data.hpp are single-translation-unit globals, so this behaviour
// receives its rendering context (camera / ticker / stance) as arguments and
// emits log + feedback through injected sinks instead of reaching into
// AngelTechTextSystem / SoundManager directly. Item/inventory data comes
// from the shared Pawn/Items.hpp.
class InventoryBehaviour {
public:
    static InventoryBehaviour& Instance() {
        static InventoryBehaviour instance;
        return instance;
    }

    // Output sinks, wired by the host once at startup.
    void SetMessageSink(std::function<void(const std::string&)> sink) {
        m_messageSink = std::move(sink);
    }
    void SetFeedbackSink(std::function<void()> sink) {
        m_feedbackSink = std::move(sink);
    }

    // Set the OmegaClient instance for scoreboard rendering. Called once from
    // Main.cpp after the client is created; the client is a file-static there,
    // not a singleton.
    void SetClient(class OmegaClient* client) { m_client = client; }

    // Consume one backpack item and apply its effect. Returns true if used.
    bool UseBackpackItem(int slot);
    bool EquipFromBackpack(int slot);
    bool UnequipToBackpack(int slot);

    // Always-visible stat bars (draw inside the 2D pass).
    void DrawHud(const Camera3D& cam, int ticker, bool isCrouching, bool isSprinting);

    // Diablo-style inventory overlay (draw when the inventory is open). The
    // camera is needed to place a dropped item in front of the player.
    // Returns true when the panel's close button was clicked.
    bool DrawOverlay(const Camera3D& cam);

    // Drop actions (the overlay's Q key). Backpack items are removed and
    // respawned as a world pickup; hotbar/equipment entities are despawned and
    // respawned the same way. Return false when there is nothing to drop.
    bool DropBackpackItem(int slot, const Camera3D& cam);
    bool DropHotbarSlot(int slot, const Camera3D& cam);
    bool DropEquipmentSlot(int slot, const Camera3D& cam);

    // Network pickup hooks (delegated from OmegaClient callbacks).
    void OnItemCollected(int item_id, int quantity);
    void OnWeaponCollected(const char* weapon_def_name);

    // XP / level feedback hooks
    void OnXpGain(int gained);
    void OnLevelUp(int newLevel);

    // Drop the XP baseline + every transient banner. Called on world load so a
    // level change cannot read the previous world's XP as a gain (and the
    // level-up banner cannot survive a transition).
    void ResetHudTracking();

    // Death state for the HUD. The server states the truth in PLAYER_STATE
    // (`dead` + the seconds until respawn); the scoreboard is forced open while
    // dead and the countdown is drawn on top of it. Set from the client's
    // PLAYER_STATE callback so there is one writer.
    void SetDeathState(bool dead, float respawnSeconds) {
        m_dead = dead;
        m_deathCountdown = dead ? respawnSeconds : 0.0f;
    }
    // Tick the countdown; called once per frame from DrawHud.
    void TickDeathState(float dt) {
        if (m_deathCountdown > 0.0f) m_deathCountdown = std::max(0.0f, m_deathCountdown - dt);
    }

private:
    InventoryBehaviour() = default;

    void Emit(const std::string& msg);

    // Spawn a world pickup for a dropped item/weapon def in front of the player.
    void SpawnDroppedPickup(const char* typeName, const Camera3D& cam);

    // Full arena scoreboard (hold F1). Draws only while the key is held; called
    // from the end of DrawHud so it sits above every other HUD element.
    void DrawScoreboard();

    class OmegaClient* m_client = nullptr;  // scoreboard rendering; not owned

    bool  m_dead = false;            // PLAYER_STATE dead (MP); SP uses health
    float m_deathCountdown = 0.0f;   // seconds until respawn, 0 = unknown/expired

    int m_selectedBpSlot = -1;
    // Drag-and-drop. Two sources share the drag: the backpack (item ids) and
    // the equipment rows (entity instances). They are separate namespaces, so a
    // drag may only be dropped on the SAME kind it started from - the drag kind
    // is carried in m_dragKind and an incompatible drop is ignored rather than
    // silently doing nothing.
    enum class DragKind { NONE, BACKPACK, EQUIPMENT };
    DragKind m_dragKind = DragKind::NONE;
    int  m_dragSlot = -1;        // source backpack cell or equipment slot
    std::function<void(const std::string&)> m_messageSink;
    std::function<void()> m_feedbackSink;

    // XP feedback
    float m_xpFlashTimer = 0.0f;
    int m_xpFlashGain = 0;
    float m_levelUpTimer = 0.0f;
    int m_levelUpLevel = 0;
    // Last observed values. The HUD is the one place both the single-player and
    // the networked XP path converge (Main.cpp pushes the server's values into
    // the same LEM stats the HUD reads), so the gain detection lives here rather
    // than in two separate call sites. -1 means "not observed yet".
    int m_lastXp = -1;
    int m_lastLevel = -1;
};
