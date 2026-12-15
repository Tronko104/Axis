#pragma once

#include <deque>
#include <string>
#include <vector>

class GJBaseGameLayer;
class GameObject;
class PlayerObject;

namespace axis::hacks {

struct ReplayInputEvent {
    int frame = 0;
    int button = 1;       // 1 = Jump, 2 = Left, 3 = Right
    bool player2 = false;
    bool down = true;
    double stepOffset = 0.0; // Sub-step fraction [0.0, 1.0) for CBF / Click Between Steps
    float x = 0.0f;
    float y = 0.0f;
    float rotation = 0.0f;
    double yVel = 0.0;
};

struct LevelRuntimeState {
    int noclipDeaths = 0;
    int noclipFrames = 0;
    int totalFrames = 0;
    float noclipAccuracy = 100.0f;
    bool wouldDieThisTick = false;
    bool wasCollidingLastTick = false;
    bool noclipCollidingNow = false;

    float currentRunStart = 0.0f;
    float bestRunStart = 0.0f;
    float bestRunEnd = 0.0f;

    int totalClicks = 0;
    int maxCPS = 0;
    bool isHoldingClick = false;
    double clickFlashUntil = 0.0;
    bool isDead = false;
    bool editorDead = false;
    bool hasNoclipDied = false;
    bool trippedSafeMode = false;

    std::deque<double> clickTimestamps;
    std::deque<double> frameTimestamps;
    double sessionStartTime = 0.0;
    double fpsWindowStart = 0.0;
    double fpsLastSample = 0.0;
    int fpsFrameAccum = 0;
    bool fpsHasSample = false;
    float measuredFPS = 60.0f;

    bool stepNextFrame = false;
    bool frameStepperPaused = true;

    std::vector<ReplayInputEvent> replayEvents;
    size_t replayPlaybackCursor = 0;
    bool isReplayingInput = false;
    bool replayDirty = false;
    bool continueAfterPlayback = false;
};

enum class ToastIcon {
    None,
    Loading,
    Success,
    Warning,
    Error,
    Info,
};

void showQuickToast(const std::string& message, ToastIcon icon = ToastIcon::Info, float duration = 0.75f);

LevelRuntimeState& getRuntimeState();
void recordClickDown();
void recordClickUp();
bool isClickHighlightActive();
int getCurrentCPS();
void recordFrameTimestamp();
float getMeasuredFPS();

// Screenshot
void takeScreenshot();

// Utility actions
void uncompleteCurrentLevel();
void restartCurrentLevel();
void togglePracticeMode();
void openGameSettings();
void openResourcesFolder();
void openAppDataFolder();
void toggleDevTools();

// StartPos Switcher actions
void switchStartPosDelta(int delta);
void switchStartPosToIndex(int index); // -1 = level start, 0..N-1 = StartPos #1..N

// Replay actions
std::vector<std::string> listReplays();
bool loadReplay(const std::string& filename, bool notify = true);
void saveCurrentReplay(bool notify = true);
void clearCurrentReplay();
void deleteCurrentReplay();
bool renameReplay(const std::string& oldName, const std::string& newName);
void convertCurrentReplay(bool toJson);
void continueSavedReplay();
struct DetectedMacroEntry {
    std::string displayName;
    std::string fileName;
    std::string botTag;
    std::string levelName;
    std::string filePath;
    int inputCount = 0;
    bool alreadyImported = false;
    bool isAutosave = false;
};

void openReplaysFolder();
std::vector<DetectedMacroEntry> detectAllGameMacros();
bool importDetectedMacro(const DetectedMacroEntry& entry, const std::string& customName = "", bool loadNow = true, bool notify = true);
int scanAllGameMacros(bool notify = true);
bool isExternalCbfModActive();
bool isVanillaCbsActive();
bool isCbfActive();

// Input Buffer (declared input assist): on when the main switch and at least one
// gamemode strategy are on.
bool isInputBufferEnabled();
int inputBufferWindowTicks();
// True while another input buffer mod (basu.input-buffer) is loaded: prediction
// turns off (the landing buffer and min hold still work).
bool isInputBufferOtherModActive();

// Live counters for the section's diagnostics card: clicks seen while active,
// clicks held back, clicks sent at a landing, clicks that expired unused, and every
// jump event the hooks saw (active or not), so a dead hook is visible at once.
struct InputBufferStats {
    int received = 0;
    int held = 0;
    int fired = 0;
    int expired = 0;
    int hookEvents = 0;
};
InputBufferStats inputBufferStats();
void resetInputBufferStats();
// True while the hidden-copy prediction is stepping its private PlayerObject copy.
bool isInputBufferSimulating();
bool isInputBufferSimPlayer(PlayerObject* player);

// CBF & Display & Speedhack runtime sync
void syncCBFSettings();
void updateDisplayAndSpeedhack(float dt);
void applyThreadPriority();
void applyDisplayFullscreen();

// Physics TPS Bypass postUpdate substep guards
bool isPhysicsTpsHiddenSubstep();
float getPhysicsTpsRealDelta();

// Trajectory & Hitboxes integration helpers
bool isTrajectorySimulating();
bool isTrajectorySimPlayer(PlayerObject* player);
void markTrajectorySimHit();

void updateHitboxesAndTrail(GJBaseGameLayer* layer, bool isPlaying);
void recordHitboxTrailTick(GJBaseGameLayer* layer, bool isHalfTick, bool editorPlaying);
void recordHitboxDeathObject(GJBaseGameLayer* layer, GameObject* obj);
void resetHitboxTrail(GJBaseGameLayer* layer);
void clearHitboxesState(GJBaseGameLayer* layer);

void updateTrajectoryPreview(GJBaseGameLayer* layer, bool allowDraw);
void clearTrajectoryState(GJBaseGameLayer* layer);

} // namespace axis::hacks
