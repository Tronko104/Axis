#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace axis::hacks {

// 9-tier Axis Frame Window Counter progression (top-to-bottom)
enum class FrameWindowBucket : int {
    B_10_12 = 0, // ≤12 (10, 12] — #D966FF
    B_8_10  = 1, // <10  (8, 10]  — #7B7BFF
    B_6_8   = 2, // 6-8  (6, 8]   — #38B6FF
    B_5_6   = 3, // 5-6  (5, 6]   — #40F0FF
    B_4_5   = 4, // 4-5  (4, 5]   — #4DFF6B
    B_3_4   = 5, // 3-4  (3, 4]   — #FFE44D
    B_2_3   = 6, // 2-3  (2, 3]   — #FFA033
    B_1_2   = 7, // 1-2  (1, 2]   — #FF5C4D
    B_0_1   = 8, // 0-1  (0, 1]   — #FF4D88
    Count   = 9
};

constexpr int kBucketCount = static_cast<int>(FrameWindowBucket::Count);

struct FrameWindowEntry {
    size_t eventIndex = 0;
    int frame = 0;
    bool down = true;
    bool player2 = false;
    int earlyFrames = 0;
    int lateFrames = 0;
    int window = 0;            // integer window fallback (ceiled)
    float windowFloat = 0.0f;  // exact continuous 240Hz frame window (sub-frame precision, e.g. 6.2)
    float percent = 0.0f;      // level completion percent [0..100] at event frame
    bool excluded = true;
};

struct FrameCounterStats {
    std::array<int, kBucketCount> bucketCounts{}; // indexed by FrameWindowBucket (0=≤12 .. 8=0-1)
    int analyzedCount = 0;
    int excludedCount = 0;
    int triggeredCount = 0;
    float lastWindowFloat = 0.0f;
    float lastWindowMs = 0.0f;
    int lastWindowHz = 0;
    float rawPrecision = 0.0f;
    float totalShowcaseRaw = 0.0f;
    float precisionProgressPct = 0.0f;
    float withNerves = 0.0f;
};

struct FrameCounterStatus {
    bool analyzing = false;
    bool ready = false;
    bool playbackActive = false;
    size_t currentIndex = 0;
    size_t totalEvents = 0;
    int progressStep = 0; // 0 = idle, 1 = baseline pass, 2 = probing windows
    std::string activePlaybackName;
    std::string sourceMacroName;
    std::string statusText;
};

struct PlaybackSummaryInfo {
    std::string name;
    std::string sourceMacro;
    int inputCount = 0;
    int trackedCount = 0;
    int oneFrameCount = 0;
    float rawPrecision = 0.0f;
    float withNerves = 0.0f;
    bool savedToDisk = false; // false = in-memory Showcase (vanishes on restart unless explicitly saved)
};

namespace frame_counter {

constexpr int kMaxTrackedWindow = 12;

// Bucket metadata helpers
int bucketIndexForWindow(float windowFloat); // returns -1 if excluded (<=0 or >12)
int bucketIndexForWindow(int window);        // integer overload
const char* bucketShortLabel(int bucketIdx);
const char* bucketLongLabel(int bucketIdx);

// Analysis & Showcase lifecycle (240 TPS + sub-frame pre-computed & cached engine)
void startAnalysis();
void analyzeMacroByName(const std::string& macroName);
void cancelAnalysis();
void clearAnalysis();
void invalidateCache();
void stepAnalysis();

// Showcase library (session in-memory Showcases + saved .fwc.json Showcases)
std::vector<PlaybackSummaryInfo> listPlaybacks();
bool saveCurrentPlayback(const std::string& name, bool notify = true);
bool saveShowcaseByName(const std::string& sessionName, const std::string& targetName, bool notify = true);
bool loadPlayback(const std::string& name, bool armPlay = true, bool notify = true);
bool renamePlayback(const std::string& oldName, const std::string& newName);
bool deletePlayback(const std::string& name);
void stopPlaybackCounter();
std::string getActivePlaybackName();
bool isPlaybackCounterActive();

// PlayLayer lifecycle & dispatch hooks
void onPlayLayerInit(void* playLayerPtr);
void onPlayLayerReset(void* playLayerPtr);
void onPlayLayerQuit(void* playLayerPtr);
void setPaused(bool paused);
void onPlaybackInput(size_t eventIndex, bool isPlayer1);
void updateVisuals(void* playLayerPtr, float dt);
void onSettingsChanged();

// Procedural bell/glockenspiel SFX controls
void reloadSfx();
void openSfxFolder();
void previewBucketSfx(int bucketIdx);

// Live-engine analysis bridges (called from LevelAndReplay / BypassAndUniversal)
bool isAnalyzing();
bool isAnalysisActivelyStepping();
bool isTrialStepping();
bool shouldAllowAnalysisButton();
void onAnalysisPreCommands(void* bglPtr, bool isHalfTick, bool isLastTick);
void onAnalysisPostCommands(void* bglPtr, bool isHalfTick, bool isLastTick);
bool onAnalysisPlayerDestroyed(void* playerPtr, bool baselineBypassAllowed = false, void* objectPtr = nullptr);
void onAnalysisReachedEnd();
void onPlaybackParityTick(void* bglPtr, int tick);
void onPlaybackDestroyPlayer(void* playerPtr, void* objectPtr, int tick);

// Read-only snapshots for UI (Dedicated Showcase Studio)
FrameCounterStatus getStatus();
FrameCounterStats getCachedMacroStats();
FrameCounterStats getLiveRunStats();

} // namespace frame_counter

} // namespace axis::hacks
