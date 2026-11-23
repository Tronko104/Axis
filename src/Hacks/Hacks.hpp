#pragma once

#include <string>
#include <vector>

namespace axis::hacks {

struct ReplayInputEvent {
    int frame = 0;
    int button = 1;       // 1 = Jump, 2 = Left, 3 = Right
    bool player2 = false;
    bool down = true;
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
    bool isDead = false;
    bool trippedSafeMode = false;

    std::vector<double> clickTimestamps;
    std::vector<double> frameTimestamps;
    double sessionStartTime = 0.0;
    float measuredFPS = 60.0f;

    bool stepNextFrame = false;
    bool frameStepperPaused = true;

    std::vector<ReplayInputEvent> replayEvents;
    size_t replayPlaybackCursor = 0;
    bool isReplayingInput = false;
};

LevelRuntimeState& getRuntimeState();
void recordClickDown();
void recordClickUp();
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
bool loadReplay(const std::string& filename);
void saveCurrentReplay();
void clearCurrentReplay();
void deleteCurrentReplay();
void convertCurrentReplay(bool toJson);
void openReplaysFolder();

// CBF & Display & Speedhack runtime sync
void syncCBFSettings();
void updateDisplayAndSpeedhack(float dt);
void applyThreadPriority();

} // namespace axis::hacks
