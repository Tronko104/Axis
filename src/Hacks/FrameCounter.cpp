#include "FrameCounter.hpp"
#include "Hacks.hpp"
#include "../Core/Config.hpp"

#include <Geode/Geode.hpp>
#include <Geode/fmod/fmod.hpp>
#include <asp/fs/std.hpp>
#include <matjson.hpp>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

using namespace geode::prelude;
using axis::core::Config;

namespace axis::hacks::frame_counter {

namespace {

// Live-engine physics step rate (240 TPS native GD 2.2)
constexpr double kSimTps = 240.0;
constexpr int kMaxProbeShift = 12;              // [-12 .. +12] ticks at 240 TPS
constexpr int kBaselineTailTicks = 1200;        // Up to 5.0 s after last input to reach final spikes/end wall
constexpr int kDiscreteHorizonTicks = 300;      // 1.25 s lookahead for Cube/Ball/UFO/Robot/Spider arcs
constexpr int kContinuousMinHorizon = 36;       // Minimum lookahead for Wave/Ship/Swing
constexpr int kContinuousMaxHorizon = 180;      // Maximum lookahead for Wave/Ship/Swing
constexpr int kEndWallExtraTicks = 30;          // Extra ticks past baseline end-wall for late-shifted final clicks
constexpr int kShortTapMaxHoldTicks = 10;       // Preserve tap duration on discrete modes for short taps
constexpr int kSavepointLeadTicks = 16;         // Require >= 16 tick lead-in before target/shifted frame
constexpr int kConvergenceTicksRequired = 4;    // Require 4 consecutive exact baseline ticks before early-stop
constexpr double kStepBudgetMs = 12.0;          // Smooth main-thread budget per frame during analysis
constexpr double kAntiClipWindowSec = 0.100;    // 100 ms sliding SFX window
constexpr size_t kMaxSavepoints = 96;           // Dense checkpoints (~1-2s apart) prevent Wave tick-0 fallbacks

constexpr uint16_t kModeShip   = 1u << 0;
constexpr uint16_t kModeUfo    = 1u << 1;
constexpr uint16_t kModeBall   = 1u << 2;
constexpr uint16_t kModeWave   = 1u << 3;
constexpr uint16_t kModeRobot  = 1u << 4;
constexpr uint16_t kModeSpider = 1u << 5;
constexpr uint16_t kModeSwing  = 1u << 6;
constexpr uint16_t kModeFlip   = 1u << 7;
constexpr uint16_t kModeMini   = 1u << 8;
constexpr uint16_t kModeContinuousMask = kModeWave | kModeShip | kModeSwing;

constexpr float kHudBaseScale = 0.50f;
constexpr float kHudPopScale = 0.64f;
constexpr float kHudRowStep = 17.8f;
constexpr float kHudLabelColX = 2.0f;
constexpr float kHudCountColX = 72.0f;

struct BucketVisualMeta {
    const char* shortLabel;
    const char* longLabel;
    const char* wavName;
    cocos2d::ccColor3B color;
    float baseSfxVol;
    float fallbackFreqHz;
    float fallbackDecayMs;
};

// 9-tier Axis Frame Counter palette & pentatonic bell frequencies
// 1. <=12 (#D966FF), 2. <10 (#7B7BFF), 3. 6-8 (#38B6FF), 4. 5-6 (#40F0FF),
// 5. 4-5  (#4DFF6B), 6. 3-4 (#FFE44D), 7. 2-3 (#FFA033), 8. 1-2 (#FF5C4D), 9. 0-1 (#FF4D88)
constexpr std::array<BucketVisualMeta, kBucketCount> kBuckets = {{
    {"<=12", "<=12f", "9-12f.wav", {217, 102, 255}, 0.50f, 523.25f,  155.0f}, // C5
    {"<10",  "<10f",  "9-12f.wav", {123, 123, 255}, 0.56f, 587.33f,  165.0f}, // D5
    {"6-8",  "6-8f",  "7-8f.wav",  {56,  182, 255}, 0.62f, 659.25f,  175.0f}, // E5
    {"5-6",  "5-6f",  "5-6f.wav",  {64,  240, 255}, 0.68f, 783.99f,  185.0f}, // G5
    {"4-5",  "4-5f",  "4f.wav",    {77,  255, 107}, 0.75f, 880.00f,  195.0f}, // A5
    {"3-4",  "3-4f",  "3f.wav",    {255, 228, 77},  0.82f, 1046.50f, 210.0f}, // C6
    {"2-3",  "2-3f",  "2f.wav",    {255, 160, 51},  0.88f, 1174.66f, 230.0f}, // D6
    {"1-2",  "1-2f",  "1f.wav",    {255, 92,  77},  0.94f, 1318.51f, 260.0f}, // E6
    {"0-1",  "0-1f",  "1f.wav",    {255, 77,  136}, 1.00f, 1567.98f, 300.0f}, // G6
}};

// Verified GD CheckpointObject savepoint captured on clean neutral frames during Baseline
struct Savepoint {
    int frame = 0;
    Ref<CheckpointObject> checkpoint = nullptr;
    float p1X = 0.0f;
    float p1Y = 0.0f;
    double p1YVel = 0.0;
    bool p1OnGround = false;
    float p2X = 0.0f;
    float p2Y = 0.0f;
    double p2YVel = 0.0;
    bool p2OnGround = false;
    uint32_t combinedModeMask = 0;
    uint8_t heldMask = 0;
    bool poisoned = false;
};

struct BaselineFrame {
    float p1X = 0.0f;
    float p1Y = 0.0f;
    double p1YVel = 0.0;
    float p1Rot = 0.0f;
    bool p1OnGround = false;
    bool p1TouchingOrb = false;

    float p2X = 0.0f;
    float p2Y = 0.0f;
    double p2YVel = 0.0;
    float p2Rot = 0.0f;
    bool p2OnGround = false;

    uint32_t combinedModeMask = 0;
    uint8_t heldMask = 0;
    float timeWarp = 1.0f;
    bool valid = false;
    bool softDeath = false;
};

struct TrialEvent {
    int frame = 0;
    float subAlpha = 0.0f;
    bool down = true;
    int button = 1;
    bool player2 = false;
    size_t origIdx = 0;
};

struct ProbeJob {
    size_t eventIndex = 0;
    int eventFrame = 0;
    double eventStepOffset = 0.0;
    bool down = true;
    bool player2 = false;
    int button = 1;

    uint16_t playerMode = 0;
    bool isContinuous = false; // Wave, Ship, Swing
    bool isRobot = false;

    int prevOppIdx = -1;
    int prevOppFrame = -1;
    int nextOppIdx = -1;       // Paired release if down==true, next push if down==false
    int nextOppFrame = -1;
    int nextAfterOppIdx = -1;  // Next same-player/btn event after nextOppIdx
    int nextAfterOppFrame = -1;
    int nextSamePushIdx = -1;  // Next down==true for same player/btn
    int nextSamePushFrame = -1;

    int minDeltaAllowed = -kMaxProbeShift;
    int maxDeltaAllowed = kMaxProbeShift;
    int horizonFrame = 0;
    float percentAtEvent = 0.0f;
    bool forceExcluded = false;
    bool baselineValid = false;
};

enum class TrialMode {
    None = 0,
    Baseline = 1,
    Probe = 2,
};

enum class ProbePhase {
    VerifyZero = 0,
    SearchEarly = 1,
    SearchLate = 2,
    Done = 3,
};

struct ProbeRunnerState {
    bool initialized = false;
    ProbePhase phase = ProbePhase::VerifyZero;

    int activeSpFrame = 0;
    Savepoint* activeSpPtr = nullptr;

    // Active candidate trial parameters
    bool trialActive = false;
    int reqDelta = 0;
    int reqAdaptK = 0;

    // Adaptive continuation shift queue for continuous modes (Wave, Ship, Swing)
    std::array<int, 6> adaptQueue{};
    int adaptCount = 0;
    int adaptCursor = 0;

    // Linear-outward exact integer bounds
    int earlyPass = 0;
    bool earlyFailed = false;
    int latePass = 0;
    bool lateFailed = false;
    int spRetries = 0;
    int totalTrials = 0;
};

// Persistent world-space ring + 1-decimal window label
// Attached to PlayLayer::m_objectLayer; stays fixed in level world-space and NEVER fades/expires on a timer.
class PersistentRingNode : public cocos2d::CCNode {
public:
    static PersistentRingNode* create(float windowFloat, cocos2d::ccColor3B color) {
        auto* ret = new PersistentRingNode();
        if (ret && ret->initMarker(windowFloat, color)) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    bool initMarker(float windowFloat, cocos2d::ccColor3B color) {
        if (!CCNode::init()) return false;
        this->setAnchorPoint({0.5f, 0.5f});

        auto* draw = cocos2d::CCDrawNode::create();
        if (!draw) return false;
        draw->setBlendFunc({GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA});
        this->addChild(draw, 1);

        // Thick opaque hollow vector ring matching icon/wave diameter (~27 GD units total outer diameter)
        constexpr int kSegs = 48;
        constexpr float kInnerR = 7.4f;
        constexpr float kOuterR = 12.6f;

        cocos2d::ccColor4F fillCol{
            color.r / 255.0f,
            color.g / 255.0f,
            color.b / 255.0f,
            1.0f
        };
        cocos2d::ccColor4F blackCol{0.0f, 0.0f, 0.0f, 1.0f};
        cocos2d::ccColor4F noBorder{0.0f, 0.0f, 0.0f, 0.0f};

        std::array<cocos2d::CCPoint, kSegs> innerPts{};
        std::array<cocos2d::CCPoint, kSegs> outerPts{};
        std::array<cocos2d::CCPoint, kSegs> outerStrokePts{};
        std::array<cocos2d::CCPoint, kSegs> innerStrokePts{};

        for (int i = 0; i < kSegs; ++i) {
            float ang = (2.0f * 3.14159265f * static_cast<float>(i)) / static_cast<float>(kSegs);
            float cs = std::cos(ang);
            float sn = std::sin(ang);
            innerPts[i] = cocos2d::CCPoint{cs * kInnerR, sn * kInnerR};
            outerPts[i] = cocos2d::CCPoint{cs * kOuterR, sn * kOuterR};
            outerStrokePts[i] = cocos2d::CCPoint{cs * (kOuterR + 0.1f), sn * (kOuterR + 0.1f)};
            innerStrokePts[i] = cocos2d::CCPoint{cs * (kInnerR - 0.1f), sn * (kInnerR - 0.1f)};
        }

        // Solid 100%-opaque colored band via convex CCW quads
        for (int i = 0; i < kSegs; ++i) {
            int next = (i + 1) % kSegs;
            cocos2d::CCPoint quad[4] = {innerPts[i], outerPts[i], outerPts[next], innerPts[next]};
            draw->drawPolygon(quad, 4, fillCol, 0.0f, noBorder);
        }

        // Sharp double black perimeter (outer edge + inner edge)
        for (int i = 0; i < kSegs; ++i) {
            int next = (i + 1) % kSegs;
            draw->drawSegment(outerStrokePts[i], outerStrokePts[next], 1.35f, blackCol);
            draw->drawSegment(innerStrokePts[i], innerStrokePts[next], 1.25f, blackCol);
        }

        // Crisp integer frame count label directly to the left of the ring in bold Pusab with black outline
        int wInt = std::clamp(static_cast<int>(std::lround(windowFloat)), 1, kMaxTrackedWindow);
        std::string txt = fmt::format("{}", wInt);
        if (auto* lbl = cocos2d::CCLabelBMFont::create(txt.c_str(), "bigFont.fnt")) {
            lbl->setColor(color);
            lbl->setScale(0.48f);
            lbl->setAnchorPoint({1.0f, 0.5f});
            lbl->setPosition({-(kOuterR + 4.5f), 0.0f});
            this->addChild(lbl, 2);
        }

        return true;
    }
};

struct SessionShowcase {
    std::string name;
    std::string sourceMacro;
    std::vector<ReplayInputEvent> events;
    std::vector<FrameWindowEntry> entries;
};

struct RuntimeEngineState {
    // Cached analysis / loaded showcase results
    std::vector<FrameWindowEntry> entries;
    std::unordered_map<size_t, size_t> eventToEntryIdx;
    uint64_t analyzedFingerprint = 0;
    bool hasCachedData = false;
    bool playbackActive = false; // True only while an analyzed Showcase is armed/playing!
    bool isPaused = false;       // True while PauseLayer / PlayLayer pause is open
    bool pendingShowcaseReset = false; // Cleanly reset PlayLayer from frame 0 when unpausing newly loaded Showcase
    std::string activePlaybackName;
    std::string sourceMacroName;
    std::string pendingAnalyzeMacroName;
    std::vector<SessionShowcase> sessionShowcases;
    float cachedTotalRaw = 0.0f;

    // Live-engine PlayLayer binding & savepoints
    PlayLayer* boundPlayLayer = nullptr;
    uint64_t boundLevelId = 0;
    bool savedUserPaused = false;
    bool savedUserPractice = false;
    bool analysisMutedAudio = false;
    bool savedMasterMute = false;

    // Incremental analysis orchestration
    bool analyzing = false;
    bool analysisUseExternalCbf = false;
    bool analysisUseVanillaCbs = false;
    int progressStep = 0; // 0 = idle, 1 = baseline pass, 2 = probing windows
    int baselineMaxTick = 0;
    int baselineMaxValidTick = 0;
    bool baselineStarted = false;
    bool baselineDead = false;
    bool baselineReachedEnd = false;
    int baselineLastInputFrame = 0;
    bool baselineWouldDieThisTick = false;
    bool baselinePrevTickDied = false;
    int baselineDeathEpisodes = 0;
    int baselineTotalDeathTicks = 0;
    int baselineConsecDeathTicks = 0;
    int baselineRecoverCleanTicks = 0;
    bool baselineNeedRecoverSp = false;
    float lastBaselineTimeWarp = 1.0f;
    std::vector<BaselineFrame> baselineTrail;
    std::vector<BaselineFrame> parityTrail;
    bool parityMismatchLogged = false;
    bool parityCheckActive = false;
    int parityDestroyLogs = 0;
    std::vector<ProbeJob> probeJobs;
    size_t activeJobIdx = 0;
    ProbeRunnerState probeRunner;

    // Savepoint pool (verified neutral CheckpointObjects captured during Baseline)
    std::vector<Savepoint> savepoints;
    int savepointStepFrames = 180;
    int lastSavepointFrame = -1000;
    bool savepointsDisabled = false;

    // Active trial state (shared with LevelAndReplay physics hooks)
    bool trialSteppingNow = false;
    bool allowAnalysisButton = false;
    TrialMode trialMode = TrialMode::None;
    int trialFrame = 0;
    std::vector<TrialEvent> trialSchedule;
    size_t trialEventCursor = 0;
    size_t trialTargetOrigIdx = 0;
    int trialNextOppOrigIdx = -1;
    int trialSettleCheckStart = 0;
    int trialHorizonFrame = 0;
    int trialVerifySpEndFrame = -1;
    int trialRefillSpFrame = -1;
    bool trialTargetExecuted = false;
    bool trialNextOppExecuted = true;
    int trialConvergeStreak = 0;
    int trialStuckTicks = 0;
    int trialDeathTick = -1;
    bool trialSpDrifted = false;
    bool trialDead = false;
    bool trialReachedEnd = false;
    bool trialFinished = false;
    bool trialResult = false;

    // Live run state
    FrameCounterStats liveStats;
    std::vector<bool> triggeredThisRun;
    bool hasPressedThisRun[2][4]{};

    // Persistent world-space markers owned on PlayLayer::m_objectLayer
    std::vector<Ref<PersistentRingNode>> worldMarkers;
    cocos2d::CCPoint lastMarkerPos{-1e9f, -1e9f};
    int markerOverlapStack = 0;

    // Visual nodes owned on current PlayLayer (clean Frame Counter layout, NO background panel)
    Ref<cocos2d::CCTexture2D> softGlowTex = nullptr;
    Ref<cocos2d::CCNode> hudContainer = nullptr;
    std::array<cocos2d::CCLabelBMFont*, kBucketCount> hudCountLabels{};
    std::array<cocos2d::CCSprite*, kBucketCount> hudRowGlows{};
    cocos2d::CCLabelBMFont* hudMsLabel = nullptr;
    cocos2d::CCLabelBMFont* hudHzLabel = nullptr;

    Ref<cocos2d::CCNode> bottomHudContainer = nullptr;
    cocos2d::CCLabelBMFont* hudPctLabel = nullptr;
    cocos2d::CCLabelBMFont* hudRawLabel = nullptr;

    Ref<cocos2d::CCNode> topCenterContainer = nullptr;
    cocos2d::CCLabelBMFont* hudLevelPctLabel = nullptr;
    bool hidVanillaPct = false;
    bool origVanillaPctVisible = true;

    // FMOD SFX state (9 ascending bell tiers + dedicated ChannelGroup + voice cap + anti-spam cooldowns)
    std::array<FMOD::Sound*, kBucketCount> sfxSounds{};
    FMOD::ChannelGroup* sfxGroup = nullptr;
    std::vector<FMOD::Channel*> activeChannels;
    bool sfxLoaded = false;
    FMOD::System* sfxSystemPtr = nullptr;
    std::vector<double> recentSfxTimes;
    double lastSfxPlayTime = 0.0;
    std::array<double, kBucketCount> lastBucketSfxTime{};
};

static RuntimeEngineState s_fc;

// -----------------------------------------------------------------------------
// Path & File Helpers (Android/Win Safe Serialization)
// -----------------------------------------------------------------------------

static std::string sanitizePlaybackFilename(std::string const& raw) {
    std::string clean;
    clean.reserve(raw.size());
    for (unsigned char ch : raw) {
        if (ch == '/' || ch == '\\' || ch == ':' || ch == '*' ||
            ch == '?' || ch == '"' || ch == '<' || ch == '>' || ch == '|') {
            clean.push_back('_');
        } else if (ch >= 32) {
            clean.push_back(static_cast<char>(ch));
        }
    }
    while (!clean.empty() && (clean.back() == ' ' || clean.back() == '.')) {
        clean.pop_back();
    }
    while (!clean.empty() && clean.front() == ' ') {
        clean.erase(clean.begin());
    }
    if (clean.empty()) clean = "playback";
    return clean;
}

static std::filesystem::path getPlaybacksDir() {
    auto dir = std::filesystem::path(Mod::get()->getSaveDir().native()) / "playbacks";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir;
}

static bool writeTextAtomic(std::filesystem::path const& path, std::string const& text) {
    try {
        std::error_code ec;
        std::filesystem::create_directories(path.parent_path(), ec);
        auto tmp = path;
        tmp += ".tmp";
        {
            std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
            if (!ofs.is_open()) return false;
            ofs.write(text.data(), static_cast<std::streamsize>(text.size()));
            ofs.flush();
            if (!ofs.good()) return false;
        }
        std::filesystem::rename(tmp, path, ec);
        if (ec) {
            ec.clear();
            std::filesystem::copy_file(tmp, path, std::filesystem::copy_options::overwrite_existing, ec);
            std::error_code rmEc;
            std::filesystem::remove(tmp, rmEc);
            if (ec) return false;
        }
        return true;
    } catch (...) {
        return false;
    }
}

// -----------------------------------------------------------------------------
// Strictly Monotonic Raw Precision Solver (Tighter Windows Worth Exponentially More)
// -----------------------------------------------------------------------------

static float computeRawContribution(float windowFloat) {
    if (!std::isfinite(windowFloat) || windowFloat <= 0.0f ||
        windowFloat > static_cast<float>(kMaxTrackedWindow) + 0.001f) {
        return 0.0f;
    }
    double w = static_cast<double>(std::clamp(windowFloat, 0.05f, static_cast<float>(kMaxTrackedWindow)));
    double wEff = 0.35 + 0.65 * w;
    // Monotonically decreasing across (0, 12]:
    // 0.1f -> 83.67, 0.5f -> 35.84, 1.0f -> 18.00, 2.0f -> 7.50, 4.0f -> 2.71, 5.9f -> 1.47, 12.0f -> 0.46
    double val = 18.0 / std::pow(wEff, 1.75);
    return std::isfinite(val) ? static_cast<float>(val) : 0.0f;
}

static float computeNervesMultiplier(float percent) {
    if (!std::isfinite(percent)) return 1.0f;
    float p = std::clamp(percent / 100.0f, 0.0f, 1.0f);
    return 1.0f + 1.5f * std::pow(p, 1.5f);
}

static void recomputeRawTotalsForEntries(std::vector<FrameWindowEntry> const& entries, float& outTotalRaw) {
    outTotalRaw = 0.0f;
    bool incRel = Config::get().getBool("frame_counter.include_releases", true);
    for (auto const& e : entries) {
        if (!e.down && !incRel) continue;
        float wf = (e.windowFloat > 0.001f) ? e.windowFloat : static_cast<float>(e.window);
        if (e.excluded || !std::isfinite(wf) || wf <= 0.0f || wf > static_cast<float>(kMaxTrackedWindow) + 0.001f) {
            continue;
        }
        outTotalRaw += computeRawContribution(wf);
    }
}

static uint64_t computeMacroFingerprint(PlayLayer* pl) {
    auto const& evs = getRuntimeState().replayEvents;
    uint64_t h = 14695981039346656037ULL;
    auto mix = [&](uint64_t v) {
        h ^= v;
        h *= 1099511628211ULL;
    };
    mix(evs.size());
    if (pl && pl->m_level) {
        mix(static_cast<uint64_t>(pl->m_level->m_levelID.value()));
        mix(static_cast<uint64_t>(pl->m_levelLength > 0.f ? static_cast<int>(pl->m_levelLength) : 0));
    }
    for (auto const& e : evs) {
        mix(static_cast<uint64_t>(e.frame));
        mix(static_cast<uint64_t>(e.button));
        mix(e.down ? 1ULL : 2ULL);
        mix(e.player2 ? 3ULL : 4ULL);
    }
    return h;
}

static uint16_t encodeSinglePlayerMode(PlayerObject* p) {
    if (!p) return 0;
    uint16_t m = 0;
    if (p->m_isShip) m |= kModeShip;
    if (p->m_isBird) m |= kModeUfo;
    if (p->m_isBall) m |= kModeBall;
    if (p->m_isDart) m |= kModeWave;
    if (p->m_isRobot) m |= kModeRobot;
    if (p->m_isSpider) m |= kModeSpider;
    if (p->m_isSwing) m |= kModeSwing;
    if (p->m_isUpsideDown) m |= kModeFlip;
    if (p->m_vehicleSize < 0.85f) m |= kModeMini;
    return m;
}

static uint32_t encodeCombinedModeMask(PlayLayer* pl) {
    if (!pl || !pl->m_player1) return 0;
    uint32_t m = static_cast<uint32_t>(encodeSinglePlayerMode(pl->m_player1));
    if (pl->m_gameState.m_isDualMode) {
        m |= (1u << 31);
        if (pl->m_player2) {
            m |= (static_cast<uint32_t>(encodeSinglePlayerMode(pl->m_player2)) << 16);
        }
    }
    return m;
}

static uint16_t extractPlayerMode(uint32_t combined, bool player2) {
    if (player2 && ((combined & (1u << 31)) != 0)) {
        return static_cast<uint16_t>((combined >> 16) & 0x7FFFu);
    }
    return static_cast<uint16_t>(combined & 0x7FFFu);
}

static uint8_t captureHeldButtonsMask(PlayLayer* pl) {
    uint8_t mask = 0;
    if (!pl) return mask;
    auto checkPlayer = [&](PlayerObject* p, int shiftBase) {
        if (!p) return;
        for (int b = 1; b <= 3; ++b) {
            auto it = p->m_holdingButtons.find(b);
            if (it != p->m_holdingButtons.end() && it->second) {
                mask |= static_cast<uint8_t>(1u << (shiftBase + (b - 1)));
            }
        }
    };
    checkPlayer(pl->m_player1, 0);
    if (pl->m_gameState.m_isDualMode) {
        checkPlayer(pl->m_player2, 4);
    }
    return mask;
}

static inline float computeSingleTickDt(PlayLayer* pl) {
    double tw = (pl && std::isfinite(pl->m_gameState.m_timeWarp) && pl->m_gameState.m_timeWarp > 0.01f)
        ? std::clamp(static_cast<double>(pl->m_gameState.m_timeWarp), 0.05, 1.0)
        : 1.0;
    return static_cast<float>(tw / kSimTps);
}

static inline bool isPlayerTouchingRing(PlayerObject* p) {
    return p && p->m_touchingRings && p->m_touchingRings->count() > 0;
}

// -----------------------------------------------------------------------------
// Live Engine Guard + Verified Neutral CheckpointObject Savepoint Pool
// -----------------------------------------------------------------------------

static bool isPauseLayerOpen();

static void syncAnalysisMuteState(bool active) {
    auto* fmod = FMODAudioEngine::sharedEngine();
    if (!fmod || !fmod->m_system) return;
    FMOD::ChannelGroup* masterGroup = nullptr;
    if (fmod->m_system->getMasterChannelGroup(&masterGroup) != FMOD_OK || !masterGroup) return;

    if (active) {
        if (!s_fc.analysisMutedAudio) {
            bool curMute = false;
            if (masterGroup->getMute(&curMute) == FMOD_OK) {
                s_fc.savedMasterMute = curMute;
            } else {
                s_fc.savedMasterMute = false;
            }
            s_fc.analysisMutedAudio = true;
        }
        masterGroup->setMute(true);
        fmod->stopAllEffects();
    } else if (s_fc.analysisMutedAudio) {
        fmod->stopAllEffects();
        masterGroup->setMute(s_fc.savedMasterMute);
        s_fc.analysisMutedAudio = false;
    }
}

struct AnalysisStepGuard {
    PlayLayer* pl = nullptr;
    bool prevPaused = false;
    bool prevTestMode = false;
    bool prevPractice = false;
    bool prevCos = false;
    bool prevCbs = false;
    bool prevPlCos = false;
    bool prevPlCbs = false;
    bool muteAudio = true;

    explicit AnalysisStepGuard(PlayLayer* layer, bool mute = true)
        : pl(layer), muteAudio(mute) {
        s_fc.trialSteppingNow = true;
        bool disableSteps = (s_fc.analyzing && s_fc.analysisUseExternalCbf);
        if (pl) {
            prevPaused = pl->m_isPaused;
            prevTestMode = pl->m_isTestMode;
            prevPractice = pl->m_isPracticeMode;
            prevPlCos = pl->m_clickOnSteps;
            prevPlCbs = pl->m_clickBetweenSteps;
            pl->m_isPaused = false;
            pl->m_isTestMode = true;
            if (disableSteps) {
                pl->m_clickOnSteps = false;
                pl->m_clickBetweenSteps = false;
            }
        }
        if (auto* gm = GameManager::sharedState()) {
            prevCos = gm->getGameVariable("0176");
            prevCbs = gm->getGameVariable("0177");
            if (disableSteps) {
                if (prevCos) gm->setGameVariable("0176", false);
                if (prevCbs) gm->setGameVariable("0177", false);
            }
        }
        if (muteAudio) {
            syncAnalysisMuteState(true);
        }
    }

    ~AnalysisStepGuard() {
        if (muteAudio) {
            if (auto* fmod = FMODAudioEngine::sharedEngine()) {
                fmod->stopAllEffects();
            }
        }
        if (auto* gm = GameManager::sharedState()) {
            gm->setGameVariable("0176", prevCos);
            gm->setGameVariable("0177", prevCbs);
        }
        if (pl && pl == PlayLayer::get()) {
            pl->m_isPaused = prevPaused;
            pl->m_isTestMode = prevTestMode;
            pl->m_isPracticeMode = prevPractice;
            pl->m_clickOnSteps = prevPlCos;
            pl->m_clickBetweenSteps = prevPlCbs;
        }
        s_fc.trialSteppingNow = false;
        s_fc.allowAnalysisButton = false;
    }
};

static void freeSavepoints() {
    if (auto* pl = PlayLayer::get(); pl && pl == s_fc.boundPlayLayer && pl->m_checkpointArray) {
        for (auto const& sp : s_fc.savepoints) {
            if (sp.checkpoint) {
                pl->m_checkpointArray->removeObject(sp.checkpoint.data(), false);
            }
        }
    }
    s_fc.savepoints.clear();
    s_fc.savepointStepFrames = 180;
    s_fc.lastSavepointFrame = -1000;
    s_fc.savepointsDisabled = false;
}

static void manageSavepointsBeforeCreate(PlayLayer* pl) {
    if (s_fc.savepoints.size() < kMaxSavepoints) return;
    std::vector<Savepoint> kept;
    kept.reserve(s_fc.savepoints.size() / 2 + 2);
    for (size_t i = 0; i < s_fc.savepoints.size(); ++i) {
        if (i == 0 || (i % 2) == 0 || i + 1 == s_fc.savepoints.size()) {
            kept.push_back(std::move(s_fc.savepoints[i]));
        } else if (pl && pl->m_checkpointArray && s_fc.savepoints[i].checkpoint) {
            pl->m_checkpointArray->removeObject(s_fc.savepoints[i].checkpoint.data(), false);
        }
    }
    s_fc.savepoints = std::move(kept);
}

static void captureAnalysisSavepoint(PlayLayer* pl, int frame, bool forceNow = false) {
    if (!pl || !pl->m_player1 || s_fc.savepointsDisabled || frame <= 24) return;
    int deltaSinceLast = frame - s_fc.lastSavepointFrame;
    if (!forceNow && deltaSinceLast < s_fc.savepointStepFrames) return;

    // Never capture savepoints while touching orbs/rings (GD checkpoint restore loses ring-touch flags)
    bool touchingRing = isPlayerTouchingRing(pl->m_player1) ||
        (pl->m_gameState.m_isDualMode && isPlayerTouchingRing(pl->m_player2));
    if (touchingRing) return;

    uint8_t heldNow = captureHeldButtonsMask(pl);
    bool dashingNow = pl->m_player1->m_isDashing ||
        (pl->m_gameState.m_isDualMode && pl->m_player2 && pl->m_player2->m_isDashing);
    if (!forceNow && (heldNow != 0 || dashingNow) && deltaSinceLast < s_fc.savepointStepFrames + 36) {
        return;
    }

    manageSavepointsBeforeCreate(pl);

    bool prevPractice = pl->m_isPracticeMode;
    pl->m_isPracticeMode = false;
    CheckpointObject* cp = pl->createCheckpoint();
    pl->m_isPracticeMode = prevPractice;

    if (!cp) {
        return;
    }

    Ref<CheckpointObject> cpRef = cp;
    if (cp->m_physicalCheckpointObject) {
        cp->m_physicalCheckpointObject->setVisible(false);
    }
    if (pl->m_checkpointArray) {
        pl->m_checkpointArray->removeObject(cp, false);
    }

    Savepoint sp;
    sp.frame = frame;
    sp.checkpoint = cpRef;
    sp.p1X = pl->m_player1->m_position.x;
    sp.p1Y = pl->m_player1->m_position.y;
    sp.p1YVel = pl->m_player1->m_yVelocity;
    sp.p1OnGround = pl->m_player1->m_isOnGround;
    if (pl->m_gameState.m_isDualMode && pl->m_player2) {
        sp.p2X = pl->m_player2->m_position.x;
        sp.p2Y = pl->m_player2->m_position.y;
        sp.p2YVel = pl->m_player2->m_yVelocity;
        sp.p2OnGround = pl->m_player2->m_isOnGround;
    }
    sp.combinedModeMask = encodeCombinedModeMask(pl);
    sp.heldMask = heldNow;
    sp.poisoned = false;

    s_fc.savepoints.push_back(std::move(sp));
    if (!forceNow) {
        s_fc.lastSavepointFrame = frame;
    }
}

static Savepoint* selectSavepointForTarget(int startLimitFrame) {
    if (s_fc.savepointsDisabled || s_fc.savepoints.empty() || startLimitFrame <= 0) {
        return nullptr;
    }
    Savepoint* best = nullptr;
    for (auto& sp : s_fc.savepoints) {
        if (sp.poisoned) continue;
        if (sp.frame > startLimitFrame) continue;
        if (!best || sp.frame > best->frame) {
            best = &sp;
        }
    }
    return best;
}

static bool restoreSavepointOrStart(PlayLayer* pl, Savepoint* sp) {
    if (!pl) return false;
    clearAnalysisCbfInputs();

    if (sp && sp->checkpoint) {
        if (pl->m_checkpointArray) {
            pl->m_checkpointArray->removeAllObjects();
            pl->m_checkpointArray->addObject(sp->checkpoint.data());
        }
        pl->m_isPracticeMode = true;
        pl->resetLevel();
        if (pl->m_checkpointArray) {
            pl->m_checkpointArray->removeObject(sp->checkpoint.data(), false);
        }
        pl->m_isPracticeMode = false;

        if (sp->checkpoint->m_physicalCheckpointObject) {
            sp->checkpoint->m_physicalCheckpointObject->setVisible(false);
        }
        pl->m_started = true;
        pl->m_resumeTimer = 0;
        pl->m_extraDelta = 0.0;

        if (!pl->m_player1) return false;
        pl->m_player1->m_isDead = false;

        // Deterministic check right after checkpoint restore (Wave ignores stale yVelocity & m_isOnGround)
        float dx = std::abs(pl->m_player1->m_position.x - sp->p1X);
        float dy = std::abs(pl->m_player1->m_position.y - sp->p1Y);
        double dvy = pl->m_player1->m_isDart ? 0.0 : std::abs(pl->m_player1->m_yVelocity - sp->p1YVel);
        uint32_t curMask = encodeCombinedModeMask(pl);
        bool p1GroundBad = !pl->m_player1->m_isDart && (pl->m_player1->m_isOnGround != sp->p1OnGround);
        bool mismatch = (dx > 1.5f || dy > 1.5f || dvy > 0.35 ||
                         curMask != sp->combinedModeMask || p1GroundBad);
        if (!mismatch && pl->m_gameState.m_isDualMode && pl->m_player2) {
            pl->m_player2->m_isDead = false;
            float dx2 = std::abs(pl->m_player2->m_position.x - sp->p2X);
            float dy2 = std::abs(pl->m_player2->m_position.y - sp->p2Y);
            double dvy2 = pl->m_player2->m_isDart ? 0.0 : std::abs(pl->m_player2->m_yVelocity - sp->p2YVel);
            bool p2GroundBad = !pl->m_player2->m_isDart && (pl->m_player2->m_isOnGround != sp->p2OnGround);
            if (dx2 > 1.5f || dy2 > 1.5f || dvy2 > 0.35 || p2GroundBad) {
                mismatch = true;
            }
        }
        if (mismatch) {
            sp->poisoned = true;
            return false;
        }

        // Preserve exact held/released button state after checkpoint load
        auto restoreHolds = [&](PlayerObject* p, int shiftBase) {
            if (!p) return;
            for (int b = 1; b <= 3; ++b) {
                bool wantHold = ((sp->heldMask >> (shiftBase + (b - 1))) & 1u) != 0;
                p->m_holdingButtons[b] = wantHold;
                if (b == 2) p->m_holdingLeft = wantHold;
                else if (b == 3) p->m_holdingRight = wantHold;
            }
        };
        restoreHolds(pl->m_player1, 0);
        if (pl->m_gameState.m_isDualMode) {
            restoreHolds(pl->m_player2, 4);
        }

        s_fc.trialFrame = sp->frame;
        s_fc.trialStuckTicks = 0;
        return true;
    }

    if (pl->m_checkpointArray) {
        pl->m_checkpointArray->removeAllObjects();
    }
    pl->m_isPracticeMode = false;
    pl->resetLevel();
    pl->m_started = true;
    pl->m_resumeTimer = 0;
    pl->m_extraDelta = 0.0;
    if (pl->m_player1) pl->m_player1->m_isDead = false;
    if (pl->m_player2) pl->m_player2->m_isDead = false;
    s_fc.trialFrame = 0;
    s_fc.trialStuckTicks = 0;
    return true;
}

static bool evaluateHorizonOutcome(PlayLayer* pl, int horizonFrame) {
    if (!pl || !pl->m_player1) return false;
    if (s_fc.trialDead || s_fc.trialSpDrifted || pl->m_player1->m_isDead ||
        (pl->m_gameState.m_isDualMode && pl->m_player2 && pl->m_player2->m_isDead)) {
        return false;
    }
    if (s_fc.trialReachedEnd) return true;

    // If Baseline completed the level and we already ran past the end-wall grace ticks without finishing, fail
    if (s_fc.baselineReachedEnd && horizonFrame > s_fc.baselineMaxValidTick) {
        return false;
    }

    int refFrame = std::clamp(horizonFrame, 0, s_fc.baselineMaxValidTick);
    if (refFrame >= 0 && static_cast<size_t>(refFrame) < s_fc.baselineTrail.size() &&
        s_fc.baselineTrail[static_cast<size_t>(refFrame)].valid) {
        auto const& bp = s_fc.baselineTrail[static_cast<size_t>(refFrame)];
        if (pl->m_player1->m_position.x < bp.p1X - 140.0f) {
            return false;
        }
    }
    return true;
}

static void recordBaselineSnapshot(PlayLayer* pl, int frame) {
    if (!pl || !pl->m_player1 || frame < 0 ||
        static_cast<size_t>(frame) >= s_fc.baselineTrail.size()) {
        return;
    }
    auto& bp = s_fc.baselineTrail[static_cast<size_t>(frame)];
    bp.p1X = pl->m_player1->m_position.x;
    bp.p1Y = pl->m_player1->m_position.y;
    bp.p1YVel = pl->m_player1->m_yVelocity;
    bp.p1Rot = pl->m_player1->getRotation();
    bp.p1OnGround = pl->m_player1->m_isOnGround;
    bp.p1TouchingOrb = isPlayerTouchingRing(pl->m_player1);
    if (pl->m_player2 && pl->m_gameState.m_isDualMode) {
        bp.p2X = pl->m_player2->m_position.x;
        bp.p2Y = pl->m_player2->m_position.y;
        bp.p2YVel = pl->m_player2->m_yVelocity;
        bp.p2Rot = pl->m_player2->getRotation();
        bp.p2OnGround = pl->m_player2->m_isOnGround;
    }
    bp.combinedModeMask = encodeCombinedModeMask(pl);
    bp.heldMask = captureHeldButtonsMask(pl);
    bp.timeWarp = pl->m_gameState.m_timeWarp;
    bp.softDeath = s_fc.baselineWouldDieThisTick;
    bp.valid = !s_fc.trialDead && !pl->m_player1->m_isDead;

    if (bp.valid) {
        s_fc.baselineMaxValidTick = std::max(s_fc.baselineMaxValidTick, frame);
        if (pl->m_levelLength > 0.0f) {
            float pct = std::clamp((bp.p1X / pl->m_levelLength) * 100.0f, 0.0f, 100.0f);
            for (auto& job : s_fc.probeJobs) {
                if (!job.forceExcluded && job.eventFrame == frame) {
                    job.percentAtEvent = pct;
                }
            }
        }
    }
}

static void finishCleanupPlayLayer(PlayLayer* pl, bool triggerShowcaseStartReset = false) {
    freeSavepoints();
    bool curPaused = (pl && pl == PlayLayer::get()) ? (pl->m_isPaused || isPauseLayerOpen()) : false;
    syncAnalysisMuteState(false);
    if (pl && pl == PlayLayer::get()) {
        bool wasPractice = s_fc.savedUserPractice;
        if (triggerShowcaseStartReset && !curPaused) {
            // Run a real resetLevel() OUTSIDE AnalysisStepGuard so LevelAndReplay resets
            // totalFrames=0, replayPlaybackCursor=0, tick clock, HUD, markers, and music!
            s_fc.trialSteppingNow = false;
            s_fc.allowAnalysisButton = false;
            pl->removeAllCheckpoints();
            pl->m_isPracticeMode = false;
            pl->m_isPaused = false;
            pl->resetLevel();
            return;
        }
        {
            AnalysisStepGuard guard(pl, curPaused);
            pl->removeAllCheckpoints();
            pl->m_isPracticeMode = false;
            pl->resetLevel();
        }
        if (curPaused) {
            syncAnalysisMuteState(false);
        }
        pl->m_isPracticeMode = wasPractice;
        pl->m_isPaused = curPaused;
        if (!curPaused) {
            pl->startMusic();
        }
    }
}

static void commitAnalysisCancellation() {
    auto* pl = PlayLayer::get();
    bool wasAnalyzing = s_fc.analyzing;
    s_fc.analyzing = false;
    s_fc.progressStep = 0;
    s_fc.trialSteppingNow = false;
    s_fc.allowAnalysisButton = false;
    s_fc.trialMode = TrialMode::None;
    s_fc.baselineStarted = false;
    if (wasAnalyzing && pl && pl == s_fc.boundPlayLayer) {
        finishCleanupPlayLayer(pl, false);
    } else {
        freeSavepoints();
        syncAnalysisMuteState(false);
    }
    s_fc.boundPlayLayer = nullptr;
    s_fc.pendingAnalyzeMacroName.clear();
}



// -----------------------------------------------------------------------------
// FMOD Polyphonic Procedural Bell SFX
// -----------------------------------------------------------------------------

static std::vector<uint8_t> synthesizeProceduralBellWav(float freqHz, float decayMs) {
    constexpr uint32_t kSampleRate = 44100;
    uint32_t numSamples = static_cast<uint32_t>(std::clamp(decayMs * 1.45f, 120.0f, 480.0f) * 0.001f * kSampleRate);
    uint32_t dataSize = numSamples * 2;
    std::vector<uint8_t> wav(44 + dataSize, 0);

    auto writeU32 = [&](size_t off, uint32_t v) {
        wav[off + 0] = static_cast<uint8_t>(v & 0xFF);
        wav[off + 1] = static_cast<uint8_t>((v >> 8) & 0xFF);
        wav[off + 2] = static_cast<uint8_t>((v >> 16) & 0xFF);
        wav[off + 3] = static_cast<uint8_t>((v >> 24) & 0xFF);
    };
    auto writeU16 = [&](size_t off, uint16_t v) {
        wav[off + 0] = static_cast<uint8_t>(v & 0xFF);
        wav[off + 1] = static_cast<uint8_t>((v >> 8) & 0xFF);
    };

    std::memcpy(wav.data() + 0, "RIFF", 4);
    writeU32(4, 36 + dataSize);
    std::memcpy(wav.data() + 8, "WAVE", 4);
    std::memcpy(wav.data() + 12, "fmt ", 4);
    writeU32(16, 16);
    writeU16(20, 1);
    writeU16(22, 1);
    writeU32(24, kSampleRate);
    writeU32(28, kSampleRate * 2);
    writeU16(32, 2);
    writeU16(34, 16);
    std::memcpy(wav.data() + 36, "data", 4);
    writeU32(40, dataSize);

    double tau = std::max(0.03, static_cast<double>(decayMs) * 0.001 * 0.42);
    constexpr double kTwoPi = 6.28318530717958647692;
    for (uint32_t i = 0; i < numSamples; ++i) {
        double t = static_cast<double>(i) / static_cast<double>(kSampleRate);
        double env = (i < 48) ? (static_cast<double>(i) / 48.0) : 1.0;
        double e1 = std::exp(-t / tau);
        double e2 = std::exp(-t / (tau * 0.48));
        double e3 = std::exp(-t / (tau * 0.25));
        double sample =
            0.68 * e1 * std::sin(kTwoPi * freqHz * t) +
            0.22 * e2 * std::sin(kTwoPi * freqHz * 2.0 * t) +
            0.10 * e3 * std::sin(kTwoPi * freqHz * 3.01 * t);
        sample *= env * 0.85;
        int16_t pcm = static_cast<int16_t>(std::clamp(sample, -1.0, 1.0) * 32767.0);
        writeU16(44 + i * 2, static_cast<uint16_t>(pcm));
    }
    return wav;
}

static void unloadSfxSounds(bool releaseHandles = true) {
    if (releaseHandles && s_fc.sfxSystemPtr) {
        if (s_fc.sfxGroup) {
            s_fc.sfxGroup->stop();
            s_fc.sfxGroup->release();
        }
        for (auto& s : s_fc.sfxSounds) {
            if (s) s->release();
        }
    }
    s_fc.sfxGroup = nullptr;
    s_fc.activeChannels.clear();
    for (auto& s : s_fc.sfxSounds) {
        s = nullptr;
    }
    s_fc.sfxLoaded = false;
    s_fc.sfxSystemPtr = nullptr;
}

static std::filesystem::path resolveSfxFilePath(const char* wavName) {
    std::error_code ec;
    auto saveOverride = std::filesystem::path(Mod::get()->getSaveDir().native()) / "sfx" / wavName;
    if (std::filesystem::exists(saveOverride, ec)) return saveOverride;
    auto resDir = std::filesystem::path(Mod::get()->getResourcesDir().native());
    if (std::filesystem::exists(resDir / wavName, ec)) return resDir / wavName;
    if (std::filesystem::exists(resDir / "sfx" / wavName, ec)) return resDir / "sfx" / wavName;
    if (std::filesystem::exists(resDir / "resources" / "sfx" / wavName, ec)) return resDir / "resources" / "sfx" / wavName;
    return {};
}

static FMOD::Sound* createSoundFromWavBytes(FMOD::System* sys, const char* data, size_t len) {
    if (!sys || !data || len < 44) return nullptr;
    FMOD_CREATESOUNDEXINFO ex{};
    ex.cbsize = sizeof(ex);
    ex.length = static_cast<unsigned int>(len);
    FMOD::Sound* snd = nullptr;
    FMOD_RESULT res = sys->createSound(
        data,
        FMOD_DEFAULT | FMOD_LOOP_OFF | FMOD_CREATESAMPLE | FMOD_OPENMEMORY,
        &ex,
        &snd
    );
    if (res == FMOD_OK && snd) {
        snd->setMode(FMOD_LOOP_OFF);
        return snd;
    }
    return nullptr;
}

static bool loadSfxSoundsIfNeeded() {
    auto* engine = FMODAudioEngine::sharedEngine();
    if (!engine || !engine->m_system) return false;

    if (s_fc.sfxLoaded && s_fc.sfxSystemPtr == engine->m_system) {
        return true;
    }
    if (s_fc.sfxSystemPtr && s_fc.sfxSystemPtr != engine->m_system) {
        unloadSfxSounds(false);
    }

    if (!s_fc.sfxGroup) {
        FMOD::ChannelGroup* grp = nullptr;
        if (engine->m_system->createChannelGroup("AxisFrameSFXGroup", &grp) == FMOD_OK && grp) {
            s_fc.sfxGroup = grp;
        }
    }

    int loadedCount = 0;
    for (size_t i = 0; i < kBuckets.size(); ++i) {
        FMOD::Sound* snd = nullptr;
        auto saveOverride = std::filesystem::path(Mod::get()->getSaveDir().native()) / "sfx" / kBuckets[i].wavName;
        std::error_code ec;
        bool hasUserOverride = std::filesystem::exists(saveOverride, ec);
        bool preferSynthForDistinctPitch = !hasUserOverride && (i == 1 || i == 8);
        if (!preferSynthForDistinctPitch) {
            auto path = resolveSfxFilePath(kBuckets[i].wavName);
            if (!path.empty()) {
                std::ifstream ifs(path, std::ios::binary | std::ios::ate);
                if (ifs) {
                    std::streamsize sz = ifs.tellg();
                    if (sz > 44 && sz <= 8 * 1024 * 1024) {
                        ifs.seekg(0, std::ios::beg);
                        std::vector<char> bytes(static_cast<size_t>(sz));
                        if (ifs.read(bytes.data(), sz)) {
                            snd = createSoundFromWavBytes(engine->m_system, bytes.data(), bytes.size());
                        }
                    }
                }
                if (!snd) {
                    std::string pStr = path.string();
                    FMOD::Sound* fileSnd = nullptr;
                    if (engine->m_system->createSound(
                            pStr.c_str(),
                            FMOD_DEFAULT | FMOD_LOOP_OFF | FMOD_CREATESAMPLE,
                            nullptr,
                            &fileSnd) == FMOD_OK && fileSnd) {
                        fileSnd->setMode(FMOD_LOOP_OFF);
                        snd = fileSnd;
                    }
                }
            }
        }

        if (!snd) {
            auto memWav = synthesizeProceduralBellWav(kBuckets[i].fallbackFreqHz, kBuckets[i].fallbackDecayMs);
            snd = createSoundFromWavBytes(
                engine->m_system,
                reinterpret_cast<const char*>(memWav.data()),
                memWav.size()
            );
        }

        if (snd) {
            s_fc.sfxSounds[i] = snd;
            loadedCount++;
        }
    }

    s_fc.sfxSystemPtr = engine->m_system;
    s_fc.sfxLoaded = (loadedCount > 0);
    return s_fc.sfxLoaded;
}

static void stopActiveBellSfx() {
    if (s_fc.sfxGroup) {
        s_fc.sfxGroup->stop();
    }
    s_fc.activeChannels.clear();
    s_fc.recentSfxTimes.clear();
    s_fc.lastSfxPlayTime = 0.0;
    s_fc.lastBucketSfxTime.fill(0.0);
}

static void playBucketSound(int bucketIdx, bool ignoreCooldown = false) {
    if (bucketIdx < 0 || bucketIdx >= kBucketCount) return;
    auto const& cfg = Config::get();
    if (!cfg.getBool("frame_counter.sfx_enabled", true)) return;
    float masterVol = std::clamp(cfg.getFloat("frame_counter.sfx_volume", 0.85f), 0.0f, 1.0f);
    if (masterVol <= 0.001f) return;

    if (!loadSfxSoundsIfNeeded()) return;
    FMOD::Sound* snd = s_fc.sfxSounds[static_cast<size_t>(bucketIdx)];
    auto* engine = FMODAudioEngine::sharedEngine();
    if (!snd || !engine || !engine->m_system) return;

    double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    if (!ignoreCooldown) {
        // Prevent acoustic spam/clipping on simultaneous dual clicks or rapid 240Hz bursts
        if ((now - s_fc.lastBucketSfxTime[static_cast<size_t>(bucketIdx)]) < 0.022 ||
            (now - s_fc.lastSfxPlayTime) < 0.010) {
            return;
        }
    }

    auto& chs = s_fc.activeChannels;
    chs.erase(
        std::remove_if(chs.begin(), chs.end(), [](FMOD::Channel* c) {
            bool playing = false;
            return !c || c->isPlaying(&playing) != FMOD_OK || !playing;
        }),
        chs.end()
    );
    while (chs.size() >= 12) {
        if (chs.front()) chs.front()->stop();
        chs.erase(chs.begin());
    }

    auto& times = s_fc.recentSfxTimes;
    times.erase(
        std::remove_if(times.begin(), times.end(), [now](double t) {
            return (now - t) > kAntiClipWindowSec;
        }),
        times.end()
    );
    int activeCount = static_cast<int>(times.size()) + 1;
    times.push_back(now);
    s_fc.lastSfxPlayTime = now;
    s_fc.lastBucketSfxTime[static_cast<size_t>(bucketIdx)] = now;

    float attenuation = 1.0f / std::sqrt(static_cast<float>(activeCount));
    float finalVol = std::clamp(masterVol * kBuckets[bucketIdx].baseSfxVol * attenuation, 0.0f, 1.0f);

    if (s_fc.sfxGroup) {
        s_fc.sfxGroup->setVolume(1.0f);
    }

    FMOD::Channel* ch = nullptr;
    if (engine->m_system->playSound(snd, s_fc.sfxGroup, true, &ch) == FMOD_OK && ch) {
        ch->setMode(FMOD_LOOP_OFF);
        ch->setLoopCount(0);
        ch->setPriority(0);
        ch->setVolumeRamp(false);
        ch->setVolume(finalVol);
        ch->setPaused(false);
        chs.push_back(ch);
    }
}

// -----------------------------------------------------------------------------
// Visual Layer Helpers (Frame Counter HUD + Soft Radial Glow + Persistent Rings)
// -----------------------------------------------------------------------------

static bool isPauseLayerOpen() {
    auto* scene = cocos2d::CCDirector::sharedDirector()->getRunningScene();
    if (!scene) return false;
    return scene->getChildByType<PauseLayer>(0) != nullptr;
}

static bool shouldShowCounterHud(PlayLayer* pl = nullptr) {
    if (!pl) pl = PlayLayer::get();
    if (!s_fc.playbackActive || s_fc.isPaused) return false;
    if (!pl || pl->m_isPaused) return false;
    if (isPauseLayerOpen()) return false;
    return true;
}

static cocos2d::CCTexture2D* getOrCreateSoftGlowTexture() {
    if (s_fc.softGlowTex && s_fc.softGlowTex->getName() != 0) return s_fc.softGlowTex.data();
    s_fc.softGlowTex = nullptr;
    constexpr int kSize = 64;
    std::vector<uint8_t> rgba(static_cast<size_t>(kSize) * kSize * 4, 0);
    float half = (kSize - 1) * 0.5f;
    for (int y = 0; y < kSize; ++y) {
        for (int x = 0; x < kSize; ++x) {
            float dx = (static_cast<float>(x) - half) / half;
            float dy = (static_cast<float>(y) - half) / half;
            float r2 = dx * dx + dy * dy;
            float a = (r2 >= 1.0f) ? 0.0f : (std::exp(-3.4f * r2) * (1.0f - r2));
            size_t idx = (static_cast<size_t>(y) * kSize + x) * 4;
            rgba[idx + 0] = 255;
            rgba[idx + 1] = 255;
            rgba[idx + 2] = 255;
            rgba[idx + 3] = static_cast<uint8_t>(std::clamp(std::lround(a * 255.0f), 0L, 255L));
        }
    }
    auto* tex = new cocos2d::CCTexture2D();
    if (tex && tex->initWithData(rgba.data(), cocos2d::kCCTexture2DPixelFormat_RGBA8888, kSize, kSize, {static_cast<float>(kSize), static_cast<float>(kSize)})) {
        tex->setAntiAliasTexParameters();
        s_fc.softGlowTex = tex;
        tex->release();
        return s_fc.softGlowTex.data();
    }
    if (tex) tex->release();
    return nullptr;
}

static void clearWorldMarkers() {
    for (auto& m : s_fc.worldMarkers) {
        if (m && m->getParent()) {
            m->removeFromParent();
        }
    }
    s_fc.worldMarkers.clear();
    s_fc.lastMarkerPos = cocos2d::CCPoint{-1e9f, -1e9f};
    s_fc.markerOverlapStack = 0;
}

static void syncVanillaPctLabelVisibility(PlayLayer* pl, bool hideForShowcase) {
    if (!pl || !pl->m_percentageLabel) return;
    if (hideForShowcase) {
        if (!s_fc.hidVanillaPct) {
            s_fc.origVanillaPctVisible = pl->m_percentageLabel->isVisible();
            s_fc.hidVanillaPct = true;
        }
        pl->m_percentageLabel->setVisible(false);
    } else if (s_fc.hidVanillaPct) {
        pl->m_percentageLabel->setVisible(s_fc.origVanillaPctVisible);
        s_fc.hidVanillaPct = false;
    }
}

static void clearHudNodes() {
    if (auto* pl = PlayLayer::get()) {
        syncVanillaPctLabelVisibility(pl, false);
    } else {
        s_fc.hidVanillaPct = false;
    }

    if (s_fc.hudContainer) {
        s_fc.hudContainer->removeFromParent();
        s_fc.hudContainer = nullptr;
    }
    s_fc.hudCountLabels.fill(nullptr);
    s_fc.hudRowGlows.fill(nullptr);
    s_fc.hudMsLabel = nullptr;
    s_fc.hudHzLabel = nullptr;

    if (s_fc.bottomHudContainer) {
        s_fc.bottomHudContainer->removeFromParent();
        s_fc.bottomHudContainer = nullptr;
    }
    s_fc.hudPctLabel = nullptr;
    s_fc.hudRawLabel = nullptr;

    if (s_fc.topCenterContainer) {
        s_fc.topCenterContainer->removeFromParent();
        s_fc.topCenterContainer = nullptr;
    }
    s_fc.hudLevelPctLabel = nullptr;
}

static void refreshHudNumbersAndStyle() {
    auto* pl = PlayLayer::get();
    bool show = shouldShowCounterHud(pl);
    bool showAnalyzing = !show && s_fc.analyzing && pl && !pl->m_isPaused && !isPauseLayerOpen();
    syncVanillaPctLabelVisibility(pl, show || showAnalyzing);

    if (s_fc.hudContainer) s_fc.hudContainer->setVisible(show);
    if (s_fc.bottomHudContainer) s_fc.bottomHudContainer->setVisible(show);
    if (s_fc.topCenterContainer) s_fc.topCenterContainer->setVisible(show || showAnalyzing);

    if (showAnalyzing) {
        auto winSize = cocos2d::CCDirector::sharedDirector()->getWinSize();
        if (s_fc.topCenterContainer) {
            s_fc.topCenterContainer->setPosition({winSize.width * 0.5f, winSize.height - 4.f});
        }
        if (s_fc.hudLevelPctLabel) {
            if (s_fc.progressStep == 1) {
                int maxT = std::max(1, s_fc.baselineMaxTick);
                s_fc.hudLevelPctLabel->setString(fmt::format("Baseline {}/{}", s_fc.trialFrame, maxT).c_str());
            } else {
                s_fc.hudLevelPctLabel->setString(fmt::format("Analyzing {}/{}", s_fc.activeJobIdx, s_fc.probeJobs.size()).c_str());
            }
            s_fc.hudLevelPctLabel->setColor({255, 224, 102});
        }
        return;
    }

    if (!show || !s_fc.hudContainer) return;

    auto const& cfg = Config::get();
    auto winSize = cocos2d::CCDirector::sharedDirector()->getWinSize();
    float scale = std::clamp(cfg.getFloat("frame_counter.hud_scale", 1.0f), 0.5f, 2.0f);

    s_fc.hudContainer->setScale(scale);
    s_fc.hudContainer->setPosition({8.f, winSize.height - 6.f});

    if (s_fc.bottomHudContainer) {
        s_fc.bottomHudContainer->setScale(scale);
        s_fc.bottomHudContainer->setPosition({8.f, 6.f});
    }
    if (s_fc.topCenterContainer) {
        s_fc.topCenterContainer->setPosition({winSize.width * 0.5f, winSize.height - 4.f});
    }

    for (int i = 0; i < kBucketCount; ++i) {
        if (s_fc.hudCountLabels[i]) {
            s_fc.hudCountLabels[i]->setString(fmt::format("{}", s_fc.liveStats.bucketCounts[i]).c_str());
        }
    }
    if (s_fc.hudMsLabel) {
        s_fc.hudMsLabel->setString(fmt::format("{:.2f}ms", s_fc.liveStats.lastWindowMs).c_str());
    }
    if (s_fc.hudHzLabel) {
        s_fc.hudHzLabel->setString(fmt::format("{}Hz", s_fc.liveStats.lastWindowHz).c_str());
    }
    if (s_fc.hudPctLabel) {
        s_fc.hudPctLabel->setString(fmt::format("{:.2f}%", s_fc.liveStats.precisionProgressPct).c_str());
    }
    if (s_fc.hudRawLabel) {
        s_fc.hudRawLabel->setString(fmt::format("{:.2f}", s_fc.liveStats.rawPrecision).c_str());
    }
    if (s_fc.hudLevelPctLabel && pl) {
        float lvlPct = std::clamp(pl->getCurrentPercent(), 0.0f, 100.0f);
        s_fc.hudLevelPctLabel->setString(fmt::format("{:.2f}%", lvlPct).c_str());
        s_fc.hudLevelPctLabel->setColor({255, 255, 255});
    }
}

// Draws crisp vector '<' or '<=' (<=) with thick black outline matching bigFont.fnt at kHudBaseScale
static void addVectorCompareGlyph(cocos2d::CCNode* parent, float y, cocos2d::ccColor3B col, bool isLeq) {
    auto* dn = cocos2d::CCDrawNode::create();
    if (!dn || !parent) return;
    dn->setBlendFunc({GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA});

    cocos2d::ccColor4F fillCol{col.r / 255.0f, col.g / 255.0f, col.b / 255.0f, 1.0f};
    cocos2d::ccColor4F blackCol{0.0f, 0.0f, 0.0f, 1.0f};

    cocos2d::CCPoint topPt{11.0f, isLeq ? (y + 4.8f) : (y + 4.4f)};
    cocos2d::CCPoint midPt{2.8f,  isLeq ? (y + 0.8f) : y};
    cocos2d::CCPoint botPt{11.0f, isLeq ? (y - 3.2f) : (y - 4.4f)};

    // Black outer stroke pass
    dn->drawSegment(topPt, midPt, 2.25f, blackCol);
    dn->drawSegment(midPt, botPt, 2.25f, blackCol);
    if (isLeq) {
        dn->drawSegment({2.8f, y - 5.9f}, {11.0f, y - 5.9f}, 2.15f, blackCol);
    }

    // Colored foreground stroke pass
    dn->drawSegment(topPt, midPt, 1.15f, fillCol);
    dn->drawSegment(midPt, botPt, 1.15f, fillCol);
    if (isLeq) {
        dn->drawSegment({2.8f, y - 5.9f}, {11.0f, y - 5.9f}, 1.05f, fillCol);
    }

    parent->addChild(dn, 3);
}

static cocos2d::CCNode* createSmallCapsTitleNode() {
    struct Seg { const char* txt; float scale; };
    const Seg segs[] = {{"A", 0.25f}, {"XIS ", 0.19f}, {"C", 0.25f}, {"OUNTER", 0.19f}};

    auto* container = cocos2d::CCNode::create();
    if (!container) return nullptr;
    container->setAnchorPoint({0.5f, 0.5f});

    float totalW = 0.0f;
    std::array<cocos2d::CCLabelBMFont*, 4> lbls{};
    for (int i = 0; i < 4; ++i) {
        auto* l = cocos2d::CCLabelBMFont::create(segs[i].txt, "bigFont.fnt");
        if (l) {
            l->setScale(segs[i].scale);
            l->setColor({155, 158, 168});
            l->setOpacity(140); // ~55%
            l->setAnchorPoint({0.f, 0.f});
            totalW += l->getScaledContentSize().width;
            lbls[i] = l;
        }
    }
    container->setContentSize({totalW, 10.f});
    float curX = 0.0f;
    for (int i = 0; i < 4; ++i) {
        if (lbls[i]) {
            lbls[i]->setPosition({curX, 0.0f});
            container->addChild(lbls[i], 1);
            curX += lbls[i]->getScaledContentSize().width;
        }
    }
    return container;
}

static void ensureHudBuilt(PlayLayer* pl) {
    if (!pl || !pl->m_uiLayer) return;
    if (s_fc.hudContainer && s_fc.hudContainer->getParent() == pl->m_uiLayer) {
        refreshHudNumbersAndStyle();
        return;
    }
    clearHudNodes();

    auto winSize = cocos2d::CCDirector::sharedDirector()->getWinSize();

    // 1. TOP-LEFT BLOCK (no dark panel behind text — transparent vector layout!)
    constexpr float kPanelW = 128.f;
    constexpr float kPanelH = kHudRowStep * (kBucketCount + 2) + 12.f;

    auto* root = cocos2d::CCNode::create();
    root->setAnchorPoint({0.f, 1.f});
    root->setContentSize({kPanelW, kPanelH});
    pl->m_uiLayer->addChild(root, 160);
    s_fc.hudContainer = root;

    auto* glowTex = getOrCreateSoftGlowTexture();

    for (int i = 0; i < kBucketCount; ++i) {
        float y = kPanelH - 10.f - static_cast<float>(i) * kHudRowStep;
        cocos2d::ccColor3B col = kBuckets[i].color;

        if (i == 0 || i == 1) {
            addVectorCompareGlyph(root, y, col, i == 0);
            const char* suffix = (i == 0) ? "12:" : "10:";
            if (auto* nameLbl = cocos2d::CCLabelBMFont::create(suffix, "bigFont.fnt")) {
                nameLbl->setScale(kHudBaseScale);
                nameLbl->setColor(col);
                nameLbl->setAnchorPoint({0.f, 0.5f});
                nameLbl->setPosition({kHudLabelColX + 11.5f, y});
                root->addChild(nameLbl, 2);
            }
        } else {
            auto* nameLbl = cocos2d::CCLabelBMFont::create(
                fmt::format("{}:", kBuckets[i].shortLabel).c_str(),
                "bigFont.fnt"
            );
            if (nameLbl) {
                nameLbl->setScale(kHudBaseScale);
                nameLbl->setColor(col);
                nameLbl->setAnchorPoint({0.f, 0.5f});
                nameLbl->setPosition({kHudLabelColX, y});
                root->addChild(nameLbl, 2);
            }
        }

        // Soft Gaussian circular radial glow sprite (replaces old grey box completely!)
        if (glowTex) {
            if (auto* glow = cocos2d::CCSprite::createWithTexture(glowTex)) {
                glow->setBlendFunc({GL_SRC_ALPHA, GL_ONE});
                glow->setColor({255, 255, 255});
                glow->setOpacity(0);
                glow->setScaleX(0.95f);
                glow->setScaleY(0.60f);
                glow->setPosition({kHudCountColX + 8.f, y});
                glow->setVisible(false);
                root->addChild(glow, 1);
                s_fc.hudRowGlows[i] = glow;
            }
        }

        auto* cntLbl = cocos2d::CCLabelBMFont::create("0", "bigFont.fnt");
        if (cntLbl) {
            cntLbl->setScale(kHudBaseScale);
            cntLbl->setColor(col);
            cntLbl->setAnchorPoint({0.f, 0.5f});
            cntLbl->setPosition({kHudCountColX, y});
            root->addChild(cntLbl, 2);
            s_fc.hudCountLabels[i] = cntLbl;
        }
    }

    // Below 0-1: ms & Hz in pure white bold Pusab
    float msY = kPanelH - 10.f - static_cast<float>(kBucketCount) * kHudRowStep - 2.0f;
    float hzY = msY - kHudRowStep;

    auto* msLbl = cocos2d::CCLabelBMFont::create("0.00ms", "bigFont.fnt");
    if (msLbl) {
        msLbl->setScale(kHudBaseScale);
        msLbl->setColor({255, 255, 255});
        msLbl->setAnchorPoint({0.f, 0.5f});
        msLbl->setPosition({kHudLabelColX, msY});
        root->addChild(msLbl, 2);
        s_fc.hudMsLabel = msLbl;
    }

    auto* hzLbl = cocos2d::CCLabelBMFont::create("0Hz", "bigFont.fnt");
    if (hzLbl) {
        hzLbl->setScale(kHudBaseScale);
        hzLbl->setColor({255, 255, 255});
        hzLbl->setAnchorPoint({0.f, 0.5f});
        hzLbl->setPosition({kHudLabelColX, hzY});
        root->addChild(hzLbl, 2);
        s_fc.hudHzLabel = hzLbl;
    }

    // 2. BOTTOM-LEFT BLOCK: Accumulated Precision % (row 1) + Raw Precision Score (row 2)
    auto* botRoot = cocos2d::CCNode::create();
    botRoot->setAnchorPoint({0.f, 0.f});
    botRoot->setContentSize({120.f, 38.f});
    pl->m_uiLayer->addChild(botRoot, 160);
    s_fc.bottomHudContainer = botRoot;

    auto* pctLbl = cocos2d::CCLabelBMFont::create("0.00%", "bigFont.fnt");
    if (pctLbl) {
        pctLbl->setScale(kHudBaseScale);
        pctLbl->setColor({255, 255, 255});
        pctLbl->setAnchorPoint({0.f, 0.5f});
        pctLbl->setPosition({kHudLabelColX, 27.f});
        botRoot->addChild(pctLbl, 2);
        s_fc.hudPctLabel = pctLbl;
    }

    auto* rawLbl = cocos2d::CCLabelBMFont::create("0.00", "bigFont.fnt");
    if (rawLbl) {
        rawLbl->setScale(kHudBaseScale);
        rawLbl->setColor({255, 255, 255});
        rawLbl->setAnchorPoint({0.f, 0.5f});
        rawLbl->setPosition({kHudLabelColX, 9.f});
        botRoot->addChild(rawLbl, 2);
        s_fc.hudRawLabel = rawLbl;
    }

    // 3. TOP-CENTER BLOCK: Always pure-white level progress % + small-caps "Axis Counter"
    auto* topRoot = cocos2d::CCNode::create();
    topRoot->setAnchorPoint({0.5f, 1.f});
    topRoot->setContentSize({140.f, 34.f});
    topRoot->setPosition({winSize.width * 0.5f, winSize.height - 4.f});
    pl->m_uiLayer->addChild(topRoot, 162);
    s_fc.topCenterContainer = topRoot;

    auto* lvlPct = cocos2d::CCLabelBMFont::create("0.00%", "bigFont.fnt");
    if (lvlPct) {
        lvlPct->setScale(0.45f);
        lvlPct->setColor({255, 255, 255});
        lvlPct->setAnchorPoint({0.5f, 1.f});
        lvlPct->setPosition({70.f, 33.f});
        topRoot->addChild(lvlPct, 2);
        s_fc.hudLevelPctLabel = lvlPct;
    }

    if (auto* sc = createSmallCapsTitleNode()) {
        sc->setPosition({70.f, 11.f});
        topRoot->addChild(sc, 2);
    }

    refreshHudNumbersAndStyle();
}

static void spawnWorldClickMarker(PlayLayer* pl, PlayerObject* player, float windowFloat, int bucketIdx) {
    if (!pl || !pl->m_objectLayer || !pl->m_objectLayer->isRunning() || pl->m_isPaused || !player ||
        bucketIdx < 0 || bucketIdx >= kBucketCount) {
        return;
    }
    if (!Config::get().getBool("frame_counter.world_markers", true)) return;

    cocos2d::CCPoint pos = player->getPosition();
    float distSq = (pos.x - s_fc.lastMarkerPos.x) * (pos.x - s_fc.lastMarkerPos.x) +
                   (pos.y - s_fc.lastMarkerPos.y) * (pos.y - s_fc.lastMarkerPos.y);
    if (distSq < 196.0f) { // Within 14 GD units of previous marker (e.g. micro-tap release or dual)
        s_fc.markerOverlapStack = (s_fc.markerOverlapStack + 1) % 3;
    } else {
        s_fc.markerOverlapStack = 0;
    }
    s_fc.lastMarkerPos = pos;

    cocos2d::CCPoint drawPos = pos;
    if (s_fc.markerOverlapStack == 1) drawPos.y += 14.0f;
    else if (s_fc.markerOverlapStack == 2) drawPos.y -= 14.0f;

    cocos2d::ccColor3B col = kBuckets[bucketIdx].color;

    if (auto* ring = PersistentRingNode::create(windowFloat, col)) {
        ring->setPosition(drawPos);
        ring->setRotation(-pl->m_gameState.m_cameraAngle);
        ring->setScale(0.76f);
        ring->runAction(cocos2d::CCEaseBackOut::create(cocos2d::CCScaleTo::create(0.09f, 1.0f)));
        pl->m_objectLayer->addChild(ring, 900);
        s_fc.worldMarkers.push_back(ring);
    }
}

static void triggerHudPopAnimation(int bucketIdx) {
    if (bucketIdx < 0 || bucketIdx >= kBucketCount) return;

    auto const& col = kBuckets[bucketIdx].color;

    if (auto* lbl = s_fc.hudCountLabels[bucketIdx]) {
        lbl->stopAllActions();
        lbl->setScale(kHudPopScale);
        lbl->setColor({255, 255, 255}); // Flash toward bright white, then smoothly fade back to row color
        lbl->runAction(cocos2d::CCSpawn::create(
            cocos2d::CCEaseSineOut::create(cocos2d::CCScaleTo::create(0.22f, kHudBaseScale)),
            cocos2d::CCTintTo::create(0.28f, col.r, col.g, col.b),
            nullptr
        ));
    }

    if (auto* glow = s_fc.hudRowGlows[bucketIdx]) {
        glow->stopAllActions();
        glow->setVisible(true);
        glow->setOpacity(235);
        glow->setScaleX(1.05f);
        glow->setScaleY(0.68f);
        if (auto* lbl = s_fc.hudCountLabels[bucketIdx]) {
            float w = lbl->getScaledContentSize().width;
            glow->setPositionX(kHudCountColX + std::max(7.f, w * 0.5f));
        }
        glow->runAction(cocos2d::CCSequence::create(
            cocos2d::CCSpawn::create(
                cocos2d::CCFadeTo::create(0.32f, 0),
                cocos2d::CCScaleTo::create(0.32f, 0.80f, 0.50f),
                nullptr
            ),
            cocos2d::CCHide::create(),
            nullptr
        ));
    }
}

// -----------------------------------------------------------------------------
// Live-Engine 240 TPS Exact Trial Prober (Linear-Outward + Adaptive Wave/Ship/Swing)
// -----------------------------------------------------------------------------

static void buildTrialScheduleForProbe(
    ProbeJob const& job,
    int deltaTicks,
    int adaptNextK
) {
    auto const& evs = getRuntimeState().replayEvents;
    int shiftedFrame = job.eventFrame + deltaTicks;
    float targetSubAlpha = static_cast<float>(std::clamp(job.eventStepOffset, 0.0, 0.999));

    int adjustedNextIdx = job.nextOppIdx;
    int adjustedNextFrame = job.nextOppFrame;
    float adjustedNextSubAlpha = (adjustedNextIdx >= 0 && static_cast<size_t>(adjustedNextIdx) < evs.size())
        ? static_cast<float>(std::clamp(evs[static_cast<size_t>(adjustedNextIdx)].stepOffset, 0.0, 0.999))
        : 0.0f;

    if (adjustedNextIdx >= 0 && job.nextOppFrame >= job.eventFrame) {
        if (job.isContinuous) {
            if (adaptNextK != 0) {
                adjustedNextFrame = job.nextOppFrame + adaptNextK;
            } else if (job.down && shiftedFrame >= job.nextOppFrame) {
                adjustedNextFrame = shiftedFrame + 1;
                adjustedNextSubAlpha = 0.0f;
            }
        } else if (job.down) {
            int origHold = job.nextOppFrame - job.eventFrame;
            if (job.isRobot || origHold <= kShortTapMaxHoldTicks) {
                // Preserve exact tap / Robot jump hold duration on both early and late shifts
                // so shifting DOWN earlier never stretches a tap into a buffered landing hold
                adjustedNextFrame = shiftedFrame + origHold;
                if (job.nextSamePushFrame > 0 && adjustedNextFrame >= job.nextSamePushFrame) {
                    adjustedNextFrame = std::max(shiftedFrame + 1, job.nextSamePushFrame - 1);
                    adjustedNextSubAlpha = 0.0f;
                }
            } else if (shiftedFrame >= job.nextOppFrame) {
                adjustedNextFrame = shiftedFrame + 1;
                adjustedNextSubAlpha = 0.0f;
            }
        }
    }

    int horizonFrame = job.horizonFrame;

    s_fc.trialSchedule.clear();
    s_fc.trialSchedule.reserve(evs.size());

    for (size_t k = 0; k < evs.size(); ++k) {
        if (k == job.eventIndex) continue;
        int ef = evs[k].frame;
        float sa = static_cast<float>(std::clamp(evs[k].stepOffset, 0.0, 0.999));
        if (static_cast<int>(k) == adjustedNextIdx) {
            ef = adjustedNextFrame;
            sa = adjustedNextSubAlpha;
        }
        if (ef <= horizonFrame) {
            s_fc.trialSchedule.push_back({ef, sa, evs[k].down, std::clamp(evs[k].button, 1, 3), evs[k].player2, k});
        }
    }
    s_fc.trialSchedule.push_back({shiftedFrame, targetSubAlpha, job.down, job.button, job.player2, job.eventIndex});

    bool sortSubAlpha = s_fc.analysisUseExternalCbf || s_fc.analysisUseVanillaCbs;
    std::stable_sort(s_fc.trialSchedule.begin(), s_fc.trialSchedule.end(), [sortSubAlpha](TrialEvent const& a, TrialEvent const& b) {
        if (a.frame != b.frame) return a.frame < b.frame;
        if (sortSubAlpha && std::abs(a.subAlpha - b.subAlpha) > 1e-4f) return a.subAlpha < b.subAlpha;
        return a.origIdx < b.origIdx;
    });

    s_fc.trialTargetOrigIdx = job.eventIndex;
    s_fc.trialNextOppOrigIdx = adjustedNextIdx;
    s_fc.trialTargetExecuted = false;
    s_fc.trialNextOppExecuted = (adjustedNextIdx < 0 || adjustedNextFrame > horizonFrame);

    int lastAffected = std::max(job.eventFrame, shiftedFrame);
    if (adjustedNextIdx >= 0 && adjustedNextFrame != job.nextOppFrame) {
        lastAffected = std::max({lastAffected, job.nextOppFrame, adjustedNextFrame});
    }
    s_fc.trialSettleCheckStart = lastAffected + 24;
    s_fc.trialHorizonFrame = horizonFrame;
}

static bool launchProbeTrial(PlayLayer* pl, ProbeJob const& job, ProbeRunnerState& r) {
    int shiftedFrame = job.eventFrame + r.reqDelta;
    buildTrialScheduleForProbe(job, r.reqDelta, r.reqAdaptK);

    int minEvent = std::min(job.eventFrame, shiftedFrame);
    int startLimitFrame = std::max(0, minEvent - kSavepointLeadTicks);
    if (s_fc.baselineDeathEpisodes > 0 && minEvent > 1) {
        int lastSoftDeath = -1;
        int scanEnd = std::min(minEvent - 1, static_cast<int>(s_fc.baselineTrail.size()) - 1);
        for (int f = scanEnd; f >= 0; --f) {
            if (s_fc.baselineTrail[static_cast<size_t>(f)].softDeath) {
                lastSoftDeath = f;
                break;
            }
        }
        if (lastSoftDeath >= 0) {
            auto* spLead = selectSavepointForTarget(startLimitFrame);
            if (!spLead || spLead->frame <= lastSoftDeath) {
                auto* spPost = selectSavepointForTarget(std::max(0, minEvent - 1));
                if (spPost && spPost->frame > lastSoftDeath) {
                    startLimitFrame = std::max(0, minEvent - 1);
                }
            }
        }
    }
    Savepoint* sp = nullptr;
    bool loaded = false;
    for (int attempt = 0; attempt < 4; ++attempt) {
        sp = selectSavepointForTarget(startLimitFrame);
        if (!sp) break;
        if (restoreSavepointOrStart(pl, sp)) {
            loaded = true;
            break;
        }
        // restoreSavepointOrStart already poisoned sp on mismatch
        startLimitFrame = std::min(startLimitFrame, sp->frame - 1);
    }

    int startFrame = loaded && sp ? sp->frame : 0;
    if (!loaded) {
        restoreSavepointOrStart(pl, nullptr);
        sp = nullptr;
        startFrame = 0;
    }

    r.totalTrials++;
    r.activeSpPtr = sp;
    r.activeSpFrame = sp ? sp->frame : 0;

    s_fc.trialMode = TrialMode::Probe;
    s_fc.trialEventCursor = 0;
    while (s_fc.trialEventCursor < s_fc.trialSchedule.size() &&
           s_fc.trialSchedule[s_fc.trialEventCursor].frame <= s_fc.trialFrame) {
        TrialEvent const& skipped = s_fc.trialSchedule[s_fc.trialEventCursor];
        if (skipped.origIdx == s_fc.trialTargetOrigIdx) s_fc.trialTargetExecuted = true;
        if (s_fc.trialNextOppOrigIdx >= 0 &&
            static_cast<int>(skipped.origIdx) == s_fc.trialNextOppOrigIdx) {
            s_fc.trialNextOppExecuted = true;
        }
        s_fc.trialEventCursor++;
    }

    // During VerifyZero from a savepoint, verify the first 10 ticks tick-by-tick against Baseline
    if (r.phase == ProbePhase::VerifyZero && sp != nullptr) {
        s_fc.trialVerifySpEndFrame = std::min(job.eventFrame - 1, sp->frame + 10);
    } else {
        s_fc.trialVerifySpEndFrame = -1;
    }

    // If VerifyZero had to fall back far behind this click, capture a fresh local savepoint
    // right before the click so subsequent Wave clicks never re-run from far back!
    if (r.phase == ProbePhase::VerifyZero && (job.eventFrame - startFrame) > 480) {
        s_fc.trialRefillSpFrame = std::max(startFrame + 32, job.eventFrame - 32);
    } else {
        s_fc.trialRefillSpFrame = -1;
    }

    s_fc.trialConvergeStreak = 0;
    s_fc.trialStuckTicks = 0;
    s_fc.trialDeathTick = -1;
    s_fc.trialSpDrifted = false;
    s_fc.trialDead = false;
    s_fc.trialReachedEnd = false;
    s_fc.trialFinished = false;
    s_fc.trialResult = false;
    r.trialActive = true;
    return true;
}

static void prepareAdaptQueue(ProbeJob const& job, int delta, ProbeRunnerState& r) {
    r.adaptCount = 0;
    r.adaptCursor = 0;
    if (!job.isContinuous || job.nextOppIdx < 0 || delta == 0) return;

    int holdLen = job.nextOppFrame - job.eventFrame;
    int maxCands = (holdLen <= 14) ? 1 : 2;
    int sgn = (delta > 0) ? 1 : -1;
    int shifted = job.eventFrame + delta;
    int maxAbsK = std::min(kMaxProbeShift + 1, std::abs(delta) + 1);
    std::array<int, 2> cands = {
        delta,
        delta - sgn
    };

    for (int k : cands) {
        if (k == 0) continue;
        if ((k * sgn) <= 0) continue; // Keep same sign as delta; never invert direction
        if (std::abs(k) > maxAbsK) continue;

        int candNext = job.nextOppFrame + k;
        if (candNext <= shifted) continue;
        if (job.nextAfterOppFrame >= 0 && candNext >= job.nextAfterOppFrame) continue;

        bool dup = false;
        for (int i = 0; i < r.adaptCount; ++i) {
            if (r.adaptQueue[static_cast<size_t>(i)] == k) {
                dup = true;
                break;
            }
        }
        if (dup) continue;
        if (r.adaptCount < maxCands) {
            r.adaptQueue[static_cast<size_t>(r.adaptCount++)] = k;
        }
    }
}

static void startCandidateDelta(ProbeJob const& job, int delta, ProbeRunnerState& r) {
    r.reqDelta = delta;
    prepareAdaptQueue(job, delta, r);

    // If raw (adaptK = 0) would collide with/cross nextOppFrame in continuous mode, start directly with first valid adaptK
    if (job.isContinuous && job.nextOppIdx >= 0 && (job.eventFrame + delta) >= job.nextOppFrame) {
        if (r.adaptCount > 0) {
            r.reqAdaptK = r.adaptQueue[static_cast<size_t>(r.adaptCursor++)];
        } else {
            r.reqAdaptK = 0;
        }
    } else {
        r.reqAdaptK = 0;
    }
}

static void initJobProbeRunner(ProbeJob const& job, ProbeRunnerState& r) {
    (void)job;
    r = ProbeRunnerState{};
    r.initialized = true;
    r.phase = ProbePhase::VerifyZero;
    r.reqDelta = 0;
    r.reqAdaptK = 0;
}

static void pushExcludedEntry(ProbeJob const& job) {
    FrameWindowEntry entry;
    entry.eventIndex = job.eventIndex;
    entry.frame = job.eventFrame;
    entry.down = job.down;
    entry.player2 = job.player2;
    entry.percent = job.percentAtEvent;
    entry.earlyFrames = 0;
    entry.lateFrames = 0;
    entry.window = 0;
    entry.windowFloat = 0.0f;
    entry.excluded = true;
    s_fc.eventToEntryIdx[entry.eventIndex] = s_fc.entries.size();
    s_fc.entries.push_back(entry);
}

static void commitMeasuredJob(ProbeJob const& job, ProbeRunnerState const& r) {
    FrameWindowEntry entry;
    entry.eventIndex = job.eventIndex;
    entry.frame = job.eventFrame;
    entry.down = job.down;
    entry.player2 = job.player2;
    entry.percent = job.percentAtEvent;

    int intWindow = r.earlyPass + r.latePass + 1;
    // Exclude inputs that never failed on either side or exceed the 12-frame tracking cap
    if ((!r.earlyFailed && !r.lateFailed) ||
        intWindow <= 0 ||
        intWindow > kMaxTrackedWindow) {
        entry.earlyFrames = r.earlyPass;
        entry.lateFrames = r.latePass;
        entry.window = intWindow;
        entry.windowFloat = static_cast<float>(intWindow);
        entry.excluded = true;
    } else {
        entry.earlyFrames = r.earlyPass;
        entry.lateFrames = r.latePass;
        entry.window = std::max(1, intWindow);
        entry.windowFloat = static_cast<float>(entry.window);
        entry.excluded = false;
    }

    log::info(
        "[FrameCounter] #{} f={} {} mode=0x{:x} cont={} h={} -> early={}({}) late={}({}) win={} excl={}",
        job.eventIndex,
        job.eventFrame,
        job.down ? "DOWN" : "UP",
        job.playerMode,
        job.isContinuous ? 1 : 0,
        job.horizonFrame,
        r.earlyPass,
        r.earlyFailed ? "F" : "C",
        r.latePass,
        r.lateFailed ? "F" : "C",
        entry.window,
        entry.excluded ? 1 : 0
    );

    s_fc.eventToEntryIdx[entry.eventIndex] = s_fc.entries.size();
    s_fc.entries.push_back(entry);
}

static void beginLatePhaseOrCommit(ProbeJob const& job, ProbeRunnerState& r) {
    if (job.maxDeltaAllowed < 1 || r.earlyPass + 1 > kMaxTrackedWindow) {
        r.latePass = 0;
        r.lateFailed = false;
        commitMeasuredJob(job, r);
        s_fc.activeJobIdx++;
        r.initialized = false;
        return;
    }
    r.phase = ProbePhase::SearchLate;
    startCandidateDelta(job, 1, r);
}

static void advanceProbeStateMachine(ProbeJob const& job, ProbeRunnerState& r, bool ok) {
    r.trialActive = false;

    switch (r.phase) {
        case ProbePhase::VerifyZero: {
            if (ok) {
                r.earlyPass = 0;
                r.earlyFailed = false;
                r.latePass = 0;
                r.lateFailed = false;
                if (job.minDeltaAllowed <= -1) {
                    r.phase = ProbePhase::SearchEarly;
                    startCandidateDelta(job, -1, r);
                } else {
                    beginLatePhaseOrCommit(job, r);
                }
                return;
            }

            // Never shrink horizon on VerifyZero failure — poison savepoint and retry up to 2 nearby savepoints
            if (r.activeSpPtr != nullptr && r.spRetries < 2) {
                log::info(
                    "[FrameCounter] Poisoning savepoint f={} on job #{} (drift={} death={} retry={})",
                    r.activeSpPtr->frame,
                    job.eventIndex,
                    s_fc.trialSpDrifted ? 1 : 0,
                    s_fc.trialDeathTick,
                    r.spRetries + 1
                );
                r.activeSpPtr->poisoned = true;
                r.activeSpPtr = nullptr;
                r.spRetries++;
                r.reqDelta = 0;
                r.reqAdaptK = 0;
                return;
            }
            if (r.activeSpPtr != nullptr) {
                r.activeSpPtr->poisoned = true;
                r.activeSpPtr = nullptr;
            }

            log::warn(
                "[FrameCounter] Job #{} (f={}) failed VerifyZero (death={} retries={}) -> excluded",
                job.eventIndex,
                job.eventFrame,
                s_fc.trialDeathTick,
                r.spRetries
            );
            pushExcludedEntry(job);
            s_fc.activeJobIdx++;
            r.initialized = false;
            return;
        }

        case ProbePhase::SearchEarly: {
            if (ok) {
                r.earlyPass = -r.reqDelta;
                if (r.earlyPass + 1 > kMaxTrackedWindow || r.totalTrials >= 30) {
                    r.earlyFailed = false;
                    r.latePass = 0;
                    r.lateFailed = false;
                    commitMeasuredJob(job, r);
                    s_fc.activeJobIdx++;
                    r.initialized = false;
                    return;
                }
                if (r.reqDelta - 1 >= job.minDeltaAllowed) {
                    startCandidateDelta(job, r.reqDelta - 1, r);
                    return;
                }
                r.earlyFailed = false;
                beginLatePhaseOrCommit(job, r);
                return;
            }

            // Continuous modes (Wave/Ship/Swing): if player survived the shifted tick itself
            // and died later due to unadapted next event, try bounded adaptive shifts for nextOpp
            int shiftedFrame = job.eventFrame + r.reqDelta;
            if (job.isContinuous &&
                r.totalTrials < 30 &&
                r.adaptCursor < r.adaptCount &&
                (s_fc.trialDeathTick <= 0 || s_fc.trialDeathTick > shiftedFrame + 1)) {
                r.reqAdaptK = r.adaptQueue[static_cast<size_t>(r.adaptCursor++)];
                return;
            }

            r.earlyFailed = true;
            beginLatePhaseOrCommit(job, r);
            return;
        }

        case ProbePhase::SearchLate: {
            if (ok) {
                r.latePass = r.reqDelta;
                if (r.earlyPass + r.latePass + 1 > kMaxTrackedWindow || r.totalTrials >= 30) {
                    r.lateFailed = false;
                    commitMeasuredJob(job, r);
                    s_fc.activeJobIdx++;
                    r.initialized = false;
                    return;
                }
                if (r.reqDelta + 1 <= job.maxDeltaAllowed) {
                    startCandidateDelta(job, r.reqDelta + 1, r);
                    return;
                }
                r.lateFailed = false;
                commitMeasuredJob(job, r);
                s_fc.activeJobIdx++;
                r.initialized = false;
                return;
            }

            int shiftedFrame = job.eventFrame + r.reqDelta;
            if (job.isContinuous &&
                r.totalTrials < 30 &&
                r.adaptCursor < r.adaptCount &&
                (s_fc.trialDeathTick <= 0 || s_fc.trialDeathTick > shiftedFrame + 1)) {
                r.reqAdaptK = r.adaptQueue[static_cast<size_t>(r.adaptCursor++)];
                return;
            }

            r.lateFailed = true;
            commitMeasuredJob(job, r);
            s_fc.activeJobIdx++;
            r.initialized = false;
            return;
        }

        case ProbePhase::Done:
        default:
            commitMeasuredJob(job, r);
            s_fc.activeJobIdx++;
            r.initialized = false;
            return;
    }
}



static bool savePlaybackToDisk(
    std::string const& name,
    std::string const& sourceMacro,
    std::vector<ReplayInputEvent> const& events,
    std::vector<FrameWindowEntry> const& entries
) {
    try {
        std::string clean = sanitizePlaybackFilename(name);
        auto dir = getPlaybacksDir();
        if (dir.empty()) return false;
        auto path = dir / (clean + ".fwc.json");

        matjson::Value root = matjson::Value::object();
        root["format"] = "axis-fwc-playback-v2";
        root["name"] = clean;
        root["sourceMacro"] = sourceMacro;
        root["fps"] = 240;

        std::vector<matjson::Value> evArr;
        evArr.reserve(events.size());
        for (auto const& ev : events) {
            matjson::Value item = matjson::Value::object();
            item["frame"] = ev.frame;
            item["button"] = ev.button;
            item["p2"] = ev.player2;
            item["down"] = ev.down;
            if (std::isfinite(ev.stepOffset) && ev.stepOffset > 0.0001) {
                item["stepOffset"] = std::clamp(ev.stepOffset, 0.0, 0.9999);
            }
            if (std::isfinite(ev.x) && std::abs(ev.x) > 0.01f) item["x"] = static_cast<double>(ev.x);
            if (std::isfinite(ev.y) && std::abs(ev.y) > 0.01f) item["y"] = static_cast<double>(ev.y);
            evArr.push_back(std::move(item));
        }
        root["inputs"] = std::move(evArr);

        std::vector<matjson::Value> winArr;
        winArr.reserve(entries.size());
        for (auto const& e : entries) {
            matjson::Value w = matjson::Value::object();
            w["idx"] = static_cast<int>(e.eventIndex);
            w["frame"] = e.frame;
            w["down"] = e.down;
            w["p2"] = e.player2;
            w["early"] = e.earlyFrames;
            w["late"] = e.lateFrames;
            w["window"] = e.window;
            w["wf"] = std::isfinite(e.windowFloat) ? static_cast<double>(e.windowFloat) : 0.0;
            w["pct"] = std::isfinite(e.percent) ? static_cast<double>(e.percent) : 0.0;
            w["excluded"] = e.excluded;
            winArr.push_back(std::move(w));
        }
        root["windows"] = std::move(winArr);

        return writeTextAtomic(path, root.dump(2));
    } catch (...) {
        return false;
    }
}

} // namespace

// -----------------------------------------------------------------------------
// Public API
// -----------------------------------------------------------------------------

int bucketIndexForWindow(float windowFloat) {
    if (!std::isfinite(windowFloat) || windowFloat <= 0.0f || windowFloat > static_cast<float>(kMaxTrackedWindow) + 0.001f) return -1;
    if (windowFloat <= 1.0f) return static_cast<int>(FrameWindowBucket::B_0_1);
    if (windowFloat <= 2.0f) return static_cast<int>(FrameWindowBucket::B_1_2);
    if (windowFloat <= 3.0f) return static_cast<int>(FrameWindowBucket::B_2_3);
    if (windowFloat <= 4.0f) return static_cast<int>(FrameWindowBucket::B_3_4);
    if (windowFloat <= 5.0f) return static_cast<int>(FrameWindowBucket::B_4_5);
    if (windowFloat <= 6.0f) return static_cast<int>(FrameWindowBucket::B_5_6);
    if (windowFloat <= 8.0f) return static_cast<int>(FrameWindowBucket::B_6_8);
    if (windowFloat <= 10.0f) return static_cast<int>(FrameWindowBucket::B_8_10);
    return static_cast<int>(FrameWindowBucket::B_10_12);
}

int bucketIndexForWindow(int window) {
    return bucketIndexForWindow(static_cast<float>(window));
}

const char* bucketShortLabel(int bucketIdx) {
    if (bucketIdx < 0 || bucketIdx >= kBucketCount) return "";
    return kBuckets[bucketIdx].shortLabel;
}

const char* bucketLongLabel(int bucketIdx) {
    if (bucketIdx < 0 || bucketIdx >= kBucketCount) return "";
    return kBuckets[bucketIdx].longLabel;
}

void startAnalysis() {
    auto* pl = PlayLayer::get();
    if (!pl || !pl->m_player1) {
        showQuickToast("Open a level first to analyze macro", ToastIcon::Warning, 1.0f);
        return;
    }
    auto const& evs = getRuntimeState().replayEvents;
    if (evs.empty()) {
        showQuickToast("Select or load a macro first", ToastIcon::Warning, 1.0f);
        return;
    }

    if (s_fc.analyzing) {
        cancelAnalysis();
    }

    freeSavepoints();
    clearWorldMarkers();
    stopActiveBellSfx();
    s_fc.entries.clear();
    s_fc.eventToEntryIdx.clear();
    s_fc.probeJobs.clear();
    s_fc.baselineTrail.clear();
    s_fc.hasCachedData = false;
    s_fc.playbackActive = false;
    s_fc.pendingShowcaseReset = false;
    s_fc.cachedTotalRaw = 0.0f;
    s_fc.liveStats = FrameCounterStats{};
    s_fc.triggeredThisRun.clear();
    std::memset(s_fc.hasPressedThisRun, 0, sizeof(s_fc.hasPressedThisRun));

    s_fc.boundPlayLayer = pl;
    s_fc.boundLevelId = (pl->m_level) ? static_cast<uint64_t>(pl->m_level->m_levelID.value()) : 0;
    s_fc.savedUserPaused = pl->m_isPaused;
    s_fc.savedUserPractice = pl->m_isPracticeMode;

    s_fc.analyzing = true;
    s_fc.analysisUseExternalCbf = isExternalCbfModActive();
    s_fc.analysisUseVanillaCbs = !s_fc.analysisUseExternalCbf && isVanillaCbsActive();
    s_fc.progressStep = 1;
    s_fc.baselineStarted = false;
    s_fc.baselineDead = false;
    s_fc.baselineReachedEnd = false;
    s_fc.baselineMaxValidTick = 0;
    s_fc.baselineWouldDieThisTick = false;
    s_fc.baselinePrevTickDied = false;
    s_fc.baselineDeathEpisodes = 0;
    s_fc.baselineTotalDeathTicks = 0;
    s_fc.baselineConsecDeathTicks = 0;
    s_fc.baselineRecoverCleanTicks = 0;
    s_fc.baselineNeedRecoverSp = false;
    s_fc.lastBaselineTimeWarp = 1.0f;
    s_fc.parityTrail.clear();
    s_fc.parityMismatchLogged = false;
    s_fc.parityCheckActive = false;
    s_fc.parityDestroyLogs = 0;
    s_fc.activeJobIdx = 0;
    s_fc.probeRunner = ProbeRunnerState{};
    s_fc.trialMode = TrialMode::None;
    s_fc.trialRefillSpFrame = -1;
    s_fc.trialFinished = false;
    s_fc.trialDead = false;
    s_fc.trialSpDrifted = false;
    s_fc.trialReachedEnd = false;

    if (s_fc.pendingAnalyzeMacroName.empty()) {
        s_fc.sourceMacroName = Config::get().getString("replay.filename", "axis_replay");
    } else {
        s_fc.sourceMacroName = s_fc.pendingAnalyzeMacroName;
        s_fc.pendingAnalyzeMacroName.clear();
    }
    if (s_fc.sourceMacroName.empty()) s_fc.sourceMacroName = "axis_replay";

    int maxF = 0;
    for (auto const& e : evs) {
        if (e.frame > maxF) maxF = e.frame;
    }
    s_fc.baselineLastInputFrame = maxF;
    s_fc.baselineMaxTick = maxF + kBaselineTailTicks;
    // Purely deterministic savepoint cadence derived solely from macro length
    s_fc.savepointStepFrames = std::max(120, s_fc.baselineMaxTick / static_cast<int>(kMaxSavepoints - 4));
    s_fc.baselineTrail.resize(static_cast<size_t>(s_fc.baselineMaxTick + 8));

    bool hasDown[2][4]{};
    s_fc.probeJobs.reserve(evs.size());
    for (size_t i = 0; i < evs.size(); ++i) {
        auto const& ev = evs[i];
        int pIdx = ev.player2 ? 1 : 0;
        int btn = std::clamp(ev.button, 1, 3);

        ProbeJob job;
        job.eventIndex = i;
        job.eventFrame = ev.frame;
        job.eventStepOffset = ev.stepOffset;
        job.down = ev.down;
        job.player2 = ev.player2;
        job.button = btn;

        // Exclude frame <= 0 spawn artifacts and orphaned initial releases
        if (ev.frame <= 0) {
            job.forceExcluded = true;
        } else if (ev.down) {
            hasDown[pIdx][btn] = true;
        } else if (!hasDown[pIdx][btn]) {
            job.forceExcluded = true;
        } else {
            hasDown[pIdx][btn] = false;
        }

        if (!job.forceExcluded) {
            // Previous opposite event (same player & button)
            for (int p = static_cast<int>(i) - 1; p >= 0; --p) {
                if (evs[static_cast<size_t>(p)].player2 == ev.player2 &&
                    std::clamp(evs[static_cast<size_t>(p)].button, 1, 3) == btn &&
                    evs[static_cast<size_t>(p)].down != ev.down) {
                    job.prevOppIdx = p;
                    job.prevOppFrame = evs[static_cast<size_t>(p)].frame;
                    break;
                }
            }
            // Next opposite event (same player & button) + the event immediately following it
            for (size_t n = i + 1; n < evs.size(); ++n) {
                if (evs[n].player2 == ev.player2 &&
                    std::clamp(evs[n].button, 1, 3) == btn &&
                    evs[n].down != ev.down) {
                    job.nextOppIdx = static_cast<int>(n);
                    job.nextOppFrame = evs[n].frame;
                    for (size_t m = n + 1; m < evs.size(); ++m) {
                        if (evs[m].player2 == ev.player2 &&
                            std::clamp(evs[m].button, 1, 3) == btn) {
                            job.nextAfterOppIdx = static_cast<int>(m);
                            job.nextAfterOppFrame = evs[m].frame;
                            break;
                        }
                    }
                    break;
                }
            }
            // Next DOWN push for same player & button
            for (size_t n = i + 1; n < evs.size(); ++n) {
                if (evs[n].player2 == ev.player2 &&
                    std::clamp(evs[n].button, 1, 3) == btn &&
                    evs[n].down) {
                    job.nextSamePushIdx = static_cast<int>(n);
                    job.nextSamePushFrame = evs[n].frame;
                    break;
                }
            }
        }

        s_fc.probeJobs.push_back(std::move(job));
    }

    refreshHudNumbersAndStyle();
    if (pl->m_isPaused || isPauseLayerOpen()) {
        syncAnalysisMuteState(false);
        showQuickToast("Analysis armed - exit pause menu to start", ToastIcon::Info, 1.0f);
    }
}

void analyzeMacroByName(const std::string& macroName) {
    if (macroName.empty()) {
        startAnalysis();
        return;
    }
    if (!loadReplay(macroName, false)) {
        showQuickToast(fmt::format("Could not load macro '{}'", macroName), ToastIcon::Error, 1.0f);
        return;
    }
    Config::get().setString("replay.filename", macroName);
    Config::get().markDirty();
    s_fc.pendingAnalyzeMacroName = macroName;
    startAnalysis();
}

void cancelAnalysis() {
    commitAnalysisCancellation();
}

void clearAnalysis() {
    cancelAnalysis();
    clearWorldMarkers();
    stopActiveBellSfx();
    s_fc.entries.clear();
    s_fc.eventToEntryIdx.clear();
    s_fc.probeJobs.clear();
    s_fc.baselineTrail.clear();
    s_fc.hasCachedData = false;
    s_fc.playbackActive = false;
    s_fc.pendingShowcaseReset = false;
    s_fc.cachedTotalRaw = 0.0f;
    s_fc.activePlaybackName.clear();
    s_fc.analyzedFingerprint = 0;
    s_fc.liveStats = FrameCounterStats{};
    s_fc.triggeredThisRun.clear();
    std::memset(s_fc.hasPressedThisRun, 0, sizeof(s_fc.hasPressedThisRun));
    refreshHudNumbersAndStyle();
}

void invalidateCache() {
    if (s_fc.analyzing) {
        cancelAnalysis();
    }
    clearWorldMarkers();
    stopActiveBellSfx();
    s_fc.entries.clear();
    s_fc.eventToEntryIdx.clear();
    s_fc.hasCachedData = false;
    s_fc.playbackActive = false;
    s_fc.pendingShowcaseReset = false;
    s_fc.cachedTotalRaw = 0.0f;
    s_fc.activePlaybackName.clear();
    s_fc.analyzedFingerprint = 0;
    s_fc.liveStats = FrameCounterStats{};
    s_fc.triggeredThisRun.clear();
    std::memset(s_fc.hasPressedThisRun, 0, sizeof(s_fc.hasPressedThisRun));
    refreshHudNumbersAndStyle();
}

void stepAnalysis() {
    auto* pl = PlayLayer::get();
    if (!pl || !pl->m_player1 || pl != s_fc.boundPlayLayer) {
        if (s_fc.analyzing) cancelAnalysis();
        return;
    }
    if (!s_fc.analyzing) return;
    if (pl->m_isPaused || isPauseLayerOpen()) {
        syncAnalysisMuteState(false);
        return;
    }
    syncAnalysisMuteState(true);

    auto const& evs = getRuntimeState().replayEvents;
    if (evs.empty()) {
        cancelAnalysis();
        return;
    }

    using Clock = std::chrono::steady_clock;
    auto tStart = Clock::now();
    auto elapsedMs = [&]() {
        return std::chrono::duration<double, std::milli>(Clock::now() - tStart).count();
    };

    if (s_fc.progressStep == 1) {
        AnalysisStepGuard guard(pl);

        if (!s_fc.baselineStarted) {
            // Clear any pre-existing user Practice checkpoints before Baseline begins
            pl->removeAllCheckpoints();

            s_fc.trialSchedule.clear();
            s_fc.trialSchedule.reserve(evs.size());
            for (size_t i = 0; i < evs.size(); ++i) {
                auto const& ev = evs[i];
                s_fc.trialSchedule.push_back({
                    ev.frame,
                    static_cast<float>(std::clamp(ev.stepOffset, 0.0, 0.999)),
                    ev.down,
                    std::clamp(ev.button, 1, 3),
                    ev.player2,
                    i
                });
            }
            bool sortSubAlpha = s_fc.analysisUseExternalCbf || s_fc.analysisUseVanillaCbs;
            std::stable_sort(s_fc.trialSchedule.begin(), s_fc.trialSchedule.end(), [sortSubAlpha](TrialEvent const& a, TrialEvent const& b) {
                if (a.frame != b.frame) return a.frame < b.frame;
                if (sortSubAlpha && std::abs(a.subAlpha - b.subAlpha) > 1e-4f) return a.subAlpha < b.subAlpha;
                return a.origIdx < b.origIdx;
            });

            if (!restoreSavepointOrStart(pl, nullptr)) {
                return;
            }
            s_fc.trialMode = TrialMode::Baseline;
            s_fc.trialEventCursor = 0;
            s_fc.trialVerifySpEndFrame = -1;
            s_fc.trialConvergeStreak = 0;
            s_fc.trialStuckTicks = 0;
            s_fc.trialDeathTick = -1;
            s_fc.trialSpDrifted = false;
            s_fc.trialDead = false;
            s_fc.trialReachedEnd = false;
            s_fc.trialFinished = false;
            s_fc.baselineDead = false;
            s_fc.baselineReachedEnd = false;
            s_fc.baselineMaxValidTick = 0;
            s_fc.baselineWouldDieThisTick = false;
            s_fc.baselinePrevTickDied = false;
            s_fc.baselineDeathEpisodes = 0;
            s_fc.baselineTotalDeathTicks = 0;
            s_fc.baselineConsecDeathTicks = 0;
            s_fc.baselineRecoverCleanTicks = 0;
            s_fc.baselineNeedRecoverSp = false;
            s_fc.lastBaselineTimeWarp = pl->m_gameState.m_timeWarp;
            s_fc.lastSavepointFrame = -1000;
            recordBaselineSnapshot(pl, 0);
            s_fc.baselineStarted = true;
        }

        while (s_fc.trialFrame < s_fc.baselineMaxTick &&
               !s_fc.trialDead && !s_fc.trialReachedEnd) {
            int prevFrame = s_fc.trialFrame;
            s_fc.baselineWouldDieThisTick = false;
            pl->m_started = true;
            pl->m_resumeTimer = 0;
            pl->update(computeSingleTickDt(pl));
            if (std::abs(pl->m_gameState.m_timeWarp - s_fc.lastBaselineTimeWarp) > 1e-4f) {
                log::info(
                    "[FrameCounter] Baseline TimeWarp @ tick {}: {:.3f} -> {:.3f}",
                    s_fc.trialFrame,
                    s_fc.lastBaselineTimeWarp,
                    pl->m_gameState.m_timeWarp
                );
                s_fc.lastBaselineTimeWarp = pl->m_gameState.m_timeWarp;
            }
            if (pl->m_player1->m_isDead ||
                (pl->m_gameState.m_isDualMode && pl->m_player2 && pl->m_player2->m_isDead)) {
                s_fc.trialDead = true;
            }
            if (pl->m_hasCompletedLevel) {
                s_fc.trialReachedEnd = true;
            }
            if (s_fc.trialFrame == prevFrame) {
                if (++s_fc.trialStuckTicks >= 300) break;
            } else {
                s_fc.trialStuckTicks = 0;
            }

            if (!s_fc.trialDead && !s_fc.trialReachedEnd) {
                if (s_fc.baselineWouldDieThisTick) {
                    s_fc.baselineTotalDeathTicks++;
                    s_fc.baselineConsecDeathTicks++;
                    s_fc.baselineRecoverCleanTicks = 0;
                    s_fc.baselineNeedRecoverSp = true;
                    if (s_fc.trialFrame >= 0 && static_cast<size_t>(s_fc.trialFrame) < s_fc.baselineTrail.size()) {
                        s_fc.baselineTrail[static_cast<size_t>(s_fc.trialFrame)].softDeath = true;
                    }
                    if (!s_fc.baselinePrevTickDied) {
                        s_fc.baselineDeathEpisodes++;
                        log::warn(
                            "[FrameCounter] Baseline soft-passed death #{} at tick {} pos=({:.1f},{:.1f}) mode=0x{:x}",
                            s_fc.baselineDeathEpisodes,
                            s_fc.trialFrame,
                            pl->m_player1 ? pl->m_player1->m_position.x : 0.0f,
                            pl->m_player1 ? pl->m_player1->m_position.y : 0.0f,
                            encodeCombinedModeMask(pl)
                        );
                    }
                    s_fc.baselinePrevTickDied = true;
                } else {
                    s_fc.baselinePrevTickDied = false;
                    s_fc.baselineConsecDeathTicks = 0;
                    if (s_fc.baselineNeedRecoverSp) {
                        s_fc.baselineRecoverCleanTicks++;
                    }
                }
            }

            if (!s_fc.trialDead && !s_fc.trialReachedEnd && !s_fc.savepointsDisabled &&
                !s_fc.baselineWouldDieThisTick && s_fc.baselineConsecDeathTicks == 0) {
                if (s_fc.baselineNeedRecoverSp && s_fc.baselineRecoverCleanTicks >= 2) {
                    size_t prevSpCount = s_fc.savepoints.size();
                    captureAnalysisSavepoint(pl, s_fc.trialFrame, true);
                    if (s_fc.savepoints.size() > prevSpCount) {
                        s_fc.baselineNeedRecoverSp = false;
                    }
                } else {
                    captureAnalysisSavepoint(pl, s_fc.trialFrame);
                }
            }
            s_fc.baselineWouldDieThisTick = false;

            if (s_fc.trialDead) {
                s_fc.baselineDead = true;
                break;
            }
            if (s_fc.trialReachedEnd) {
                s_fc.baselineReachedEnd = true;
                break;
            }
            if ((s_fc.trialFrame & 15) == 0 && elapsedMs() >= kStepBudgetMs) {
                return;
            }
        }

        auto& cfgRef = Config::get();
        auto const& fastCfg = cfgRef.fast();
        auto* gmPtr = GameManager::sharedState();
        log::info(
            "[FrameCounter] Baseline done: ticks={}, validMax={}, reachedEnd={}, dead={}, savepoints={}, events={}, extCbf={}, cbs={}, cos={}, plCos={}, plCbs={}, tps={}, tw={:.3f}, noclip={}, noCol={}, hbMult={}, softDeaths={}, softTicks={}, pos=({:.1f},{:.1f}), mode=0x{:x}",
            s_fc.trialFrame,
            s_fc.baselineMaxValidTick,
            s_fc.baselineReachedEnd ? 1 : 0,
            s_fc.baselineDead ? 1 : 0,
            s_fc.savepoints.size(),
            evs.size(),
            s_fc.analysisUseExternalCbf ? 1 : 0,
            s_fc.analysisUseVanillaCbs ? 1 : 0,
            (gmPtr && gmPtr->getGameVariable("0176")) ? 1 : 0,
            pl->m_clickOnSteps ? 1 : 0,
            pl->m_clickBetweenSteps ? 1 : 0,
            fastCfg.physicsTpsEnabled ? fastCfg.physicsTps : 240,
            pl->m_gameState.m_timeWarp,
            fastCfg.noclip ? 1 : 0,
            cfgRef.getBool("level.no_collision", false) ? 1 : 0,
            fastCfg.hitboxMultiplier ? 1 : 0,
            s_fc.baselineDeathEpisodes,
            s_fc.baselineTotalDeathTicks,
            pl->m_player1 ? pl->m_player1->m_position.x : 0.0f,
            pl->m_player1 ? pl->m_player1->m_position.y : 0.0f,
            encodeCombinedModeMask(pl)
        );
        if (s_fc.baselineDead || s_fc.baselineDeathEpisodes > 0) {
            size_t dumpStart = (evs.size() > 28) ? 28 : 0;
            size_t dumpEnd = std::min<size_t>(evs.size(), dumpStart + 18);
            for (size_t k = dumpStart; k < dumpEnd; ++k) {
                auto const& rev = evs[k];
                log::info(
                    "[FrameCounter] Ev[{}]: f={} down={} btn={} p2={} off={:.4f}",
                    k, rev.frame, rev.down ? 1 : 0, rev.button, rev.player2 ? 1 : 0, rev.stepOffset
                );
            }
        }

        // Configure gamemode, bounds, and exact horizon for every ProbeJob from real Baseline trail
        int endCap = s_fc.baselineReachedEnd
            ? (s_fc.baselineMaxValidTick + kEndWallExtraTicks)
            : s_fc.baselineMaxValidTick;

        for (auto& job : s_fc.probeJobs) {
            if (job.forceExcluded) continue;

            int minReqValid = s_fc.baselineReachedEnd ? (job.eventFrame + 1) : (job.eventFrame + 4);
            if (job.eventFrame <= 0 || job.eventFrame > s_fc.baselineMaxValidTick ||
                s_fc.baselineMaxValidTick < minReqValid) {
                job.baselineValid = false;
                continue;
            }

            int modeSampleTick = std::max(0, job.eventFrame - 1);
            if (static_cast<size_t>(modeSampleTick) >= s_fc.baselineTrail.size() ||
                !s_fc.baselineTrail[static_cast<size_t>(modeSampleTick)].valid) {
                modeSampleTick = job.eventFrame;
            }
            if (static_cast<size_t>(modeSampleTick) < s_fc.baselineTrail.size() &&
                s_fc.baselineTrail[static_cast<size_t>(modeSampleTick)].valid) {
                job.playerMode = extractPlayerMode(
                    s_fc.baselineTrail[static_cast<size_t>(modeSampleTick)].combinedModeMask,
                    job.player2
                );
            } else {
                job.playerMode = 0;
            }
            job.isContinuous = (job.playerMode & kModeContinuousMask) != 0;
            job.isRobot = (job.playerMode & kModeRobot) != 0;

            // Compute shift bounds [minDeltaAllowed .. maxDeltaAllowed]
            job.minDeltaAllowed = std::max(-kMaxProbeShift, 1 - job.eventFrame);
            if (job.prevOppFrame >= 0) {
                int diff = job.prevOppFrame - job.eventFrame + 1;
                job.minDeltaAllowed = std::max(job.minDeltaAllowed, std::min(0, diff));
            }

            job.maxDeltaAllowed = kMaxProbeShift;
            if (job.down) {
                if (job.isContinuous) {
                    if (job.nextSamePushFrame > 0) {
                        int diff = job.nextSamePushFrame - job.eventFrame - 2;
                        job.maxDeltaAllowed = std::min(job.maxDeltaAllowed, std::max(0, diff));
                    }
                } else {
                    if (job.nextOppFrame >= job.eventFrame) {
                        int origHold = job.nextOppFrame - job.eventFrame;
                        if (!job.isRobot && origHold > kShortTapMaxHoldTicks) {
                            job.maxDeltaAllowed = std::min(job.maxDeltaAllowed, std::max(0, origHold - 1));
                        }
                    }
                    if (job.nextSamePushFrame > 0) {
                        int diff = job.nextSamePushFrame - job.eventFrame - 2;
                        job.maxDeltaAllowed = std::min(job.maxDeltaAllowed, std::max(0, diff));
                    }
                }
            } else {
                if (job.isContinuous) {
                    if (job.nextAfterOppFrame > 0) {
                        int diff = job.nextAfterOppFrame - job.eventFrame - 2;
                        job.maxDeltaAllowed = std::min(job.maxDeltaAllowed, std::max(0, diff));
                    }
                } else if (job.nextOppFrame > 0) {
                    int diff = job.nextOppFrame - job.eventFrame - 1;
                    job.maxDeltaAllowed = std::min(job.maxDeltaAllowed, std::max(0, diff));
                }
            }

            // Compute authoritative horizon (NEVER shrunk during probing!)
            if (job.isContinuous) {
                int targetH = (job.nextOppFrame > job.eventFrame)
                    ? (job.nextOppFrame + 32)
                    : (job.eventFrame + 120);
                if (job.nextSamePushFrame > job.eventFrame) {
                    targetH = std::max(targetH, job.nextSamePushFrame + 12);
                }
                int holdLen = (job.nextOppFrame > job.eventFrame) ? (job.nextOppFrame - job.eventFrame) : 100;
                int capMax = (holdLen <= 16) ? 96 : kContinuousMaxHorizon;
                int minH = std::min(endCap, job.eventFrame + kContinuousMinHorizon);
                int maxH = std::min(endCap, job.eventFrame + capMax);
                job.horizonFrame = std::clamp(targetH, minH, std::max(minH, maxH));
            } else {
                int fullH = std::min(endCap, job.eventFrame + kDiscreteHorizonTicks);
                int portalFrame = -1;
                int scanEnd = std::min(fullH, s_fc.baselineMaxValidTick);
                for (int f = job.eventFrame + 1; f <= scanEnd && static_cast<size_t>(f) < s_fc.baselineTrail.size(); ++f) {
                    auto const& bp = s_fc.baselineTrail[static_cast<size_t>(f)];
                    if (bp.valid && ((extractPlayerMode(bp.combinedModeMask, job.player2) & kModeContinuousMask) != 0)) {
                        portalFrame = f;
                        break;
                    }
                }
                if (portalFrame > 0) {
                    int hAfterPortal = fullH;
                    for (size_t n = job.eventIndex + 1; n < evs.size(); ++n) {
                        if (evs[n].player2 == job.player2 && evs[n].down && evs[n].frame >= portalFrame) {
                            hAfterPortal = std::min(hAfterPortal, evs[n].frame + 24);
                            break;
                        }
                    }
                    int minPortalH = std::min(endCap, portalFrame + 24);
                    job.horizonFrame = std::max(hAfterPortal, minPortalH);
                } else {
                    job.horizonFrame = fullH;
                }
            }

            job.baselineValid = (job.horizonFrame >= job.eventFrame + 1);
        }

        s_fc.progressStep = 2;
        s_fc.activeJobIdx = 0;
        s_fc.probeRunner = ProbeRunnerState{};
        s_fc.entries.clear();
        s_fc.entries.reserve(s_fc.probeJobs.size());
        s_fc.eventToEntryIdx.clear();
        return;
    }

    if (s_fc.progressStep == 2) {
        bool finishedAll = false;
        {
            AnalysisStepGuard guard(pl);

            while (s_fc.activeJobIdx < s_fc.probeJobs.size()) {
                ProbeJob const& activeJob = s_fc.probeJobs[s_fc.activeJobIdx];
                if (activeJob.forceExcluded || !activeJob.baselineValid || activeJob.eventFrame <= 0) {
                    pushExcludedEntry(activeJob);
                    s_fc.activeJobIdx++;
                    s_fc.probeRunner.initialized = false;
                    continue;
                }

                if (!s_fc.probeRunner.initialized) {
                    initJobProbeRunner(activeJob, s_fc.probeRunner);
                }

                if (!s_fc.probeRunner.trialActive) {
                    if (!launchProbeTrial(pl, activeJob, s_fc.probeRunner)) {
                        advanceProbeStateMachine(activeJob, s_fc.probeRunner, false);
                        if (elapsedMs() >= kStepBudgetMs) {
                            return;
                        }
                        continue;
                    }
                    if (elapsedMs() >= kStepBudgetMs) {
                        return;
                    }
                }

                int subIter = 0;
                while (s_fc.probeRunner.trialActive) {
                    int prevFrame = s_fc.trialFrame;
                    pl->m_started = true;
                    pl->m_resumeTimer = 0;
                    pl->update(computeSingleTickDt(pl));
                    if (!s_fc.trialFinished &&
                        (s_fc.trialDead || pl->m_player1->m_isDead ||
                         (pl->m_gameState.m_isDualMode && pl->m_player2 && pl->m_player2->m_isDead))) {
                        s_fc.trialDead = true;
                        s_fc.trialResult = false;
                        s_fc.trialFinished = true;
                    } else if (!s_fc.trialFinished && (s_fc.trialReachedEnd || pl->m_hasCompletedLevel)) {
                        s_fc.trialReachedEnd = true;
                        s_fc.trialResult = true;
                        s_fc.trialFinished = true;
                    }
                    if (!s_fc.trialFinished) {
                        if (s_fc.trialFrame == prevFrame) {
                            if (++s_fc.trialStuckTicks >= 300) {
                                s_fc.trialResult = evaluateHorizonOutcome(pl, s_fc.trialHorizonFrame);
                                s_fc.trialFinished = true;
                            }
                        } else {
                            s_fc.trialStuckTicks = 0;
                        }
                    }

                    if (!s_fc.trialFinished && s_fc.trialFrame >= s_fc.trialHorizonFrame) {
                        s_fc.trialResult = evaluateHorizonOutcome(pl, s_fc.trialHorizonFrame);
                        s_fc.trialFinished = true;
                    }

                    if (s_fc.trialFinished) {
                        advanceProbeStateMachine(activeJob, s_fc.probeRunner, s_fc.trialResult);
                        break;
                    }

                    ++subIter;
                    if ((subIter & 7) == 0 && elapsedMs() >= kStepBudgetMs) {
                        return;
                    }
                }

                if (elapsedMs() >= kStepBudgetMs) {
                    return;
                }
            }

            finishedAll = (s_fc.activeJobIdx >= s_fc.probeJobs.size());
        }

        if (!finishedAll) {
            return;
        }

        s_fc.analyzing = false;
        s_fc.progressStep = 0;
        s_fc.trialMode = TrialMode::None;
        s_fc.baselineStarted = false;
        s_fc.probeJobs.clear();
        s_fc.parityTrail = std::move(s_fc.baselineTrail);
        s_fc.baselineTrail.clear();
        s_fc.parityMismatchLogged = false;
        s_fc.parityCheckActive = !s_fc.parityTrail.empty();
        s_fc.parityDestroyLogs = 0;
        s_fc.trialSchedule.clear();
        s_fc.analyzedFingerprint = computeMacroFingerprint(pl);

        recomputeRawTotalsForEntries(s_fc.entries, s_fc.cachedTotalRaw);

        s_fc.hasCachedData = true;
        s_fc.playbackActive = true;
        s_fc.pendingShowcaseReset = false;
        s_fc.liveStats = FrameCounterStats{};
        s_fc.liveStats.totalShowcaseRaw = s_fc.cachedTotalRaw;
        s_fc.triggeredThisRun.assign(evs.size(), false);
        std::memset(s_fc.hasPressedThisRun, 0, sizeof(s_fc.hasPressedThisRun));

        std::string baseName = sanitizePlaybackFilename(
            s_fc.sourceMacroName.empty() ? "showcase" : s_fc.sourceMacroName
        );
        auto nameExists = [&](std::string const& cand) {
            for (auto const& ss : s_fc.sessionShowcases) {
                if (ss.name == cand) return true;
            }
            std::error_code ec;
            return std::filesystem::exists(getPlaybacksDir() / (cand + ".fwc.json"), ec);
        };
        std::string outName = baseName;
        int suffix = 2;
        while (nameExists(outName)) {
            outName = fmt::format("{} ({})", baseName, suffix++);
        }

        SessionShowcase ses;
        ses.name = outName;
        ses.sourceMacro = s_fc.sourceMacroName;
        ses.events = evs;
        ses.entries = s_fc.entries;
        s_fc.sessionShowcases.push_back(std::move(ses));

        s_fc.activePlaybackName = outName;

        Config::get().setInt("replay.state", 2);
        Config::get().markDirty();

        // Trigger a real PlayLayer::resetLevel() AFTER Showcase & replay.state=2 are armed so
        // LevelAndReplay resets totalFrames=0, replayPlaybackCursor=0, HUD, markers, and music!
        finishCleanupPlayLayer(pl, true);
        s_fc.boundPlayLayer = nullptr;
        refreshHudNumbersAndStyle();

        auto stats = getCachedMacroStats();
        if (s_fc.baselineDead) {
            showQuickToast(
                fmt::format("Showcase '{}' partial ({} timings, Baseline died @ {}f)", outName, stats.analyzedCount, s_fc.baselineMaxValidTick),
                ToastIcon::Warning,
                1.5f
            );
        } else {
            showQuickToast(
                fmt::format("Showcase '{}' ready ({} timings, {:.2f} raw)", outName, stats.analyzedCount, s_fc.cachedTotalRaw),
                ToastIcon::Success,
                1.35f
            );
        }
    }
}



// -----------------------------------------------------------------------------
// Showcase Library API
// -----------------------------------------------------------------------------

static PlaybackSummaryInfo computeSummaryFromEntries(
    std::string const& name,
    std::string const& sourceMacro,
    int inputCount,
    std::vector<FrameWindowEntry> const& entries,
    bool savedToDisk
) {
    PlaybackSummaryInfo info;
    info.name = name;
    info.sourceMacro = sourceMacro;
    info.inputCount = inputCount;
    info.savedToDisk = savedToDisk;
    bool incRel = Config::get().getBool("frame_counter.include_releases", true);
    for (auto const& e : entries) {
        if (!e.down && !incRel) continue;
        float wf = (e.windowFloat > 0.001f) ? e.windowFloat : static_cast<float>(e.window);
        if (e.excluded || !std::isfinite(wf) || wf <= 0.0f || wf > static_cast<float>(kMaxTrackedWindow) + 0.001f) continue;
        info.trackedCount++;
        if (wf <= 1.0f) info.oneFrameCount++;
        float r = computeRawContribution(wf);
        info.rawPrecision += r;
        info.withNerves += r * computeNervesMultiplier(e.percent);
    }
    return info;
}

std::vector<PlaybackSummaryInfo> listPlaybacks() {
    std::vector<PlaybackSummaryInfo> out;

    for (auto const& ss : s_fc.sessionShowcases) {
        out.push_back(computeSummaryFromEntries(
            ss.name,
            ss.sourceMacro,
            static_cast<int>(ss.events.size()),
            ss.entries,
            false
        ));
    }

    std::vector<PlaybackSummaryInfo> diskOut;
    try {
        std::error_code ec;
        auto dir = getPlaybacksDir();
        for (auto const& ent : std::filesystem::directory_iterator(dir, ec)) {
            if (ec) break;
            if (!ent.is_regular_file(ec)) continue;
            std::string fname = ent.path().filename().string();
            constexpr const char* kSuffix = ".fwc.json";
            if (fname.size() <= std::strlen(kSuffix)) continue;
            if (fname.compare(fname.size() - std::strlen(kSuffix), std::strlen(kSuffix), kSuffix) != 0) continue;

            PlaybackSummaryInfo info;
            info.name = fname.substr(0, fname.size() - std::strlen(kSuffix));
            info.savedToDisk = true;

            std::ifstream ifs(ent.path(), std::ios::binary);
            if (ifs.is_open()) {
                std::string txt((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
                auto parsed = matjson::parse(txt);
                if (parsed.isOk() && parsed.unwrap().isObject()) {
                    auto const& root = parsed.unwrap();
                    if (root.contains("sourceMacro")) {
                        info.sourceMacro = root["sourceMacro"].asString().unwrapOr("");
                    }
                    if (root.contains("inputs") && root["inputs"].isArray()) {
                        info.inputCount = static_cast<int>(root["inputs"].asArray().unwrap().size());
                    }
                    if (root.contains("windows") && root["windows"].isArray()) {
                        bool incRel = Config::get().getBool("frame_counter.include_releases", true);
                        for (auto const& w : root["windows"].asArray().unwrap()) {
                            if (!w.isObject()) continue;
                            bool down = w.contains("down") ? w["down"].asBool().unwrapOr(true) : true;
                            if (!down && !incRel) continue;
                            bool excl = w.contains("excluded") ? w["excluded"].asBool().unwrapOr(true) : true;
                            int win = w.contains("window") ? w["window"].as<int>().unwrapOr(0) : 0;
                            float wf = w.contains("wf") ? static_cast<float>(w["wf"].asDouble().unwrapOr(0.0)) : static_cast<float>(win);
                            float pct = w.contains("pct") ? static_cast<float>(w["pct"].asDouble().unwrapOr(0.0)) : 0.0f;
                            if (excl || !std::isfinite(wf) || wf <= 0.0f || wf > static_cast<float>(kMaxTrackedWindow) + 0.001f) continue;
                            info.trackedCount++;
                            if (wf <= 1.0f) info.oneFrameCount++;
                            float r = computeRawContribution(wf);
                            info.rawPrecision += r;
                            info.withNerves += r * computeNervesMultiplier(pct);
                        }
                    }
                }
            }
            diskOut.push_back(std::move(info));
        }
    } catch (...) {}

    std::sort(diskOut.begin(), diskOut.end(), [](PlaybackSummaryInfo const& a, PlaybackSummaryInfo const& b) {
        return a.name < b.name;
    });
    for (auto& d : diskOut) {
        out.push_back(std::move(d));
    }
    return out;
}

bool saveShowcaseByName(const std::string& sessionName, const std::string& targetName, bool notify) {
    try {
        std::string cleanTarget = sanitizePlaybackFilename(targetName);
        if (cleanTarget.empty()) return false;

        for (auto it = s_fc.sessionShowcases.begin(); it != s_fc.sessionShowcases.end(); ++it) {
            if (it->name == sessionName) {
                if (!savePlaybackToDisk(cleanTarget, it->sourceMacro, it->events, it->entries)) {
                    if (notify) showQuickToast("Failed to write showcase file", ToastIcon::Error, 1.0f);
                    return false;
                }
                if (s_fc.activePlaybackName == sessionName) {
                    s_fc.activePlaybackName = cleanTarget;
                }
                s_fc.sessionShowcases.erase(it);
                if (PlayLayer::get()) refreshHudNumbersAndStyle();
                if (notify) showQuickToast(fmt::format("Saved showcase '{}'", cleanTarget), ToastIcon::Success, 0.85f);
                return true;
            }
        }
        return saveCurrentPlayback(cleanTarget, notify);
    } catch (...) {
        if (notify) showQuickToast("Error saving showcase", ToastIcon::Error, 1.0f);
        return false;
    }
}

bool saveCurrentPlayback(const std::string& name, bool notify) {
    try {
        if (!s_fc.hasCachedData || s_fc.entries.empty()) {
            if (notify) showQuickToast("Analyze a macro first to create a Showcase", ToastIcon::Warning, 0.9f);
            return false;
        }
        auto const& evs = getRuntimeState().replayEvents;
        if (evs.empty()) {
            if (notify) showQuickToast("No replay events to save", ToastIcon::Warning, 0.9f);
            return false;
        }
        std::string clean = sanitizePlaybackFilename(name);
        if (savePlaybackToDisk(clean, s_fc.sourceMacroName, evs, s_fc.entries)) {
            s_fc.sessionShowcases.erase(
                std::remove_if(s_fc.sessionShowcases.begin(), s_fc.sessionShowcases.end(), [&](SessionShowcase const& ss) {
                    return ss.name == s_fc.activePlaybackName || ss.name == clean;
                }),
                s_fc.sessionShowcases.end()
            );
            s_fc.activePlaybackName = clean;
            if (PlayLayer::get()) refreshHudNumbersAndStyle();
            if (notify) showQuickToast(fmt::format("Saved showcase '{}'", clean), ToastIcon::Success, 0.85f);
            return true;
        }
        if (notify) showQuickToast("Failed to save showcase to disk", ToastIcon::Error, 1.0f);
        return false;
    } catch (...) {
        if (notify) showQuickToast("Error saving showcase", ToastIcon::Error, 1.0f);
        return false;
    }
}

bool loadPlayback(const std::string& name, bool armPlay, bool notify) {
    if (name.empty()) return false;

    if (s_fc.analyzing) {
        cancelAnalysis();
    }
    clearWorldMarkers();
    stopActiveBellSfx();

    auto finalizeLoadedShowcase = [&](std::string const& dispName, std::string const& srcMacro,
                                      std::vector<ReplayInputEvent> events,
                                      std::vector<FrameWindowEntry> entries,
                                      bool showCount) {
        auto& rt = getRuntimeState();
        rt.replayEvents = std::move(events);
        rt.replayPlaybackCursor = 0;
        rt.replayDirty = false;
        rt.continueAfterPlayback = false;

        s_fc.analyzing = false;
        s_fc.progressStep = 0;
        s_fc.entries = std::move(entries);
        recomputeRawTotalsForEntries(s_fc.entries, s_fc.cachedTotalRaw);
        s_fc.eventToEntryIdx.clear();
        for (size_t i = 0; i < s_fc.entries.size(); ++i) {
            s_fc.eventToEntryIdx[s_fc.entries[i].eventIndex] = i;
        }
        s_fc.hasCachedData = true;
        s_fc.playbackActive = armPlay;
        s_fc.activePlaybackName = dispName;
        s_fc.sourceMacroName = srcMacro;
        s_fc.analyzedFingerprint = computeMacroFingerprint(PlayLayer::get());
        s_fc.liveStats = FrameCounterStats{};
        s_fc.liveStats.totalShowcaseRaw = s_fc.cachedTotalRaw;
        s_fc.triggeredThisRun.assign(rt.replayEvents.size(), false);
        std::memset(s_fc.hasPressedThisRun, 0, sizeof(s_fc.hasPressedThisRun));

        if (armPlay) {
            Config::get().setInt("replay.state", 2);
            Config::get().setString("replay.filename", s_fc.sourceMacroName);
            Config::get().markDirty();
            auto* pl = PlayLayer::get();
            s_fc.pendingShowcaseReset = (pl && rt.totalFrames > 0);
        } else {
            s_fc.pendingShowcaseReset = false;
        }

        refreshHudNumbersAndStyle();
        if (notify) {
            if (showCount) {
                showQuickToast(fmt::format("Loaded showcase '{}' ({} inputs)", dispName, rt.replayEvents.size()), ToastIcon::Success, 0.85f);
            } else {
                showQuickToast(fmt::format("Loaded showcase '{}'", dispName), ToastIcon::Success, 0.85f);
            }
        }
    };

    // 1. Check unsaved session Showcases first
    for (auto const& ss : s_fc.sessionShowcases) {
        if (ss.name == name) {
            finalizeLoadedShowcase(ss.name, ss.sourceMacro, ss.events, ss.entries, false);
            return true;
        }
    }

    // 2. Load persisted Showcase from disk (.fwc.json)
    try {
        std::string clean = sanitizePlaybackFilename(name);
        auto path = getPlaybacksDir() / (clean + ".fwc.json");
        std::error_code ec;
        if (!std::filesystem::exists(path, ec)) return false;

        std::ifstream ifs(path, std::ios::binary);
        if (!ifs.is_open()) return false;
        std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        auto parsed = matjson::parse(content);
        if (!parsed.isOk() || !parsed.unwrap().isObject()) return false;

        auto const& root = parsed.unwrap();
        if (!root.contains("inputs") || !root["inputs"].isArray() ||
            !root.contains("windows") || !root["windows"].isArray()) {
            return false;
        }

        std::vector<ReplayInputEvent> loadedEvents;
        for (auto const& item : root["inputs"].asArray().unwrap()) {
            if (!item.isObject()) continue;
            ReplayInputEvent ev;
            if (item.contains("frame")) ev.frame = item["frame"].as<int>().unwrapOr(0);
            if (item.contains("button")) ev.button = item["button"].as<int>().unwrapOr(1);
            if (item.contains("p2")) ev.player2 = item["p2"].asBool().unwrapOr(false);
            if (item.contains("down")) ev.down = item["down"].asBool().unwrapOr(true);
            if (item.contains("stepOffset")) ev.stepOffset = std::clamp(item["stepOffset"].asDouble().unwrapOr(0.0), 0.0, 0.9999);
            if (item.contains("x")) ev.x = static_cast<float>(item["x"].asDouble().unwrapOr(0.0));
            if (item.contains("y")) ev.y = static_cast<float>(item["y"].asDouble().unwrapOr(0.0));
            loadedEvents.push_back(ev);
        }

        std::vector<FrameWindowEntry> loadedEntries;
        for (auto const& w : root["windows"].asArray().unwrap()) {
            if (!w.isObject()) continue;
            FrameWindowEntry e;
            e.eventIndex = static_cast<size_t>(std::max(0, w["idx"].as<int>().unwrapOr(0)));
            e.frame = w["frame"].as<int>().unwrapOr(0);
            e.down = w["down"].asBool().unwrapOr(true);
            e.player2 = w["p2"].asBool().unwrapOr(false);
            e.earlyFrames = w["early"].as<int>().unwrapOr(0);
            e.lateFrames = w["late"].as<int>().unwrapOr(0);
            e.window = w["window"].as<int>().unwrapOr(0);
            e.windowFloat = w.contains("wf")
                ? static_cast<float>(w["wf"].asDouble().unwrapOr(static_cast<double>(e.window)))
                : static_cast<float>(e.window);
            e.percent = static_cast<float>(w["pct"].asDouble().unwrapOr(0.0));
            e.excluded = w["excluded"].asBool().unwrapOr(true);
            loadedEntries.push_back(e);
        }

        std::string srcMacro = root.contains("sourceMacro") ? root["sourceMacro"].asString().unwrapOr(clean) : clean;
        finalizeLoadedShowcase(clean, srcMacro, std::move(loadedEvents), std::move(loadedEntries), true);
        return true;
    } catch (...) {
        return false;
    }
}

bool renamePlayback(const std::string& oldName, const std::string& newName) {
    try {
        std::string cleanNew = sanitizePlaybackFilename(newName);
        if (oldName.empty() || cleanNew.empty() || oldName == cleanNew) return false;

        auto nameTaken = [&](std::string const& cand) {
            for (auto const& ss : s_fc.sessionShowcases) {
                if (ss.name == cand) return true;
            }
            std::error_code ec;
            return std::filesystem::exists(getPlaybacksDir() / (cand + ".fwc.json"), ec);
        };
        if (nameTaken(cleanNew)) {
            showQuickToast(fmt::format("Showcase '{}' already exists", cleanNew), ToastIcon::Warning, 0.9f);
            return false;
        }

        for (auto& ss : s_fc.sessionShowcases) {
            if (ss.name == oldName) {
                ss.name = cleanNew;
                if (s_fc.activePlaybackName == oldName) {
                    s_fc.activePlaybackName = cleanNew;
                }
                showQuickToast(fmt::format("Renamed '{}' -> '{}'", oldName, cleanNew), ToastIcon::Success, 0.85f);
                return true;
            }
        }

        std::string cleanOld = sanitizePlaybackFilename(oldName);
        auto dir = getPlaybacksDir();
        auto src = dir / (cleanOld + ".fwc.json");
        auto dst = dir / (cleanNew + ".fwc.json");
        std::error_code ec;
        if (!std::filesystem::exists(src, ec)) return false;

        std::filesystem::rename(src, dst, ec);
        if (ec) return false;

        if (s_fc.activePlaybackName == cleanOld) {
            s_fc.activePlaybackName = cleanNew;
        }
        showQuickToast(fmt::format("Renamed '{}' -> '{}'", cleanOld, cleanNew), ToastIcon::Success, 0.85f);
        return true;
    } catch (...) {
        return false;
    }
}

bool deletePlayback(const std::string& name) {
    try {
        if (name.empty()) return false;

        for (auto it = s_fc.sessionShowcases.begin(); it != s_fc.sessionShowcases.end(); ++it) {
            if (it->name == name) {
                s_fc.sessionShowcases.erase(it);
                if (s_fc.activePlaybackName == name) {
                    stopPlaybackCounter();
                }
                showQuickToast(fmt::format("Deleted showcase '{}'", name), ToastIcon::Info, 0.75f);
                return true;
            }
        }

        std::string clean = sanitizePlaybackFilename(name);
        std::error_code ec;
        bool removed = std::filesystem::remove(getPlaybacksDir() / (clean + ".fwc.json"), ec);
        if (removed) {
            if (s_fc.activePlaybackName == clean) {
                stopPlaybackCounter();
            }
            showQuickToast(fmt::format("Deleted showcase '{}'", clean), ToastIcon::Info, 0.75f);
        }
        return removed;
    } catch (...) {
        return false;
    }
}

void stopPlaybackCounter() {
    s_fc.playbackActive = false;
    s_fc.activePlaybackName.clear();
    clearWorldMarkers();
    s_fc.pendingShowcaseReset = false;
    stopActiveBellSfx();
    if (Config::get().fast().replayState == 2) {
        Config::get().setInt("replay.state", 0);
        Config::get().markDirty();
    }
    refreshHudNumbersAndStyle();
}

std::string getActivePlaybackName() {
    return s_fc.activePlaybackName;
}

bool isPlaybackCounterActive() {
    return s_fc.playbackActive;
}

static void resetLiveRunState(size_t eventCount) {
    clearWorldMarkers();
    stopActiveBellSfx();
    s_fc.liveStats = FrameCounterStats{};
    s_fc.liveStats.totalShowcaseRaw = s_fc.cachedTotalRaw;
    s_fc.triggeredThisRun.assign(eventCount, false);
    std::memset(s_fc.hasPressedThisRun, 0, sizeof(s_fc.hasPressedThisRun));

    for (int i = 0; i < kBucketCount; ++i) {
        if (auto* glow = s_fc.hudRowGlows[i]) {
            glow->stopAllActions();
            glow->setVisible(false);
            glow->setOpacity(0);
        }
        if (auto* lbl = s_fc.hudCountLabels[i]) {
            lbl->stopAllActions();
            lbl->setScale(kHudBaseScale);
            lbl->setColor(kBuckets[i].color);
            lbl->setString("0");
        }
    }
    if (s_fc.hudMsLabel) s_fc.hudMsLabel->setString("0.00ms");
    if (s_fc.hudHzLabel) s_fc.hudHzLabel->setString("0Hz");
    if (s_fc.hudPctLabel) s_fc.hudPctLabel->setString("0.00%");
    if (s_fc.hudRawLabel) s_fc.hudRawLabel->setString("0.00");
}

static void rebuildLiveStatsFromTriggered() {
    bool incRel = Config::get().getBool("frame_counter.include_releases", true);
    recomputeRawTotalsForEntries(s_fc.entries, s_fc.cachedTotalRaw);

    FrameCounterStats rebuilt{};
    rebuilt.totalShowcaseRaw = s_fc.cachedTotalRaw;
    for (size_t i = 0; i < s_fc.entries.size(); ++i) {
        FrameWindowEntry const& entry = s_fc.entries[i];
        if (entry.eventIndex >= s_fc.triggeredThisRun.size() || !s_fc.triggeredThisRun[entry.eventIndex]) {
            continue;
        }
        if (!entry.down && !incRel) continue;
        float wf = (entry.windowFloat > 0.001f) ? entry.windowFloat : static_cast<float>(entry.window);
        if (entry.excluded || !std::isfinite(wf) || wf <= 0.0f || wf > static_cast<float>(kMaxTrackedWindow) + 0.001f) {
            continue;
        }
        int bIdx = bucketIndexForWindow(wf);
        if (bIdx < 0 || bIdx >= kBucketCount) continue;
        rebuilt.bucketCounts[bIdx]++;
        rebuilt.triggeredCount++;
        rebuilt.lastWindowFloat = wf;
        rebuilt.lastWindowMs = (wf / static_cast<float>(kSimTps)) * 1000.0f;
        rebuilt.lastWindowHz = std::max(1, static_cast<int>(std::lround(kSimTps / std::max(0.05, static_cast<double>(wf)))));
        float rawDelta = computeRawContribution(wf);
        rebuilt.rawPrecision += rawDelta;
        rebuilt.withNerves += rawDelta * computeNervesMultiplier(entry.percent);
    }
    rebuilt.precisionProgressPct = (s_fc.cachedTotalRaw > 1e-5f)
        ? std::clamp((rebuilt.rawPrecision / s_fc.cachedTotalRaw) * 100.0f, 0.0f, 100.0f)
        : 0.0f;
    s_fc.liveStats = rebuilt;
}

void onPlayLayerInit(void* playLayerPtr) {
    auto* pl = static_cast<PlayLayer*>(playLayerPtr);
    cancelAnalysis();
    s_fc.probeJobs.clear();
    s_fc.baselineTrail.clear();
    s_fc.parityTrail.clear();
    s_fc.parityCheckActive = false;
    s_fc.parityMismatchLogged = false;
    s_fc.parityDestroyLogs = 0;
    s_fc.trialSchedule.clear();
    clearHudNodes();
    s_fc.isPaused = false;
    s_fc.pendingShowcaseReset = false;
    resetLiveRunState(0);

    // Never auto-start a Showcase when entering/re-entering a level!
    stopPlaybackCounter();

    uint64_t lvlId = (pl && pl->m_level) ? static_cast<uint64_t>(pl->m_level->m_levelID.value()) : 0;
    if (s_fc.boundLevelId != lvlId) {
        invalidateCache();
        s_fc.boundLevelId = lvlId;
    }

    ensureHudBuilt(pl);
    loadSfxSoundsIfNeeded();
}

void onPlayLayerReset(void* playLayerPtr) {
    auto* pl = static_cast<PlayLayer*>(playLayerPtr);
    if (!pl) return;

    if (s_fc.analyzing && !s_fc.trialSteppingNow) {
        cancelAnalysis();
    }

    s_fc.isPaused = false;
    s_fc.pendingShowcaseReset = false;
    s_fc.parityMismatchLogged = false;
    s_fc.parityDestroyLogs = 0;
    if (s_fc.hasCachedData && !s_fc.entries.empty()) {
        recomputeRawTotalsForEntries(s_fc.entries, s_fc.cachedTotalRaw);
    }
    resetLiveRunState(getRuntimeState().replayEvents.size());

    ensureHudBuilt(pl);
    refreshHudNumbersAndStyle();
}

void onPlayLayerQuit(void* playLayerPtr) {
    (void)playLayerPtr;
    cancelAnalysis();
    stopPlaybackCounter();
    s_fc.isPaused = false;
    s_fc.pendingShowcaseReset = false;
    s_fc.probeJobs.clear();
    s_fc.baselineTrail.clear();
    s_fc.parityTrail.clear();
    s_fc.parityCheckActive = false;
    s_fc.parityMismatchLogged = false;
    s_fc.parityDestroyLogs = 0;
    s_fc.trialSchedule.clear();
    s_fc.boundPlayLayer = nullptr;
    resetLiveRunState(0);
    clearHudNodes();
    s_fc.softGlowTex = nullptr;
}

void setPaused(bool paused) {
    s_fc.isPaused = paused;
    if (paused) {
        syncAnalysisMuteState(false);
        stopActiveBellSfx();
    }
    refreshHudNumbersAndStyle();
}

void onPlaybackInput(size_t eventIndex, bool isPlayer1) {
    if (!s_fc.hasCachedData || !s_fc.playbackActive) return;

    auto const& cfg = Config::get();
    auto const& evs = getRuntimeState().replayEvents;
    if (eventIndex < evs.size() && evs[eventIndex].frame <= 0) {
        // Still record press state for frame 0 so any paired release is not falsely dropped
        if (evs[eventIndex].down) {
            int pIdx = evs[eventIndex].player2 ? 1 : 0;
            int btn = std::clamp(evs[eventIndex].button, 1, 3);
            s_fc.hasPressedThisRun[pIdx][btn] = true;
        }
        return;
    }

    auto it = s_fc.eventToEntryIdx.find(eventIndex);
    if (it == s_fc.eventToEntryIdx.end()) return;
    FrameWindowEntry const& entry = s_fc.entries[it->second];

    int pIdx = entry.player2 ? 1 : 0;
    int btn = (eventIndex < evs.size()) ? std::clamp(evs[eventIndex].button, 1, 3) : 1;
    if (entry.down) {
        s_fc.hasPressedThisRun[pIdx][btn] = true;
    } else if (!s_fc.hasPressedThisRun[pIdx][btn]) {
        // Guard against phantom orphaned release right at spawn
        return;
    } else {
        s_fc.hasPressedThisRun[pIdx][btn] = false;
    }

    if (eventIndex >= s_fc.triggeredThisRun.size()) {
        s_fc.triggeredThisRun.resize(eventIndex + 1, false);
    }
    if (s_fc.triggeredThisRun[eventIndex]) return;
    s_fc.triggeredThisRun[eventIndex] = true;

    if (!entry.down && !cfg.getBool("frame_counter.include_releases", true)) {
        return;
    }
    float wf = (entry.windowFloat > 0.001f) ? entry.windowFloat : static_cast<float>(entry.window);
    if (entry.excluded || !std::isfinite(wf) || wf <= 0.0f || wf > static_cast<float>(kMaxTrackedWindow) + 0.001f) {
        return;
    }

    int bIdx = bucketIndexForWindow(wf);
    if (bIdx < 0 || bIdx >= kBucketCount) return;

    s_fc.liveStats.bucketCounts[bIdx]++;
    s_fc.liveStats.triggeredCount++;
    s_fc.liveStats.lastWindowFloat = wf;
    s_fc.liveStats.lastWindowMs = (wf / static_cast<float>(kSimTps)) * 1000.0f;
    s_fc.liveStats.lastWindowHz = std::max(1, static_cast<int>(std::lround(kSimTps / std::max(0.05, static_cast<double>(wf)))));

    float rawDelta = computeRawContribution(wf);
    s_fc.liveStats.rawPrecision += rawDelta;
    s_fc.liveStats.withNerves += rawDelta * computeNervesMultiplier(entry.percent);
    s_fc.liveStats.totalShowcaseRaw = s_fc.cachedTotalRaw;
    s_fc.liveStats.precisionProgressPct = (s_fc.cachedTotalRaw > 1e-5f)
        ? std::clamp((s_fc.liveStats.rawPrecision / s_fc.cachedTotalRaw) * 100.0f, 0.0f, 100.0f)
        : 0.0f;

    refreshHudNumbersAndStyle();
    triggerHudPopAnimation(bIdx);

    if (auto* pl = PlayLayer::get()) {
        PlayerObject* target = (isPlayer1 || !pl->m_player2) ? pl->m_player1 : pl->m_player2;
        spawnWorldClickMarker(pl, target, wf, bIdx);
    }

    playBucketSound(bIdx);
}

void updateVisuals(void* playLayerPtr, float dt) {
    (void)dt;
    auto* pl = static_cast<PlayLayer*>(playLayerPtr);
    if (!pl) return;

    if (s_fc.isPaused && !pl->m_isPaused && !isPauseLayerOpen()) {
        s_fc.isPaused = false;
    }

    if (s_fc.pendingShowcaseReset && !s_fc.analyzing && s_fc.playbackActive &&
        !pl->m_isPaused && !isPauseLayerOpen()) {
        s_fc.pendingShowcaseReset = false;
        pl->removeAllCheckpoints();
        pl->m_isPracticeMode = false;
        pl->resetLevel();
        return;
    }

    stepAnalysis();
    ensureHudBuilt(pl);
    refreshHudNumbersAndStyle();

    // Persistent world-space rings: cull ONLY once scrolled completely off-screen to the left
    if (!s_fc.worldMarkers.empty()) {
        bool goingLeft = (pl->m_player1 && pl->m_player1->m_isGoingLeft);
        float camAngle = -pl->m_gameState.m_cameraAngle;
        auto& markers = s_fc.worldMarkers;
        for (size_t i = 0; i < markers.size();) {
            auto* m = markers[i].data();
            if (!m || !m->getParent()) {
                markers.erase(markers.begin() + static_cast<ptrdiff_t>(i));
                continue;
            }
            m->setRotation(camAngle);
            if (!goingLeft) {
                auto wp = m->convertToWorldSpace({0.f, 0.f});
                if (wp.x < -140.0f) {
                    m->removeFromParent();
                    markers.erase(markers.begin() + static_cast<ptrdiff_t>(i));
                    continue;
                }
            }
            ++i;
        }
    }
}

void onSettingsChanged() {
    if (s_fc.hasCachedData && !s_fc.entries.empty()) {
        rebuildLiveStatsFromTriggered();
    }
    refreshHudNumbersAndStyle();
}

void reloadSfx() {
    unloadSfxSounds();
    loadSfxSoundsIfNeeded();
}

void openSfxFolder() {
    auto dir = std::filesystem::path(Mod::get()->getSaveDir().native()) / "sfx";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
#ifdef GEODE_IS_MOBILE
    showQuickToast("Custom SFX path: save/sfx/*.wav", ToastIcon::Info, 1.2f);
#else
    geode::utils::file::openFolder(dir.string());
#endif
}

void previewBucketSfx(int bucketIdx) {
    playBucketSound(std::clamp(bucketIdx, 0, kBucketCount - 1), true);
}

bool isAnalyzing() {
    return s_fc.analyzing;
}

bool isAnalysisActivelyStepping() {
    auto* pl = PlayLayer::get();
    return s_fc.analyzing && pl && !pl->m_isPaused && !isPauseLayerOpen();
}

bool isTrialStepping() {
    return s_fc.trialSteppingNow;
}

bool shouldAllowAnalysisButton() {
    return s_fc.allowAnalysisButton;
}

void onAnalysisPreCommands(void* bglPtr, bool isHalfTick, bool isLastTick) {
    if (!s_fc.trialSteppingNow || !bglPtr) return;

    auto* bgl = static_cast<GJBaseGameLayer*>(bglPtr);
    bool isFirstHalfOnly = (isHalfTick && !isLastTick);
    bool isSecondHalf = (isHalfTick && isLastTick);

    if (!isSecondHalf) {
        clearAnalysisCbfInputs();
    }

    if (s_fc.trialDead || s_fc.trialSpDrifted || s_fc.trialReachedEnd || s_fc.trialFinished) {
        return;
    }

    int nextTick = s_fc.trialFrame + 1;
    bool extCbfOn = s_fc.analysisUseExternalCbf;
    bool twoPlayer = (bgl->m_levelSettings && bgl->m_levelSettings->m_twoPlayerMode && bgl->m_gameState.m_isDualMode);
    bool pressedThisTick[2][4]{};

    while (s_fc.trialEventCursor < s_fc.trialSchedule.size() &&
           s_fc.trialSchedule[s_fc.trialEventCursor].frame <= nextTick) {
        auto const& ev = s_fc.trialSchedule[s_fc.trialEventCursor];
        if (isFirstHalfOnly && ev.frame == nextTick && ev.subAlpha >= 0.25f) {
            break;
        }

        bool p2 = twoPlayer && ev.player2;
        int pIdx = p2 ? 1 : 0;
        int btn = std::clamp(ev.button, 1, 3);
        bool isCbf = (!isHalfTick && extCbfOn && ev.frame == nextTick && ev.subAlpha > 0.005f);

        if (isCbf) {
            if (s_fc.trialMode == TrialMode::Probe) {
                if (ev.origIdx == s_fc.trialTargetOrigIdx) {
                    s_fc.trialTargetExecuted = true;
                }
                if (s_fc.trialNextOppOrigIdx >= 0 &&
                    static_cast<int>(ev.origIdx) == s_fc.trialNextOppOrigIdx) {
                    s_fc.trialNextOppExecuted = true;
                }
            }
            pushAnalysisCbfInput(static_cast<double>(ev.subAlpha), ev.down, ev.button, !p2);
        } else if (!isSecondHalf || ev.frame <= nextTick) {
            // Never press and immediately release in the same processCommands step before PlayerObject::update()
            if (ev.frame == nextTick && !ev.down && pressedThisTick[pIdx][btn]) {
                break;
            }
            if (ev.down) {
                pressedThisTick[pIdx][btn] = true;
            }
            if (s_fc.trialMode == TrialMode::Probe) {
                if (ev.origIdx == s_fc.trialTargetOrigIdx) {
                    s_fc.trialTargetExecuted = true;
                }
                if (s_fc.trialNextOppOrigIdx >= 0 &&
                    static_cast<int>(ev.origIdx) == s_fc.trialNextOppOrigIdx) {
                    s_fc.trialNextOppExecuted = true;
                }
            }
            s_fc.allowAnalysisButton = true;
            bgl->GJBaseGameLayer::handleButton(ev.down, ev.button, !p2);
            s_fc.allowAnalysisButton = false;
        }
        s_fc.trialEventCursor++;
    }
}

void onAnalysisPostCommands(void* bglPtr, bool isHalfTick, bool isLastTick) {
    if (!s_fc.trialSteppingNow || !bglPtr) return;
    if (isHalfTick && !isLastTick) return;

    auto* pl = PlayLayer::get();
    if (!pl || static_cast<GJBaseGameLayer*>(pl) != bglPtr || !pl->m_player1) return;

    s_fc.trialFrame++;
    int t = s_fc.trialFrame;

    if (s_fc.trialMode == TrialMode::Baseline) {
        recordBaselineSnapshot(pl, t);
        return;
    }

    if (s_fc.trialMode == TrialMode::Probe && !s_fc.trialFinished) {
        if (s_fc.trialDead || pl->m_player1->m_isDead ||
            (pl->m_gameState.m_isDualMode && pl->m_player2 && pl->m_player2->m_isDead)) {
            if (s_fc.trialDeathTick < 0) s_fc.trialDeathTick = t;
            s_fc.trialResult = false;
            s_fc.trialFinished = true;
            return;
        }
        if (s_fc.trialReachedEnd) {
            s_fc.trialResult = true;
            s_fc.trialFinished = true;
            return;
        }

        // Strict tick-by-tick savepoint fidelity check during VerifyZero lead-in
        if (s_fc.trialVerifySpEndFrame > 0 && t <= s_fc.trialVerifySpEndFrame &&
            t >= 0 && static_cast<size_t>(t) < s_fc.baselineTrail.size()) {
            auto const& bp = s_fc.baselineTrail[static_cast<size_t>(t)];
            if (bp.valid) {
                uint32_t curMask = encodeCombinedModeMask(pl);
                bool p1GroundBad = !pl->m_player1->m_isDart && (pl->m_player1->m_isOnGround != bp.p1OnGround);
                double p1Dvy = pl->m_player1->m_isDart ? 0.0 : std::abs(pl->m_player1->m_yVelocity - bp.p1YVel);
                bool drifted = (curMask != bp.combinedModeMask ||
                                p1GroundBad ||
                                std::abs(pl->m_player1->m_position.x - bp.p1X) > 1.5f ||
                                std::abs(pl->m_player1->m_position.y - bp.p1Y) > 1.5f ||
                                p1Dvy > 0.35);
                if (!drifted && pl->m_gameState.m_isDualMode && pl->m_player2) {
                    bool p2GroundBad = !pl->m_player2->m_isDart && (pl->m_player2->m_isOnGround != bp.p2OnGround);
                    double p2Dvy = pl->m_player2->m_isDart ? 0.0 : std::abs(pl->m_player2->m_yVelocity - bp.p2YVel);
                    drifted = (p2GroundBad ||
                               std::abs(pl->m_player2->m_position.x - bp.p2X) > 1.5f ||
                               std::abs(pl->m_player2->m_position.y - bp.p2Y) > 1.5f ||
                               p2Dvy > 0.35);
                }
                if (drifted) {
                    s_fc.trialSpDrifted = true;
                    s_fc.trialResult = false;
                    s_fc.trialFinished = true;
                    return;
                }
            }
        }

        // On-the-fly refill savepoint during distant VerifyZero fallback so Wave clicks stay fast
        if (s_fc.probeRunner.phase == ProbePhase::VerifyZero &&
            s_fc.trialRefillSpFrame > 0 &&
            t >= s_fc.trialRefillSpFrame &&
            !s_fc.savepointsDisabled) {
            captureAnalysisSavepoint(pl, t, true);
            s_fc.trialRefillSpFrame = -1;
        }

        // Strict 4-consecutive-tick convergence early-stop (disabled during VerifyZero so full horizon is verified)
        if (s_fc.probeRunner.phase != ProbePhase::VerifyZero &&
            t >= s_fc.trialSettleCheckStart &&
            s_fc.trialTargetExecuted &&
            s_fc.trialNextOppExecuted &&
            t >= 0 &&
            t <= s_fc.baselineMaxValidTick &&
            static_cast<size_t>(t) < s_fc.baselineTrail.size()) {
            auto const& bp = s_fc.baselineTrail[static_cast<size_t>(t)];
            if (bp.valid) {
                uint8_t curHeldMask = captureHeldButtonsMask(pl);
                uint32_t curMask = encodeCombinedModeMask(pl);
                bool p1Match = (curHeldMask == bp.heldMask &&
                                curMask == bp.combinedModeMask &&
                                (pl->m_player1->m_isDart || pl->m_player1->m_isOnGround == bp.p1OnGround) &&
                                std::abs(pl->m_player1->m_position.x - bp.p1X) < 0.02f &&
                                std::abs(pl->m_player1->m_position.y - bp.p1Y) < 0.02f &&
                                std::abs(pl->m_player1->m_yVelocity - bp.p1YVel) < 0.005);
                bool p2Match = true;
                if (pl->m_gameState.m_isDualMode && pl->m_player2) {
                    p2Match = ((pl->m_player2->m_isDart || pl->m_player2->m_isOnGround == bp.p2OnGround) &&
                               std::abs(pl->m_player2->m_position.x - bp.p2X) < 0.02f &&
                               std::abs(pl->m_player2->m_position.y - bp.p2Y) < 0.02f &&
                               std::abs(pl->m_player2->m_yVelocity - bp.p2YVel) < 0.005);
                }
                if (p1Match && p2Match) {
                    if (++s_fc.trialConvergeStreak >= kConvergenceTicksRequired) {
                        s_fc.trialResult = true;
                        s_fc.trialFinished = true;
                        return;
                    }
                } else {
                    s_fc.trialConvergeStreak = 0;
                }
            } else {
                s_fc.trialConvergeStreak = 0;
            }
        }

        if (t >= s_fc.trialHorizonFrame) {
            s_fc.trialResult = evaluateHorizonOutcome(pl, s_fc.trialHorizonFrame);
            s_fc.trialFinished = true;
        }
    }
}

bool onAnalysisPlayerDestroyed(void* playerPtr, bool baselineBypassAllowed, void* objectPtr) {
    if (!s_fc.trialSteppingNow) return false;
    auto* pl = PlayLayer::get();
    auto* p = static_cast<PlayerObject*>(playerPtr);
    if (!pl || (p && p != pl->m_player1 && p != pl->m_player2)) return false;

    if (s_fc.trialMode == TrialMode::Baseline) {
        bool canSoftPass = baselineBypassAllowed ||
            (s_fc.trialFrame < s_fc.baselineLastInputFrame &&
             s_fc.baselineConsecDeathTicks < 45 &&
             s_fc.baselineDeathEpisodes < 24);
        if (canSoftPass) {
            if (p) p->m_isDead = false;
            if (!s_fc.baselineWouldDieThisTick && s_fc.baselineConsecDeathTicks == 0) {
                auto* obj = static_cast<GameObject*>(objectPtr);
                log::warn(
                    "[FrameCounter] Baseline hazard hit @ tick~{}: objID={} objPos=({:.1f},{:.1f}) pPos=({:.1f},{:.1f})",
                    s_fc.trialFrame,
                    obj ? obj->m_objectID : -1,
                    obj ? obj->getPositionX() : 0.0f,
                    obj ? obj->getPositionY() : 0.0f,
                    pl->m_player1 ? pl->m_player1->m_position.x : 0.0f,
                    pl->m_player1 ? pl->m_player1->m_position.y : 0.0f
                );
            }
            s_fc.baselineWouldDieThisTick = true;
            return true;
        }
    }

    if (p) p->m_isDead = true;
    if (s_fc.trialDeathTick < 0) s_fc.trialDeathTick = s_fc.trialFrame + 1;
    s_fc.trialDead = true;
    if (s_fc.trialMode == TrialMode::Probe) {
        s_fc.trialResult = false;
        s_fc.trialFinished = true;
    }
    return false;
}

void onAnalysisReachedEnd() {
    if (!s_fc.trialSteppingNow) return;
    s_fc.trialReachedEnd = true;
    if (s_fc.trialMode == TrialMode::Probe) {
        s_fc.trialResult = true;
        s_fc.trialFinished = true;
    }
}

void onPlaybackParityTick(void* bglPtr, int tick) {
    if (!s_fc.parityCheckActive || s_fc.trialSteppingNow || tick <= 0) return;
    auto* pl = PlayLayer::get();
    if (!pl || static_cast<GJBaseGameLayer*>(pl) != bglPtr || !pl->m_player1) return;

    size_t idx = static_cast<size_t>(tick);
    if (idx < s_fc.parityTrail.size() && s_fc.parityTrail[idx].valid) {
        auto const& bp = s_fc.parityTrail[idx];
        uint32_t curMode = encodeCombinedModeMask(pl);
        uint8_t curHeld = captureHeldButtonsMask(pl);
        float dx = std::abs(pl->m_player1->m_position.x - bp.p1X);
        float dy = std::abs(pl->m_player1->m_position.y - bp.p1Y);

        if (!s_fc.parityMismatchLogged &&
            (dx > 0.25f || dy > 0.25f || curMode != bp.combinedModeMask || curHeld != bp.heldMask)) {
            s_fc.parityMismatchLogged = true;
            log::warn(
                "[Parity] FIRST MISMATCH @ tick={}: LIVE pos=({:.2f},{:.2f}) yVel={:.4f} mode=0x{:x} held=0x{:x} tw={:.3f} vs BASE pos=({:.2f},{:.2f}) yVel={:.4f} mode=0x{:x} held=0x{:x} tw={:.3f}",
                tick,
                pl->m_player1->m_position.x,
                pl->m_player1->m_position.y,
                pl->m_player1->m_yVelocity,
                curMode,
                curHeld,
                pl->m_gameState.m_timeWarp,
                bp.p1X,
                bp.p1Y,
                bp.p1YVel,
                bp.combinedModeMask,
                bp.heldMask,
                bp.timeWarp
            );
        }

        if (tick == 4083 || tick == 4426 || tick == 4885 || tick == 4922 || tick == 4947 || tick == 5000) {
            log::info(
                "[Parity] MILESTONE @ tick={}: LIVE pos=({:.2f},{:.2f}) yVel={:.3f} mode=0x{:x} held=0x{:x} | BASE pos=({:.2f},{:.2f}) yVel={:.3f} mode=0x{:x} held=0x{:x}",
                tick,
                pl->m_player1->m_position.x,
                pl->m_player1->m_position.y,
                pl->m_player1->m_yVelocity,
                curMode,
                curHeld,
                bp.p1X,
                bp.p1Y,
                bp.p1YVel,
                bp.combinedModeMask,
                bp.heldMask
            );
        }
    } else if (tick == 4922 || tick == 4947 || tick == 5000) {
        log::info(
            "[Parity] LIVE ONLY @ tick={}: pos=({:.2f},{:.2f}) yVel={:.3f} mode=0x{:x} held=0x{:x} (beyond Baseline valid range)",
            tick,
            pl->m_player1->m_position.x,
            pl->m_player1->m_position.y,
            pl->m_player1->m_yVelocity,
            encodeCombinedModeMask(pl),
            captureHeldButtonsMask(pl)
        );
    }
}

void onPlaybackDestroyPlayer(void* playerPtr, void* objectPtr, int tick) {
    if (!s_fc.parityCheckActive || s_fc.trialSteppingNow) return;
    if (s_fc.parityDestroyLogs >= 5) return;
    auto* pl = PlayLayer::get();
    auto* p = static_cast<PlayerObject*>(playerPtr);
    if (!pl || (p && p != pl->m_player1 && p != pl->m_player2)) return;
    s_fc.parityDestroyLogs++;
    auto* obj = static_cast<GameObject*>(objectPtr);
    auto& cfg = Config::get();
    log::warn(
        "[Parity] Showcase destroyPlayer @ tick={}: objID={} objPos=({:.1f},{:.1f}) pPos=({:.1f},{:.1f}) noclip={} noCol={}",
        tick,
        obj ? obj->m_objectID : -1,
        obj ? obj->getPositionX() : 0.0f,
        obj ? obj->getPositionY() : 0.0f,
        pl->m_player1 ? pl->m_player1->m_position.x : 0.0f,
        pl->m_player1 ? pl->m_player1->m_position.y : 0.0f,
        cfg.fast().noclip ? 1 : 0,
        cfg.getBool("level.no_collision", false) ? 1 : 0
    );
}

FrameCounterStatus getStatus() {
    FrameCounterStatus st;
    st.analyzing = s_fc.analyzing;
    st.ready = s_fc.hasCachedData;
    st.playbackActive = s_fc.playbackActive;
    st.progressStep = s_fc.progressStep;
    st.totalEvents = getRuntimeState().replayEvents.size();
    st.activePlaybackName = s_fc.activePlaybackName;
    st.sourceMacroName = s_fc.sourceMacroName;

    if (s_fc.analyzing) {
        auto* pl = PlayLayer::get();
        bool pausedNow = !pl || pl->m_isPaused || isPauseLayerOpen();
        if (pausedNow) {
            if (s_fc.progressStep == 1 && !s_fc.baselineStarted) {
                st.currentIndex = 0;
                st.statusText = "Armed - exit pause menu to analyze";
            } else if (s_fc.progressStep == 1) {
                st.currentIndex = s_fc.trialEventCursor;
                st.statusText = fmt::format("Paused baseline ({}/{}) - resume to continue", s_fc.trialFrame, std::max(1, s_fc.baselineMaxTick));
            } else {
                st.currentIndex = s_fc.activeJobIdx;
                st.statusText = fmt::format("Paused ({}/{}) - resume to continue", s_fc.activeJobIdx, s_fc.probeJobs.size());
            }
        } else if (s_fc.progressStep == 1) {
            st.currentIndex = s_fc.trialEventCursor;
            st.statusText = fmt::format("Analyzing baseline ({}/{})", s_fc.trialFrame, std::max(1, s_fc.baselineMaxTick));
        } else {
            st.currentIndex = s_fc.activeJobIdx;
            st.statusText = fmt::format("Analyzing frames ({}/{})", s_fc.activeJobIdx, s_fc.probeJobs.size());
        }
    } else if (s_fc.playbackActive && s_fc.hasCachedData) {
        auto stats = getCachedMacroStats();
        st.currentIndex = st.totalEvents;
        bool unsaved = false;
        for (auto const& ss : s_fc.sessionShowcases) {
            if (ss.name == s_fc.activePlaybackName) {
                unsaved = true;
                break;
            }
        }
        st.statusText = fmt::format("Showcase '{}' {}: {} timings ({} 0-1f)",
            s_fc.activePlaybackName.empty() ? "Ready" : s_fc.activePlaybackName,
            unsaved ? "[Unsaved]" : "[Saved]",
            stats.analyzedCount,
            stats.bucketCounts[static_cast<int>(FrameWindowBucket::B_0_1)]
        );
    } else if (s_fc.hasCachedData) {
        auto stats = getCachedMacroStats();
        st.currentIndex = st.totalEvents;
        st.statusText = fmt::format("Analyzed: {} timings ({} 0-1f)",
            stats.analyzedCount,
            stats.bucketCounts[static_cast<int>(FrameWindowBucket::B_0_1)]
        );
    } else {
        st.statusText = "Select a macro to create Showcase";
    }
    return st;
}

FrameCounterStats getCachedMacroStats() {
    FrameCounterStats st;
    if (!s_fc.hasCachedData) return st;

    bool includeReleases = Config::get().getBool("frame_counter.include_releases", true);
    for (auto const& e : s_fc.entries) {
        if (!e.down && !includeReleases) continue;
        float wf = (e.windowFloat > 0.001f) ? e.windowFloat : static_cast<float>(e.window);
        if (e.excluded || !std::isfinite(wf) || wf <= 0.0f || wf > static_cast<float>(kMaxTrackedWindow) + 0.001f) {
            st.excludedCount++;
            continue;
        }
        int bIdx = bucketIndexForWindow(wf);
        if (bIdx < 0 || bIdx >= kBucketCount) {
            st.excludedCount++;
            continue;
        }
        st.bucketCounts[bIdx]++;
        st.analyzedCount++;
        float r = computeRawContribution(wf);
        st.rawPrecision += r;
        st.withNerves += r * computeNervesMultiplier(e.percent);
    }
    st.totalShowcaseRaw = st.rawPrecision;
    st.precisionProgressPct = (st.rawPrecision > 0.0f) ? 100.0f : 0.0f;
    return st;
}

FrameCounterStats getLiveRunStats() {
    return s_fc.liveStats;
}

} // namespace axis::hacks::frame_counter
