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
    bool wasCollidingLastFrame = false;

    int currentRunStart = 0;
    int bestRunStart = 0;
    int bestRunEnd = 0;

    int totalClicks = 0;
    bool isHoldingClick = false;
    bool isDead = false;
    bool trippedSafeMode = false;

    std::vector<double> clickTimestamps;
    double sessionStartTime = 0.0;

    bool stepNextFrame = false;
    float holdAdvanceAccumulator = 0.0f;

    std::vector<ReplayInputEvent> replayEvents;
    size_t replayPlaybackCursor = 0;
};

LevelRuntimeState& getRuntimeState();
void recordClickDown();
void recordClickUp();
int getCurrentCPS();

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

// Replay actions
std::vector<std::string> listReplays();
void saveCurrentReplay();
void clearCurrentReplay();
void deleteCurrentReplay();
void convertCurrentReplay(bool toJson);
void openReplaysFolder();

// Display & Speedhack runtime sync
void updateDisplayAndSpeedhack(float dt);

} // namespace axis::hacks
