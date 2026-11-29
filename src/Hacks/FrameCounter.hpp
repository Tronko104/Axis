#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace axis::hacks::frame_counter {

// 9-tier Axis Frame Window Counter progression (top-to-bottom on HUD)
enum class FrameWindowBucket : int {
    Le12 = 0,     // <=12 (10-12f)
    Lt10 = 1,     // <10  (8-10f)
    W6to8 = 2,    // 6-8  (6-8f)
    W5to6 = 3,    // 5-6  (5-6f)
    W4to5 = 4,    // 4-5  (4-5f)
    W3to4 = 5,    // 3-4  (3-4f)
    W2to3 = 6,    // 2-3  (2-3f)
    W1to2 = 7,    // 1-2  (1-2f)
    W0to1 = 8,    // 0-1  (<=1f)
    Count = 9
};

constexpr int kBucketCount = static_cast<int>(FrameWindowBucket::Count);
constexpr int kMaxTrackedWindow = 12;

struct FrameWindowEntry {
    size_t eventIndex = 0;
    int frame = 0;
    double stepOffset = 0.0;
    bool down = true;
    bool player2 = false;
    int button = 1;
    float percent = 0.0f;
    int earlyFrames = 0;
    int lateFrames = 0;
    int window = 0;            // Rounded integer frame window (1..12, 0 if excluded)
    float windowFloat = 0.0f;  // Exact continuous 240Hz frame window (sub-frame CBF supported)
    bool excluded = false;     // Excluded if VerifyZero failed or window > 12f
};

struct FrameCounterStats {
    std::array<int, kBucketCount> bucketCounts{};
    int analyzedCount = 0;
    int triggeredCount = 0;
    float lastWindowFloat = 0.0f;
    float lastWindowMs = 0.0f;
    int lastWindowHz = 0;
    float rawPrecision = 0.0f;
    float withNerves = 0.0f;
    float totalShowcaseRaw = 0.0f;
    float precisionProgressPct = 0.0f;
};

struct FrameCounterStatus {
    bool analyzing = false;
    bool ready = false;
    bool hasCachedData = false;
    bool playbackActive = false;
    bool baselineDead = false;
    int baselineDeathTick = -1;
    int analyzedInputs = 0;
    int totalInputs = 0;
    int currentTick = 0;
    int targetTicks = 0;
    float progress = 0.0f;
    std::string statusText;
    std::string activePlaybackName;
    std::string sourceMacroName;
};

struct PlaybackSummaryInfo {
    std::string name;
    std::string sourceMacro;
    int inputCount = 0;
    int trackedCount = 0;
    int oneFrameCount = 0;
    float rawPrecision = 0.0f;
    float withNerves = 0.0f;
    bool savedToDisk = false;
};

// Bucket metadata helpers
int bucketIndexForWindow(float windowFloat);
const char* bucketShortLabel(int bucketIdx);
const char* bucketLongLabel(int bucketIdx);

// Analysis lifecycle (single clean Baseline + snapshot-based shadow binary search)
void startAnalysis();
void analyzeMacroByName(const std::string& macroName);
void cancelAnalysis();
void clearAnalysis();
void invalidateCache();
void stepAnalysis();

// Saved Showcase Library (.fwc.json + in-memory session Showcases)
std::vector<PlaybackSummaryInfo> listPlaybacks();
bool saveCurrentPlayback(const std::string& name, bool notify = true);
bool saveShowcaseByName(const std::string& sessionName, const std::string& targetName, bool notify = true);
bool loadPlayback(const std::string& name, bool armPlay = true, bool notify = true);
bool renamePlayback(const std::string& oldName, const std::string& newName, bool notify = true);
bool deletePlayback(const std::string& name, bool notify = true);
void stopPlaybackCounter();
bool isPlaybackCounterActive();
std::string getActivePlaybackName();

// PlayLayer lifecycle & HUD/marker/SFX hooks
void onPlayLayerInit(void* playLayerPtr);
void onPlayLayerReset(void* playLayerPtr);
void onPlayLayerQuit(void* playLayerPtr);
void setPaused(bool paused);
void onPlaybackInput(size_t eventIndex, bool isPlayer1);
void updateVisuals(void* playLayerPtr, float dt);
void onSettingsChanged();
void reloadSfx();
void previewBucketSfx(int bucketIdx);
void openSfxFolder();

// Engine hook bridges (Baseline stepping, Live-Sync fallback & Shadow PlayerObject probing)
bool isAnalyzing();
bool isLiveSyncAnalyzing();
bool isBaselineStepping();
bool isShadowSimulating();
bool isShadowSimPlayer(void* playerPtr);
bool shouldAllowBaselineButton();
void onBaselinePreCommands(void* bglPtr, float dt, bool isHalfTick, bool isLastTick);
void onBaselinePostCommands(void* bglPtr, float dt, bool isHalfTick, bool isLastTick);
void onBaselinePlayerDestroyed(void* playerPtr, void* objectPtr);
void onBaselineReachedEnd();
void onLiveAnalysisTick(void* bglPtr, int tick);
void onLiveAnalysisReachedEnd(void* playLayerPtr);
void onLiveAnalysisPlayerDestroyed(void* playLayerPtr, void* playerPtr, void* objectPtr, int tick);
void onShadowPlayerDestroyed(void* playerPtr, void* objectPtr);
void filterShadowCollisionObjects(void* bglPtr, void* playerPtr, void* srcVecPtr, int objectCount, void* outVecPtr);

// Read-only snapshots for UI
FrameCounterStatus getStatus();
FrameCounterStats getCachedMacroStats();
FrameCounterStats getLiveRunStats();

} // namespace axis::hacks::frame_counter
