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

// CRITICAL: Geometry Dash PlayerObject::update(dt) and checkCollisions(p, dt) take dt in 60Hz units!
// At 240 TPS, 1 physics tick = 60.0 / 240.0 = 0.25f (NOT 1/240!).
constexpr float kSimDt = 0.25f;
constexpr double kSimTps = 240.0;
constexpr int kMaxProbeShift = 12;          // [-12 .. +12] ticks at 240 TPS
constexpr int kMaxHorizonTicks = 180;       // Up to 0.75 s lookahead at 240 TPS (with fast convergence exit)
constexpr int kSubframeBinarySteps = 4;     // 1/16th frame = 0.0625f (~0.26 ms) continuous resolution
constexpr double kStepBudgetMs = 7.0;       // Frame time budget while analyzing
constexpr double kAntiClipWindowSec = 0.100; // 100 ms sliding window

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

// Full copyable player physics snapshot (mirrors GD 2.2091 PlayerCheckpoint + live orb/slope/timer state)
struct PlayerSnap {
    cocos2d::CCPoint nodePos{0.f, 0.f};
    cocos2d::CCPoint lastPos{0.f, 0.f};
    float rotation = 0.f;
    float rotX = 0.f;
    float rotY = 0.f;
    float scaleX = 1.f;
    float scaleY = 1.f;

    cocos2d::CCPoint m_position{0.f, 0.f};
    double m_yVelocity = 0.0;
    double m_fallSpeed = 0.0;
    double m_yVelocityBeforeSlope = 0.0;
    double m_yStart = 0.0;
    double m_gravity = 0.0;
    float m_gravityMod = 1.0f;
    float m_playerSpeed = 0.9f;
    double m_speedMultiplier = 1.0;
    float m_vehicleSize = 1.0f;
    double m_accelerationOrSpeed = 0.0;
    double m_snapDistance = 0.0;
    GameObject* m_objectSnappedTo = nullptr;

    bool m_isShip = false;
    bool m_isBird = false;
    bool m_isBall = false;
    bool m_isDart = false;
    bool m_isRobot = false;
    bool m_isSpider = false;
    bool m_isSwing = false;
    bool m_isUpsideDown = false;
    bool m_isSecondPlayer = false;

    bool m_isOnGround = false;
    bool m_touchingGround = false;
    bool m_landedSinceFlip = false;
    bool m_isOnGround4 = false;
    int m_stateOnGround = 0;
    GameObject* m_lastGroundObject = nullptr;
    GameObject* m_maybeLastGroundObject = nullptr;
    GameObject* m_preLastGroundObject = nullptr;
    int m_groundObjectMaterial = 0;
    double m_groundYVelocity = 0.0;
    double m_yVelocityRelated = 0.0;
    float m_diagonalYStep = 0.0f;

    bool m_isOnSlope = false;
    bool m_wasOnSlope = false;
    bool m_isCollidingWithSlope = false;
    bool m_slopeResnapped = false;
    GameObject* m_currentSlope = nullptr;
    GameObject* m_currentSlope2 = nullptr;
    GameObject* m_currentPotentialSlope = nullptr;
    int m_collidingWithSlopeId = 0;
    float m_slopeAngle = 0.0f;
    float m_slopeAngleRadians = 0.0f;
    float m_slopeVelocity = 0.0f;
    double m_currentSlopeYVelocity = 0.0;
    double m_slopeRotation = 0.0;
    double m_slopeCenterOffset = 0.0;
    double m_slopeStartTime = 0.0;
    bool m_slopeIsDownhill = false;
    double m_lastSlopeSnapY = 0.0;
    double m_lastSlopeSnapOffset = 0.0;
    bool m_lastSlopeSnapAtFarEdge = false;
    bool m_lastSlopeSnapAtNearEdge = false;

    bool m_isDashing = false;
    int m_dashFireFrame = 0;
    float m_dashX = 0.0f;
    float m_dashY = 0.0f;
    float m_dashAngle = 0.0f;
    double m_dashStartTime = 0.0;
    DashRingObject* m_dashRing = nullptr;

    std::vector<RingObject*> touchingRings;
    std::unordered_set<int> touchedRings;
    std::unordered_set<int> usedRings;
    bool m_touchedRing = false;
    bool m_touchedCustomRing = false;
    bool m_touchedGravityPortal = false;
    bool m_touchedPad = false;
    GameObject* m_lastActivatedPortal = nullptr;

    bool m_isGoingLeft = false;
    bool m_isSideways = false;
    bool m_isPlatformer = false;
    double m_platformerXVelocity = 0.0;
    bool m_holdingLeft = false;
    bool m_holdingRight = false;
    bool m_leftPressedFirst = false;
    int m_reverseCooldown = 0;
    double m_maybeReverseSpeed = 0.0;
    double m_reverseSyncStep = 0.0;
    bool m_reverseSync = false;
    bool m_wasTeleported = false;
    bool m_fixGravityBug = false;

    std::vector<std::pair<int, bool>> holdingButtons;
    bool m_jumpBuffered = false;
    bool m_wasJumpBuffered = false;
    unsigned char m_stateJumpBuffered = 0;
    bool m_wasRobotJump = false;
    bool m_stateNoAutoJump = false;
    bool m_stateRingJump = false;
    bool m_statePreJump = false;
    bool m_ringJumpedSincePress = false;
    bool m_usedRingThisStep = false;
    bool m_isRising = false;
    bool m_hasStartedFalling = false;
    bool m_decreaseBoostSlide = false;

    double m_totalTime = 0.0;
    double m_lastJumpTime = 0.0;
    double m_lastFlipTime = 0.0;
    double m_lastSpiderFlipTime = 0.0;
    double m_lastLandTime = 0.0;
    double m_lastGroundXDeltaTime = 0.0;
    double m_slopeJumpResetTime = 0.0;
    double m_gameModeChangedTime = 0.0;

    float m_rotationSpeed = 0.0f;
    float m_rotateSpeed = 0.0f;
    bool m_isRotating = false;
    bool m_ballSpinning = false;

    double m_collidedTopMinY = 0.0;
    double m_collidedBottomMaxY = 0.0;
    double m_collidedLeftMaxX = 0.0;
    double m_collidedRightMinX = 0.0;
    int m_prevCollisionBottom = -1;
    int m_prevCollisionTop = -1;
};

struct SimGameStateBackup {
    float middleGroundOffsetY = 0.0f;
    float middleGroundOffsetYTarget = 0.0f;
    float middleGroundOffsetYDuration = 0.0f;
    float portalY = 0.0f;
    bool portalYDuringZoom = false;
    bool gravityRelated = false;
    float flyCameraY = 0.0f;
    float flyCameraTargetY = 0.0f;
    bool flyGroundActive = false;
    bool isFreeMode = false;
    bool isDualMode = false;
    float levelFlipping = 0.0f;
    float cameraZoom = 1.0f;
    float targetCameraZoom = 1.0f;
    cocos2d::CCPoint cameraOffset{0.f, 0.f};
    cocos2d::CCPoint cameraOffsetTarget{0.f, 0.f};
    cocos2d::CCPoint cameraPosition{0.f, 0.f};
    cocos2d::CCPoint cameraStepDiff{0.f, 0.f};
    float cameraAngle = 0.0f;
    float targetCameraAngle = 0.0f;
    GameObject* lastPortal1 = nullptr;
    GameObject* lastPortal2 = nullptr;

    static SimGameStateBackup capture(GJGameState const& st) {
        SimGameStateBackup b;
        b.middleGroundOffsetY = st.m_middleGroundOffsetY;
        b.middleGroundOffsetYTarget = st.m_middleGroundOffsetYTarget;
        b.middleGroundOffsetYDuration = st.m_middleGroundOffsetYDuration;
        b.portalY = st.m_portalY;
        b.portalYDuringZoom = st.m_portalYDuringZoom;
        b.gravityRelated = st.m_gravityRelated;
        b.flyCameraY = st.m_flyCameraY;
        b.flyCameraTargetY = st.m_flyCameraTargetY;
        b.flyGroundActive = st.m_flyGroundActive;
        b.isFreeMode = st.m_isFreeMode;
        b.isDualMode = st.m_isDualMode;
        b.levelFlipping = st.m_levelFlipProgress;
        b.cameraZoom = st.m_cameraZoom;
        b.targetCameraZoom = st.m_targetCameraZoom;
        b.cameraOffset = st.m_cameraOffset;
        b.cameraOffsetTarget = st.m_cameraOffsetTarget;
        b.cameraPosition = st.m_cameraPosition;
        b.cameraStepDiff = st.m_cameraStepDiff;
        b.cameraAngle = st.m_cameraAngle;
        b.targetCameraAngle = st.m_targetCameraAngle;
        b.lastPortal1 = st.m_lastActivatedPortal1;
        b.lastPortal2 = st.m_lastActivatedPortal2;
        return b;
    }

    void restore(GJGameState& st) const {
        st.m_middleGroundOffsetY = middleGroundOffsetY;
        st.m_middleGroundOffsetYTarget = middleGroundOffsetYTarget;
        st.m_middleGroundOffsetYDuration = middleGroundOffsetYDuration;
        st.m_portalY = portalY;
        st.m_portalYDuringZoom = portalYDuringZoom;
        st.m_gravityRelated = gravityRelated;
        st.m_flyCameraY = flyCameraY;
        st.m_flyCameraTargetY = flyCameraTargetY;
        st.m_flyGroundActive = flyGroundActive;
        st.m_isFreeMode = isFreeMode;
        st.m_isDualMode = isDualMode;
        st.m_levelFlipProgress = levelFlipping;
        st.m_cameraZoom = cameraZoom;
        st.m_targetCameraZoom = targetCameraZoom;
        st.m_cameraOffset = cameraOffset;
        st.m_cameraOffsetTarget = cameraOffsetTarget;
        st.m_cameraPosition = cameraPosition;
        st.m_cameraStepDiff = cameraStepDiff;
        st.m_cameraAngle = cameraAngle;
        st.m_targetCameraAngle = targetCameraAngle;
        st.m_lastActivatedPortal1 = lastPortal1;
        st.m_lastActivatedPortal2 = lastPortal2;
    }
};

struct WorldSimSnap {
    int frame = 0;
    bool isDual = false;
    SimGameStateBackup gameState;
    PlayerSnap p1;
    PlayerSnap p2;
    std::vector<GameObject*> touchedObjects;
    std::vector<GameObject*> activatedOrbs;
};

struct BaselinePoint {
    float x = 0.0f;
    float y = 0.0f;
    float yVel = 0.0f;
    uint32_t modeMask = 0;
    bool onGround = false;
    bool holdingJump = false;
    bool valid = false;
};

struct ProbeJob {
    size_t eventIndex = 0;
    int eventFrame = 0;
    double eventStepOffset = 0.0;
    bool down = true;
    bool player2 = false;
    int button = 1;
    int anchorFrame = 0;
    int horizonFrame = 0;
    int minDeltaAllowed = -kMaxProbeShift;
    int maxDeltaAllowed = kMaxProbeShift;
    int pairedReleaseIdx = -1;
    int pairedReleaseOrigFrame = -1;
    float percentAtEvent = 0.0f;
    bool forceExcluded = false;
    bool capturedAnchor = false;
    bool capturedEvent = false;
    WorldSimSnap anchorSnap;
    WorldSimSnap eventSnap;
    int firstDivergeTick = 0x3fffffff;
    bool baseActivated = false;
    bool baseFromRing = false;
    RingObject* baseRing = nullptr;
    int baseActivationFrame = -1;
    std::vector<GameObject*> requiredOrbsNearEvent;
    uint32_t expectedModeMaskAtHorizon = 0;
    float expectedXAtHorizon = 0.0f;
    bool baselineValid = false;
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

        // Crisp 1-decimal label directly to the left of the ring in bold Pusab with black outline
        std::string txt = fmt::format("{:.1f}", std::clamp(windowFloat, 0.1f, static_cast<float>(kMaxTrackedWindow)));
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
    std::string activePlaybackName;
    std::string sourceMacroName;
    std::string pendingAnalyzeMacroName;
    std::vector<SessionShowcase> sessionShowcases;
    float cachedTotalRaw = 0.0f;

    // Level-start snapshot (captured on PlayLayer::resetLevel)
    bool hasStartSnap = false;
    WorldSimSnap levelStartSnap;
    uint64_t startSnapLevelId = 0;
    PlayLayer* startSnapPlPtr = nullptr;

    // Incremental analysis state
    bool analyzing = false;
    int progressStep = 0; // 0 = idle, 1 = baseline, 2 = probing
    size_t currentEventIndex = 0;
    int baselineTick = 1;
    int baselineMaxTick = 0;
    size_t baselineEventCursor = 0;
    bool baselineDead = false;
    std::vector<BaselinePoint> baselineTrail;
    std::vector<ProbeJob> probeJobs;
    size_t activeJobIdx = 0;

    // Simulation state guards
    bool simulating = false;
    bool simDead = false;
    bool simReachedEnd = false;
    bool simIsDual = false;
    PlayLayer* simPlPtr = nullptr;
    WeakRef<PlayerObject> simP1;
    WeakRef<PlayerObject> simP2;
    Ref<cocos2d::CCNode> simScratchLayer = nullptr;
    Ref<GJGroundLayer> simGround1 = nullptr;
    Ref<GJGroundLayer> simGround2 = nullptr;
    std::unordered_set<GameObject*> simTouchedObjects;
    std::unordered_set<GameObject*> simActivatedOrbs;
    std::vector<std::pair<RingObject*, bool>> savedRingStates;
    std::vector<RingObject*> stepCandidateRings;
    std::vector<GameObject*> stepActivatedOrbs;

    struct ActiveEffectBackup {
        EffectGameObject* obj = nullptr;
        bool activated = false;
        bool p1 = false;
        bool p2 = false;
        bool isPortal = false;
    };
    std::vector<ActiveEffectBackup> stepEffectBackups;

    // Per-step jump/orb activation capture
    bool simJumpRecorded = false;
    bool simJumpPlayer1 = true;
    bool simJumpFromRing = false;
    RingObject* simJumpRing = nullptr;

    // Live run state
    FrameCounterStats liveStats;
    std::vector<bool> triggeredThisRun;
    bool hasPressedThisRun[2][4]{};

    // Persistent world-space markers owned on PlayLayer::m_objectLayer
    std::vector<Ref<PersistentRingNode>> worldMarkers;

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

    // FMOD SFX state (9 ascending bell tiers + dedicated ChannelGroup + voice cap)
    std::array<FMOD::Sound*, kBucketCount> sfxSounds{};
    FMOD::ChannelGroup* sfxGroup = nullptr;
    std::vector<FMOD::Channel*> activeChannels;
    bool sfxLoaded = false;
    FMOD::System* sfxSystemPtr = nullptr;
    std::vector<double> recentSfxTimes;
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

static uint32_t encodePlayerModeMask(PlayerObject* p, bool isDual) {
    if (!p) return 0;
    uint32_t m = 0;
    if (p->m_isShip) m |= (1u << 0);
    if (p->m_isBird) m |= (1u << 1);
    if (p->m_isBall) m |= (1u << 2);
    if (p->m_isDart) m |= (1u << 3);
    if (p->m_isRobot) m |= (1u << 4);
    if (p->m_isSpider) m |= (1u << 5);
    if (p->m_isSwing) m |= (1u << 6);
    if (p->m_isUpsideDown) m |= (1u << 7);
    if (p->m_vehicleSize < 0.85f) m |= (1u << 8);
    if (isDual) m |= (1u << 9);
    return m;
}

static void hideSimEffects(PlayerObject* p) {
    if (!p) return;
    p->setVisible(false);
    if (p->m_regularTrail) p->m_regularTrail->setVisible(false);
    if (p->m_waveTrail) p->m_waveTrail->setVisible(false);
    if (p->m_dashFireSprite) p->m_dashFireSprite->setVisible(false);
    auto stopPs = [](cocos2d::CCParticleSystemQuad* ps) {
        if (ps) {
            ps->setVisible(false);
            ps->stopSystem();
        }
    };
    stopPs(p->m_playerGroundParticles);
    stopPs(p->m_trailingParticles);
    stopPs(p->m_shipClickParticles);
    stopPs(p->m_vehicleGroundParticles);
    stopPs(p->m_ufoClickParticles);
    stopPs(p->m_robotBurstParticles);
    stopPs(p->m_dashParticles);
    stopPs(p->m_swingBurstParticles1);
    stopPs(p->m_swingBurstParticles2);
}

static PlayerSnap capturePlayerSnap(PlayerObject* p) {
    PlayerSnap s;
    if (!p) return s;
    s.nodePos = p->getPosition();
    s.lastPos = p->m_lastPosition;
    s.rotation = p->getRotation();
    s.rotX = p->getRotationX();
    s.rotY = p->getRotationY();
    s.scaleX = p->getScaleX();
    s.scaleY = p->getScaleY();

    s.m_position = p->m_position;
    s.m_yVelocity = p->m_yVelocity;
    s.m_fallSpeed = p->m_fallSpeed;
    s.m_yVelocityBeforeSlope = p->m_yVelocityBeforeSlope;
    s.m_yStart = p->m_yStart;
    s.m_gravity = p->m_gravity;
    s.m_gravityMod = p->m_gravityMod;
    s.m_playerSpeed = p->m_playerSpeed;
    s.m_speedMultiplier = p->m_speedMultiplier;
    s.m_vehicleSize = p->m_vehicleSize;
    s.m_accelerationOrSpeed = p->m_accelerationOrSpeed;
    s.m_snapDistance = p->m_snapDistance;
    s.m_objectSnappedTo = p->m_objectSnappedTo;

    s.m_isShip = p->m_isShip;
    s.m_isBird = p->m_isBird;
    s.m_isBall = p->m_isBall;
    s.m_isDart = p->m_isDart;
    s.m_isRobot = p->m_isRobot;
    s.m_isSpider = p->m_isSpider;
    s.m_isSwing = p->m_isSwing;
    s.m_isUpsideDown = p->m_isUpsideDown;
    s.m_isSecondPlayer = p->m_isSecondPlayer;

    s.m_isOnGround = p->m_isOnGround;
    s.m_touchingGround = p->m_touchingGround;
    s.m_landedSinceFlip = p->m_landedSinceFlip;
    s.m_isOnGround4 = p->m_isOnGround4;
    s.m_stateOnGround = p->m_stateOnGround;
    s.m_lastGroundObject = p->m_lastGroundObject;
    s.m_maybeLastGroundObject = p->m_maybeLastGroundObject;
    s.m_preLastGroundObject = p->m_preLastGroundObject;
    s.m_groundObjectMaterial = p->m_groundObjectMaterial;
    s.m_groundYVelocity = p->m_groundYVelocity;
    s.m_yVelocityRelated = p->m_yVelocityRelated;
    s.m_diagonalYStep = p->m_diagonalYStep;

    s.m_isOnSlope = p->m_isOnSlope;
    s.m_wasOnSlope = p->m_wasOnSlope;
    s.m_isCollidingWithSlope = p->m_isCollidingWithSlope;
    s.m_slopeResnapped = p->m_slopeResnapped;
    s.m_currentSlope = p->m_currentSlope;
    s.m_currentSlope2 = p->m_currentSlope2;
    s.m_currentPotentialSlope = p->m_currentPotentialSlope;
    s.m_collidingWithSlopeId = p->m_collidingWithSlopeId;
    s.m_slopeAngle = p->m_slopeAngle;
    s.m_slopeAngleRadians = p->m_slopeAngleRadians;
    s.m_slopeVelocity = p->m_slopeVelocity;
    s.m_currentSlopeYVelocity = p->m_currentSlopeYVelocity;
    s.m_slopeRotation = p->m_slopeRotation;
    s.m_slopeCenterOffset = p->m_slopeCenterOffset;
    s.m_slopeStartTime = p->m_slopeStartTime;
    s.m_slopeIsDownhill = p->m_slopeIsDownhill;
    s.m_lastSlopeSnapY = p->m_lastSlopeSnapY;
    s.m_lastSlopeSnapOffset = p->m_lastSlopeSnapOffset;
    s.m_lastSlopeSnapAtFarEdge = p->m_lastSlopeSnapAtFarEdge;
    s.m_lastSlopeSnapAtNearEdge = p->m_lastSlopeSnapAtNearEdge;

    s.m_isDashing = p->m_isDashing;
    s.m_dashFireFrame = p->m_dashFireFrame;
    s.m_dashX = p->m_dashX;
    s.m_dashY = p->m_dashY;
    s.m_dashAngle = p->m_dashAngle;
    s.m_dashStartTime = p->m_dashStartTime;
    s.m_dashRing = p->m_dashRing;

    s.touchingRings.clear();
    if (p->m_touchingRings && p->m_touchingRings->count() > 0) {
        s.touchingRings.reserve(p->m_touchingRings->count());
        for (unsigned int i = 0; i < p->m_touchingRings->count(); ++i) {
            if (auto* ring = typeinfo_cast<RingObject*>(p->m_touchingRings->objectAtIndex(i))) {
                s.touchingRings.push_back(ring);
            }
        }
    }
    s.touchedRings = p->m_touchedRings;
    s.usedRings = p->m_usedRings;
    s.m_touchedRing = p->m_touchedRing;
    s.m_touchedCustomRing = p->m_touchedCustomRing;
    s.m_touchedGravityPortal = p->m_touchedGravityPortal;
    s.m_touchedPad = p->m_touchedPad;
    s.m_lastActivatedPortal = p->m_lastActivatedPortal;

    s.m_isGoingLeft = p->m_isGoingLeft;
    s.m_isSideways = p->m_isSideways;
    s.m_isPlatformer = p->m_isPlatformer;
    s.m_platformerXVelocity = p->m_platformerXVelocity;
    s.m_holdingLeft = p->m_holdingLeft;
    s.m_holdingRight = p->m_holdingRight;
    s.m_leftPressedFirst = p->m_leftPressedFirst;
    s.m_reverseCooldown = p->m_reverseCooldown;
    s.m_maybeReverseSpeed = p->m_maybeReverseSpeed;
    s.m_reverseSyncStep = p->m_reverseSyncStep;
    s.m_reverseSync = p->m_reverseSync;
    s.m_wasTeleported = p->m_wasTeleported;
    s.m_fixGravityBug = p->m_fixGravityBug;

    s.holdingButtons.clear();
    for (auto const& kv : p->m_holdingButtons) {
        s.holdingButtons.emplace_back(kv.first, kv.second);
    }
    s.m_jumpBuffered = p->m_jumpBuffered;
    s.m_wasJumpBuffered = p->m_wasJumpBuffered;
    s.m_stateJumpBuffered = p->m_stateJumpBuffered;
    s.m_wasRobotJump = p->m_wasRobotJump;
    s.m_stateNoAutoJump = p->m_stateNoAutoJump;
    s.m_stateRingJump = p->m_stateRingJump;
    s.m_statePreJump = p->m_statePreJump;
    s.m_ringJumpedSincePress = p->m_ringJumpedSincePress;
    s.m_usedRingThisStep = p->m_usedRingThisStep;
    s.m_isRising = p->m_isRising;
    s.m_hasStartedFalling = p->m_hasStartedFalling;
    s.m_decreaseBoostSlide = p->m_decreaseBoostSlide;

    s.m_totalTime = p->m_totalTime;
    s.m_lastJumpTime = p->m_lastJumpTime;
    s.m_lastFlipTime = p->m_lastFlipTime;
    s.m_lastSpiderFlipTime = p->m_lastSpiderFlipTime;
    s.m_lastLandTime = p->m_lastLandTime;
    s.m_lastGroundXDeltaTime = p->m_lastGroundXDeltaTime;
    s.m_slopeJumpResetTime = p->m_slopeJumpResetTime;
    s.m_gameModeChangedTime = p->m_gameModeChangedTime;

    s.m_rotationSpeed = p->m_rotationSpeed;
    s.m_rotateSpeed = p->m_rotateSpeed;
    s.m_isRotating = p->m_isRotating;
    s.m_ballSpinning = p->m_ballSpinning;

    s.m_collidedTopMinY = p->m_collidedTopMinY;
    s.m_collidedBottomMaxY = p->m_collidedBottomMaxY;
    s.m_collidedLeftMaxX = p->m_collidedLeftMaxX;
    s.m_collidedRightMinX = p->m_collidedRightMinX;
    s.m_prevCollisionBottom = p->m_prevCollisionBottom;
    s.m_prevCollisionTop = p->m_prevCollisionTop;
    return s;
}

static void applyPlayerSnap(PlayerObject* dst, PlayerSnap const& s) {
    if (!dst) return;
    dst->setPosition(s.nodePos);
    dst->m_lastPosition = s.lastPos;
    dst->setRotation(s.rotation);
    dst->setRotationX(s.rotX);
    dst->setRotationY(s.rotY);
    dst->setScaleX(s.scaleX);
    dst->setScaleY(s.scaleY);

    dst->m_position = s.m_position;
    dst->m_yVelocity = s.m_yVelocity;
    dst->m_fallSpeed = s.m_fallSpeed;
    dst->m_yVelocityBeforeSlope = s.m_yVelocityBeforeSlope;
    dst->m_yStart = s.m_yStart;
    dst->m_gravity = s.m_gravity;
    dst->m_gravityMod = s.m_gravityMod;
    dst->m_playerSpeed = s.m_playerSpeed;
    dst->m_speedMultiplier = s.m_speedMultiplier;
    dst->m_vehicleSize = s.m_vehicleSize;
    dst->m_accelerationOrSpeed = s.m_accelerationOrSpeed;
    dst->m_snapDistance = s.m_snapDistance;
    dst->m_objectSnappedTo = s.m_objectSnappedTo;

    dst->m_isShip = s.m_isShip;
    dst->m_isBird = s.m_isBird;
    dst->m_isBall = s.m_isBall;
    dst->m_isDart = s.m_isDart;
    dst->m_isRobot = s.m_isRobot;
    dst->m_isSpider = s.m_isSpider;
    dst->m_isSwing = s.m_isSwing;
    dst->m_isUpsideDown = s.m_isUpsideDown;
    dst->m_isSecondPlayer = s.m_isSecondPlayer;

    dst->m_isOnGround = s.m_isOnGround;
    dst->m_touchingGround = s.m_touchingGround;
    dst->m_landedSinceFlip = s.m_landedSinceFlip;
    dst->m_isOnGround4 = s.m_isOnGround4;
    dst->m_stateOnGround = s.m_stateOnGround;
    dst->m_lastGroundObject = s.m_lastGroundObject;
    dst->m_maybeLastGroundObject = s.m_maybeLastGroundObject;
    dst->m_preLastGroundObject = s.m_preLastGroundObject;
    dst->m_groundObjectMaterial = s.m_groundObjectMaterial;
    dst->m_groundYVelocity = s.m_groundYVelocity;
    dst->m_yVelocityRelated = s.m_yVelocityRelated;
    dst->m_diagonalYStep = s.m_diagonalYStep;

    dst->m_isOnSlope = s.m_isOnSlope;
    dst->m_wasOnSlope = s.m_wasOnSlope;
    dst->m_isCollidingWithSlope = s.m_isCollidingWithSlope;
    dst->m_slopeResnapped = s.m_slopeResnapped;
    dst->m_currentSlope = s.m_currentSlope;
    dst->m_currentSlope2 = s.m_currentSlope2;
    dst->m_currentPotentialSlope = s.m_currentPotentialSlope;
    dst->m_collidingWithSlopeId = s.m_collidingWithSlopeId;
    dst->m_slopeAngle = s.m_slopeAngle;
    dst->m_slopeAngleRadians = s.m_slopeAngleRadians;
    dst->m_slopeVelocity = s.m_slopeVelocity;
    dst->m_currentSlopeYVelocity = s.m_currentSlopeYVelocity;
    dst->m_slopeRotation = s.m_slopeRotation;
    dst->m_slopeCenterOffset = s.m_slopeCenterOffset;
    dst->m_slopeStartTime = s.m_slopeStartTime;
    dst->m_slopeIsDownhill = s.m_slopeIsDownhill;
    dst->m_lastSlopeSnapY = s.m_lastSlopeSnapY;
    dst->m_lastSlopeSnapOffset = s.m_lastSlopeSnapOffset;
    dst->m_lastSlopeSnapAtFarEdge = s.m_lastSlopeSnapAtFarEdge;
    dst->m_lastSlopeSnapAtNearEdge = s.m_lastSlopeSnapAtNearEdge;

    dst->m_isDashing = s.m_isDashing;
    dst->m_dashFireFrame = s.m_dashFireFrame;
    dst->m_dashX = s.m_dashX;
    dst->m_dashY = s.m_dashY;
    dst->m_dashAngle = s.m_dashAngle;
    dst->m_dashStartTime = s.m_dashStartTime;
    dst->m_dashRing = s.m_dashRing;

    if (dst->m_touchingRings) {
        dst->m_touchingRings->removeAllObjects();
        for (auto* ring : s.touchingRings) {
            if (ring && reinterpret_cast<std::uintptr_t>(ring) >= 0x10000) {
                dst->m_touchingRings->addObject(ring);
            }
        }
    }
    dst->m_touchedRings = s.touchedRings;
    dst->m_usedRings = s.usedRings;
    dst->m_touchedRing = s.m_touchedRing;
    dst->m_touchedCustomRing = s.m_touchedCustomRing;
    dst->m_touchedGravityPortal = s.m_touchedGravityPortal;
    dst->m_touchedPad = s.m_touchedPad;
    dst->m_lastActivatedPortal = s.m_lastActivatedPortal;

    dst->m_isGoingLeft = s.m_isGoingLeft;
    dst->m_isSideways = s.m_isSideways;
    dst->m_isPlatformer = s.m_isPlatformer;
    dst->m_platformerXVelocity = s.m_platformerXVelocity;
    dst->m_holdingLeft = s.m_holdingLeft;
    dst->m_holdingRight = s.m_holdingRight;
    dst->m_leftPressedFirst = s.m_leftPressedFirst;
    dst->m_reverseCooldown = s.m_reverseCooldown;
    dst->m_maybeReverseSpeed = s.m_maybeReverseSpeed;
    dst->m_reverseSyncStep = s.m_reverseSyncStep;
    dst->m_reverseSync = s.m_reverseSync;
    dst->m_wasTeleported = s.m_wasTeleported;
    dst->m_fixGravityBug = s.m_fixGravityBug;

    dst->m_holdingButtons.clear();
    for (auto const& kv : s.holdingButtons) {
        dst->m_holdingButtons[kv.first] = kv.second;
    }
    dst->m_jumpBuffered = s.m_jumpBuffered;
    dst->m_wasJumpBuffered = s.m_wasJumpBuffered;
    dst->m_stateJumpBuffered = s.m_stateJumpBuffered;
    dst->m_wasRobotJump = s.m_wasRobotJump;
    dst->m_stateNoAutoJump = s.m_stateNoAutoJump;
    dst->m_stateRingJump = s.m_stateRingJump;
    dst->m_statePreJump = s.m_statePreJump;
    dst->m_ringJumpedSincePress = s.m_ringJumpedSincePress;
    dst->m_usedRingThisStep = s.m_usedRingThisStep;
    dst->m_isRising = s.m_isRising;
    dst->m_hasStartedFalling = s.m_hasStartedFalling;
    dst->m_decreaseBoostSlide = s.m_decreaseBoostSlide;

    dst->m_totalTime = s.m_totalTime;
    dst->m_lastJumpTime = s.m_lastJumpTime;
    dst->m_lastFlipTime = s.m_lastFlipTime;
    dst->m_lastSpiderFlipTime = s.m_lastSpiderFlipTime;
    dst->m_lastLandTime = s.m_lastLandTime;
    dst->m_lastGroundXDeltaTime = s.m_lastGroundXDeltaTime;
    dst->m_slopeJumpResetTime = s.m_slopeJumpResetTime;
    dst->m_gameModeChangedTime = s.m_gameModeChangedTime;

    dst->m_rotationSpeed = s.m_rotationSpeed;
    dst->m_rotateSpeed = s.m_rotateSpeed;
    dst->m_isRotating = s.m_isRotating;
    dst->m_ballSpinning = s.m_ballSpinning;

    dst->m_collidedTopMinY = s.m_collidedTopMinY;
    dst->m_collidedBottomMaxY = s.m_collidedBottomMaxY;
    dst->m_collidedLeftMaxX = s.m_collidedLeftMaxX;
    dst->m_collidedRightMinX = s.m_collidedRightMinX;
    dst->m_prevCollisionBottom = s.m_prevCollisionBottom;
    dst->m_prevCollisionTop = s.m_prevCollisionTop;

    if (dst->m_collisionLogTop) dst->m_collisionLogTop->removeAllObjects();
    if (dst->m_collisionLogBottom) dst->m_collisionLogBottom->removeAllObjects();
    if (dst->m_collisionLogLeft) dst->m_collisionLogLeft->removeAllObjects();
    if (dst->m_collisionLogRight) dst->m_collisionLogRight->removeAllObjects();
    dst->m_lastCollisionLeft = -1;
    dst->m_lastCollisionRight = -1;
    dst->m_lastCollisionBottom = -1;
    dst->m_lastCollisionTop = -1;

    dst->m_isDead = false;
    dst->m_maybeIsColliding = false;
    dst->m_isObjectRectDirty = true;
}

static WorldSimSnap captureWorldSnap(int frame, PlayLayer* pl, PlayerObject* p1, PlayerObject* p2, bool isDual) {
    WorldSimSnap snap;
    snap.frame = frame;
    snap.isDual = isDual;
    if (pl) snap.gameState = SimGameStateBackup::capture(pl->m_gameState);
    snap.p1 = capturePlayerSnap(p1);
    if (p2) snap.p2 = capturePlayerSnap(p2);
    snap.touchedObjects.assign(s_fc.simTouchedObjects.begin(), s_fc.simTouchedObjects.end());
    snap.activatedOrbs.assign(s_fc.simActivatedOrbs.begin(), s_fc.simActivatedOrbs.end());
    return snap;
}

static void restoreWorldSnap(PlayLayer* pl, WorldSimSnap const& snap) {
    if (!pl) return;
    snap.gameState.restore(pl->m_gameState);
    if (auto p1 = s_fc.simP1.lock(); p1 && p1->getParent()) {
        applyPlayerSnap(p1.data(), snap.p1);
        p1->m_isSecondPlayer = false;
        hideSimEffects(p1.data());
    }
    if (auto p2 = s_fc.simP2.lock(); p2 && p2->getParent()) {
        applyPlayerSnap(p2.data(), snap.p2);
        p2->m_isSecondPlayer = true;
        hideSimEffects(p2.data());
    }
    s_fc.simIsDual = snap.isDual;
    s_fc.simDead = false;
    s_fc.simReachedEnd = false;
    s_fc.simTouchedObjects.clear();
    s_fc.simTouchedObjects.insert(snap.touchedObjects.begin(), snap.touchedObjects.end());
    s_fc.simActivatedOrbs.clear();
    s_fc.simActivatedOrbs.insert(snap.activatedOrbs.begin(), snap.activatedOrbs.end());
}

static void cleanupSimPlayers() {
    if (auto p1 = s_fc.simP1.lock()) {
        if (p1->getParent()) p1->removeFromParent();
    }
    s_fc.simP1 = {};
    if (auto p2 = s_fc.simP2.lock()) {
        if (p2->getParent()) p2->removeFromParent();
    }
    s_fc.simP2 = {};
    if (s_fc.simScratchLayer) {
        if (s_fc.simScratchLayer->getParent()) s_fc.simScratchLayer->removeFromParentAndCleanup(true);
        s_fc.simScratchLayer = nullptr;
    }
    s_fc.simGround1 = nullptr;
    s_fc.simGround2 = nullptr;
    s_fc.simPlPtr = nullptr;
}

static bool ensureSimPlayers(PlayLayer* pl) {
    if (!pl || !pl->m_objectLayer || !pl->m_player1 || !pl->m_objects || pl->m_objects->count() == 0) {
        return false;
    }
    if (s_fc.simPlPtr != pl) {
        cleanupSimPlayers();
        s_fc.simPlPtr = pl;
    }
    if (!s_fc.simScratchLayer || !s_fc.simScratchLayer->getParent()) {
        auto* scratch = cocos2d::CCNode::create();
        if (scratch) {
            scratch->setVisible(false);
            scratch->setID("axis-fc-sim-scratch");
            pl->m_objectLayer->addChild(scratch, -1000000);
            s_fc.simScratchLayer = scratch;
            if (auto* g1 = GJGroundLayer::create(1, 0)) {
                g1->setVisible(false);
                scratch->addChild(g1);
                s_fc.simGround1 = g1;
            }
            if (auto* g2 = GJGroundLayer::create(1, 0)) {
                g2->setVisible(false);
                scratch->addChild(g2);
                s_fc.simGround2 = g2;
            }
        }
    }
    auto checkSlot = [&](WeakRef<PlayerObject>& slot, PlayerObject* tmpl, bool isP2) -> bool {
        auto locked = slot.lock();
        if (locked && locked->getParent() != pl->m_objectLayer) {
            if (locked->getParent()) locked->removeFromParent();
            locked = nullptr;
            slot = {};
        }
        if (!locked && tmpl) {
            auto* created = PlayerObject::create(1, 1, pl, pl->m_objectLayer, !pl->m_isEditor);
            if (created) {
                created->setID(isP2 ? "axis-fc-sim-player2" : "axis-fc-sim-player1");
                created->copyAttributes(tmpl);
                created->m_isSecondPlayer = isP2;
                created->setVisible(false);
                created->m_isPlatformer = tmpl->m_isPlatformer;
                hideSimEffects(created);
                pl->m_objectLayer->addChild(created, tmpl->getZOrder());
                slot = WeakRef<PlayerObject>(created);
                return true;
            }
            return false;
        }
        return locked != nullptr;
    };
    bool ok1 = checkSlot(s_fc.simP1, pl->m_player1, false);
    if (pl->m_player2) {
        checkSlot(s_fc.simP2, pl->m_player2, true);
    }
    return ok1;
}

static void saveAndTrackRingState(RingObject* ring) {
    if (!ring || reinterpret_cast<std::uintptr_t>(ring) < 0x10000) return;
    for (auto const& kv : s_fc.savedRingStates) {
        if (kv.first == ring) return;
    }
    s_fc.savedRingStates.emplace_back(ring, ring->m_isActivated);
}

static void restoreSavedRingStates() {
    for (auto it = s_fc.savedRingStates.rbegin(); it != s_fc.savedRingStates.rend(); ++it) {
        if (it->first && reinterpret_cast<std::uintptr_t>(it->first) >= 0x10000) {
            it->first->m_isActivated = it->second;
        }
    }
    s_fc.savedRingStates.clear();
}

struct SimLiveGuard {
    PlayLayer* pl = nullptr;
    SimGameStateBackup savedState;
    GJGroundLayer* origG1 = nullptr;
    GJGroundLayer* origG2 = nullptr;
    bool origHideGround = false;
    cocos2d::CCNode* objLayer = nullptr;
    cocos2d::CCPoint origLayerPos{0.f, 0.f};
    float origScaleX = 1.0f;
    float origScaleY = 1.0f;
    float origAngle = 0.0f;
    bool origLayerVis = true;
    bool origDebugDraw = false;
    bool origDisableHitbox = false;
    bool origHitboxesOnDeath = false;
    bool origPlayerDied = false;
    bool origDebugVisible = false;

    explicit SimLiveGuard(PlayLayer* layer) : pl(layer) {
        s_fc.simulating = true;
        if (!pl) return;
        savedState = SimGameStateBackup::capture(pl->m_gameState);
        origG1 = pl->m_groundLayer;
        origG2 = pl->m_groundLayer2;
        origHideGround = pl->m_hideGround;
        if (s_fc.simGround1) pl->m_groundLayer = s_fc.simGround1.data();
        if (s_fc.simGround2) pl->m_groundLayer2 = s_fc.simGround2.data();
        objLayer = pl->m_objectLayer;
        if (objLayer) {
            origLayerPos = objLayer->getPosition();
            origScaleX = objLayer->getScaleX();
            origScaleY = objLayer->getScaleY();
            origAngle = objLayer->getRotation();
            origLayerVis = objLayer->isVisible();
        }
        origDebugDraw = pl->m_isDebugDrawEnabled;
        origDisableHitbox = pl->m_disablePlayerHitbox;
        origHitboxesOnDeath = pl->m_hitboxesOnDeath;
        origPlayerDied = pl->m_playerDied;
        origDebugVisible = pl->m_debugDrawNode ? pl->m_debugDrawNode->isVisible() : false;

        pl->m_isDebugDrawEnabled = false;
        pl->m_hitboxesOnDeath = false;
        pl->m_playerDied = false;
    }

    ~SimLiveGuard() {
        restoreSavedRingStates();
        if (pl) {
            pl->m_groundLayer = origG1;
            pl->m_groundLayer2 = origG2;
            savedState.restore(pl->m_gameState);
            pl->m_hideGround = origHideGround;
            if (objLayer) {
                objLayer->setPosition(origLayerPos);
                objLayer->setScaleX(origScaleX);
                objLayer->setScaleY(origScaleY);
                objLayer->setRotation(origAngle);
                objLayer->setVisible(origLayerVis);
            }
            pl->m_isDebugDrawEnabled = origDebugDraw;
            pl->m_disablePlayerHitbox = origDisableHitbox;
            pl->m_hitboxesOnDeath = origHitboxesOnDeath;
            pl->m_playerDied = origPlayerDied;
            if (pl->m_debugDrawNode) {
                pl->m_debugDrawNode->setVisible(origDebugVisible);
            }
        }
        s_fc.simulating = false;
    }
};

static float getEffectiveSimDt(PlayLayer* pl) {
    auto const& fast = Config::get().fast();
    double tps = fast.physicsTpsEnabled ? static_cast<double>(std::max(60, fast.physicsTps)) : kSimTps;
    float timeWarp = 1.0f;
    if (pl && std::isfinite(pl->m_gameState.m_timeWarp)) {
        timeWarp = std::clamp(pl->m_gameState.m_timeWarp, 0.05f, 4.0f);
    }
    return static_cast<float>((60.0 / tps) * timeWarp);
}

static void applySimSpecialCollision(GJBaseGameLayer* bgl, PlayerObject* player, GameObject* obj) {
    if (!bgl || !player || !obj ||
        reinterpret_cast<std::uintptr_t>(player) < 0x10000 ||
        reinterpret_cast<std::uintptr_t>(obj) < 0x10000 ||
        obj->m_isGroupDisabled || obj->m_isGroupDisabledTemp || obj->m_shouldDeactivate) {
        return;
    }

    bool overlaps = false;
    if (obj->m_orientedBox && player->m_orientedBox &&
        reinterpret_cast<std::uintptr_t>(obj->m_orientedBox) >= 0x10000 &&
        reinterpret_cast<std::uintptr_t>(player->m_orientedBox) >= 0x10000) {
        overlaps = obj->m_orientedBox->overlaps(player->m_orientedBox);
    } else {
        overlaps = player->getObjectRect().intersectsRect(obj->getObjectRect());
    }
    if (!overlaps) {
        return;
    }

    if (!s_fc.simTouchedObjects.insert(obj).second) {
        return;
    }

    switch (obj->m_objectID) {
        case 200:  player->m_playerSpeed = 0.7f; return;
        case 201:  player->m_playerSpeed = 0.9f; return;
        case 202:  player->m_playerSpeed = 1.1f; return;
        case 203:  player->m_playerSpeed = 1.3f; return;
        case 1334: player->m_playerSpeed = 1.6f; return;
        default: break;
    }

    auto setSimMode = [&](int targetMode) {
        if (player->m_isShip) player->toggleFlyMode(false, true);
        if (player->m_isBall) player->toggleRollMode(false, true);
        if (player->m_isBird) player->toggleBirdMode(false, true);
        if (player->m_isDart) player->toggleDartMode(false, true);
        if (player->m_isRobot) player->toggleRobotMode(false, true);
        if (player->m_isSpider) player->toggleSpiderMode(false, true);
        if (player->m_isSwing) player->toggleSwingMode(false, true);
        switch (targetMode) {
            case 1: player->toggleFlyMode(true, true); break;
            case 2: player->toggleRollMode(true, true); break;
            case 3: player->toggleBirdMode(true, true); break;
            case 4: player->toggleDartMode(true, true); break;
            case 5: player->toggleRobotMode(true, true); break;
            case 6: player->toggleSpiderMode(true, true); break;
            case 7: player->toggleSwingMode(true, true); break;
            default: break;
        }
        player->m_isDead = false;
    };

    switch (obj->m_objectType) {
        case GameObjectType::CubePortal:   setSimMode(0); break;
        case GameObjectType::ShipPortal:   setSimMode(1); break;
        case GameObjectType::BallPortal:   setSimMode(2); break;
        case GameObjectType::UfoPortal:    setSimMode(3); break;
        case GameObjectType::WavePortal:   setSimMode(4); break;
        case GameObjectType::RobotPortal:  setSimMode(5); break;
        case GameObjectType::SpiderPortal: setSimMode(6); break;
        case GameObjectType::SwingPortal:  setSimMode(7); break;
        case GameObjectType::DualPortal:
            if (!s_fc.simIsDual) {
                auto sim1 = s_fc.simP1.lock();
                auto sim2 = s_fc.simP2.lock();
                if (sim1 && sim2) {
                    applyPlayerSnap(sim2.data(), capturePlayerSnap(sim1.data()));
                    sim2->m_isSecondPlayer = true;
                    sim2->flipGravity(!sim1->m_isUpsideDown, true);
                    hideSimEffects(sim2.data());
                }
            }
            s_fc.simIsDual = true;
            bgl->m_gameState.m_isDualMode = true;
            break;
        case GameObjectType::SoloPortal:
            s_fc.simIsDual = false;
            bgl->m_gameState.m_isDualMode = false;
            break;
        default:
            break;
    }
}

static bool isRingObjectType(GameObjectType t) {
    switch (t) {
        case GameObjectType::YellowJumpRing:
        case GameObjectType::PinkJumpRing:
        case GameObjectType::RedJumpRing:
        case GameObjectType::GravityRing:
        case GameObjectType::GreenRing:
        case GameObjectType::DropRing:
        case GameObjectType::DashRing:
        case GameObjectType::GravityDashRing:
        case GameObjectType::SpiderOrb:
        case GameObjectType::CustomRing:
        case GameObjectType::TeleportOrb:
            return true;
        default:
            return false;
    }
}

static bool isPadOrGravityOrSizeObject(GameObject* obj) {
    if (!obj) return false;
    if (obj->m_objectID == 99 || obj->m_objectID == 101) return true;
    switch (obj->m_objectType) {
        case GameObjectType::YellowJumpPad:
        case GameObjectType::PinkJumpPad:
        case GameObjectType::RedJumpPad:
        case GameObjectType::GravityPad:
        case GameObjectType::SpiderPad:
        case GameObjectType::RegularSizePortal:
        case GameObjectType::MiniSizePortal:
        case GameObjectType::NormalGravityPortal:
        case GameObjectType::InverseGravityPortal:
        case GameObjectType::GravityTogglePortal:
            return true;
        default:
            return false;
    }
}

static bool isSimPortalType(GameObject* obj) {
    if (!obj) return false;
    if (obj->m_objectID == 99 || obj->m_objectID == 101) return true;
    switch (obj->m_objectType) {
        case GameObjectType::RegularSizePortal:
        case GameObjectType::MiniSizePortal:
        case GameObjectType::NormalGravityPortal:
        case GameObjectType::InverseGravityPortal:
        case GameObjectType::GravityTogglePortal:
            return true;
        default:
            return false;
    }
}

static bool isPhysicsModifierBlockId(int objectID) {
    return objectID == 1755 || objectID == 1813 || objectID == 1814 ||
           objectID == 1829 || objectID == 1859;
}

static void stepSingleSimPlayer(GJBaseGameLayer* bgl, PlayerObject* p, float stepDt) {
    if (!bgl || !p || s_fc.simDead || s_fc.simReachedEnd || stepDt <= 1e-6f) return;
    p->resetTouchedRings(false);
    if (p->m_collisionLogTop) p->m_collisionLogTop->removeAllObjects();
    if (p->m_collisionLogBottom) p->m_collisionLogBottom->removeAllObjects();
    if (p->m_collisionLogLeft) p->m_collisionLogLeft->removeAllObjects();
    if (p->m_collisionLogRight) p->m_collisionLogRight->removeAllObjects();
    p->m_lastCollisionLeft = -1;
    p->m_lastCollisionRight = -1;
    p->m_lastCollisionBottom = -1;
    p->m_lastCollisionTop = -1;

    float timeStep = stepDt / 60.0f;
    p->m_totalTime += static_cast<double>(timeStep);
    p->updateInternalActions(timeStep);
    p->m_lastPosition = p->getPosition();

    s_fc.stepCandidateRings.clear();
    p->update(stepDt);
    if (!s_fc.simDead && !s_fc.simReachedEnd && !p->m_isDead) {
        bgl->checkCollisions(p, stepDt, false);
    }
    for (auto* ring : s_fc.stepCandidateRings) {
        if (ring && reinterpret_cast<std::uintptr_t>(ring) >= 0x10000 && ring->m_isActivated) {
            markSimObjectActivated(ring);
        }
    }
    s_fc.stepCandidateRings.clear();

    if (!s_fc.simDead && !s_fc.simReachedEnd && !p->m_isDead) {
        p->updateRotation(stepDt);
    }
    hideSimEffects(p);
    if (p->m_isDead) {
        s_fc.simDead = true;
    }
}

static void applySimButton(GJBaseGameLayer* bgl, bool down, int button, bool player2) {
    if (!bgl) return;
    bool p1 = !(player2 && s_fc.simIsDual);
    auto target = p1 ? s_fc.simP1.lock() : s_fc.simP2.lock();
    if (!target) return;
    if (down) {
        std::vector<RingObject*> touchingBefore;
        if (target->m_touchingRings && target->m_touchingRings->count() > 0) {
            for (unsigned int i = 0; i < target->m_touchingRings->count(); ++i) {
                if (auto* ring = typeinfo_cast<RingObject*>(target->m_touchingRings->objectAtIndex(i))) {
                    touchingBefore.push_back(ring);
                }
            }
        }
        target->pushButton(static_cast<PlayerButton>(button));
        for (auto* ring : touchingBefore) {
            if (ring && reinterpret_cast<std::uintptr_t>(ring) >= 0x10000 && ring->m_isActivated) {
                markSimObjectActivated(ring);
            }
        }
        if (button == 1 && !s_fc.simJumpRecorded &&
            (target->m_isShip || target->m_isDart || target->m_isBird || target->m_isSwing)) {
            s_fc.simJumpRecorded = true;
            s_fc.simJumpPlayer1 = p1;
            s_fc.simJumpFromRing = false;
            s_fc.simJumpRing = nullptr;
        }
    } else {
        target->releaseButton(static_cast<PlayerButton>(button));
    }
}

static void stepSimWorldTick(PlayLayer* pl, float stepDt = kSimDt) {
    s_fc.stepActivatedOrbs.clear();
    if (!pl || s_fc.simDead || s_fc.simReachedEnd || stepDt <= 1e-6f) return;
    if (auto p1 = s_fc.simP1.lock()) {
        stepSingleSimPlayer(pl, p1.data(), stepDt);
    } else {
        s_fc.simDead = true;
        return;
    }
    if (s_fc.simIsDual && !s_fc.simDead && !s_fc.simReachedEnd) {
        if (auto p2 = s_fc.simP2.lock()) {
            stepSingleSimPlayer(pl, p2.data(), stepDt);
        }
    }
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

static void playBucketSound(int bucketIdx) {
    if (bucketIdx < 0 || bucketIdx >= kBucketCount) return;
    auto const& cfg = Config::get();
    if (!cfg.getBool("frame_counter.sfx_enabled", true)) return;
    float masterVol = std::clamp(cfg.getFloat("frame_counter.sfx_volume", 0.85f), 0.0f, 1.0f);
    if (masterVol <= 0.001f) return;

    if (!loadSfxSoundsIfNeeded()) return;
    FMOD::Sound* snd = s_fc.sfxSounds[static_cast<size_t>(bucketIdx)];
    auto* engine = FMODAudioEngine::sharedEngine();
    if (!snd || !engine || !engine->m_system) return;

    auto& chs = s_fc.activeChannels;
    chs.erase(
        std::remove_if(chs.begin(), chs.end(), [](FMOD::Channel* c) {
            bool playing = false;
            return !c || c->isPlaying(&playing) != FMOD_OK || !playing;
        }),
        chs.end()
    );
    while (chs.size() >= 16) {
        if (chs.front()) chs.front()->stop();
        chs.erase(chs.begin());
    }

    double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    auto& times = s_fc.recentSfxTimes;
    times.erase(
        std::remove_if(times.begin(), times.end(), [now](double t) {
            return (now - t) > kAntiClipWindowSec;
        }),
        times.end()
    );
    int activeCount = static_cast<int>(times.size()) + 1;
    times.push_back(now);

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
    syncVanillaPctLabelVisibility(pl, show);

    if (s_fc.hudContainer) s_fc.hudContainer->setVisible(show);
    if (s_fc.bottomHudContainer) s_fc.bottomHudContainer->setVisible(show);
    if (s_fc.topCenterContainer) s_fc.topCenterContainer->setVisible(show);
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
    cocos2d::ccColor3B col = kBuckets[bucketIdx].color;

    if (auto* ring = PersistentRingNode::create(windowFloat, col)) {
        ring->setPosition(pos);
        ring->setRotation(-pl->m_gameState.m_cameraAngle);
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
// High-Accuracy 240 TPS + Sub-Frame (3840 Hz) Headless Prober
// -----------------------------------------------------------------------------

static bool runShiftedOffsetTest(PlayLayer* pl, ProbeJob const& job, int deltaTicks, float subAlpha = 0.0f, bool isSubProbe = false) {
    auto const& evs = getRuntimeState().replayEvents;
    restoreWorldSnap(pl, job.anchorSnap);

    float simDt = getEffectiveSimDt(pl);
    int shiftedFrame = job.eventFrame + deltaTicks;
    float effSubAlpha = isSubProbe
        ? std::clamp(subAlpha, 0.0f, 0.999f)
        : ((deltaTicks == 0) ? static_cast<float>(std::clamp(job.eventStepOffset, 0.0, 0.999)) : 0.0f);
    std::vector<GameObject*> orbsActivatedThisRun;

    struct ScheduledInput {
        int frame;
        float subAlpha;
        bool down;
        int button;
        bool player2;
        size_t origIdx;
    };
    std::vector<ScheduledInput> sched;
    sched.reserve(24);

    int adjustedPairedReleaseFrame = job.pairedReleaseOrigFrame;
    if (job.down && job.pairedReleaseIdx >= 0 && job.pairedReleaseOrigFrame >= job.eventFrame) {
        int origHold = job.pairedReleaseOrigFrame - job.eventFrame;
        if (shiftedFrame >= job.pairedReleaseOrigFrame) {
            int minHold = (origHold <= 10) ? std::max(1, origHold) : 1;
            adjustedPairedReleaseFrame = shiftedFrame + minHold;
        }
    }

    for (size_t k = 0; k < evs.size(); ++k) {
        if (k == job.eventIndex) continue;
        int ef = evs[k].frame;
        float sa = static_cast<float>(std::clamp(evs[k].stepOffset, 0.0, 0.999));
        if (static_cast<int>(k) == job.pairedReleaseIdx) {
            ef = adjustedPairedReleaseFrame;
            if (ef != job.pairedReleaseOrigFrame) sa = 0.0f;
        }
        if (ef >= job.anchorFrame && ef <= job.horizonFrame) {
            sched.push_back({ef, sa, evs[k].down, evs[k].button, evs[k].player2, k});
        }
    }
    sched.push_back({shiftedFrame, effSubAlpha, job.down, job.button, job.player2, job.eventIndex});

    std::sort(sched.begin(), sched.end(), [](ScheduledInput const& a, ScheduledInput const& b) {
        if (a.frame != b.frame) return a.frame < b.frame;
        if (std::abs(a.subAlpha - b.subAlpha) > 1e-4f) return a.subAlpha < b.subAlpha;
        return a.origIdx < b.origIdx;
    });

    size_t cursor = 0;
    bool targetPressExecuted = false;
    bool targetReleaseExecuted = (job.pairedReleaseIdx < 0 || job.pairedReleaseOrigFrame < job.anchorFrame || job.pairedReleaseOrigFrame > job.horizonFrame);
    bool testActivatedBaseRing = false;
    bool testActivatedAnyJump = false;
    int settleCheckStart = std::max(job.eventFrame, shiftedFrame) + 6;

    auto dispatchScheduled = [&](ScheduledInput const& sc) {
        bool p2 = sc.player2;
        if (!pl->m_levelSettings || !pl->m_levelSettings->m_twoPlayerMode) p2 = false;
        if (sc.origIdx == job.eventIndex) {
            s_fc.simJumpRecorded = false;
            targetPressExecuted = true;
        }
        if (static_cast<int>(sc.origIdx) == job.pairedReleaseIdx) {
            targetReleaseExecuted = true;
        }
        applySimButton(pl, sc.down, sc.button, p2);
        if (sc.origIdx == job.eventIndex && s_fc.simJumpRecorded) {
            testActivatedAnyJump = true;
            if (s_fc.simJumpFromRing && job.baseRing && s_fc.simJumpRing == job.baseRing) {
                testActivatedBaseRing = true;
            }
        }
    };

    auto checkOrbsOk = [&]() -> bool {
        if (job.down && job.baseFromRing && job.baseRing) {
            bool hit = testActivatedBaseRing || (s_fc.simActivatedOrbs.count(job.baseRing) > 0);
            if (!hit) return false;
        }
        for (auto* reqOrb : job.requiredOrbsNearEvent) {
            bool found = (std::find(orbsActivatedThisRun.begin(), orbsActivatedThisRun.end(), reqOrb) != orbsActivatedThisRun.end()) ||
                         (s_fc.simActivatedOrbs.count(reqOrb) > 0);
            if (!found) return false;
        }
        return true;
    };

    for (int t = job.anchorFrame; t <= job.horizonFrame; ++t) {
        s_fc.simJumpRecorded = false;
        while (cursor < sched.size() && sched[cursor].frame <= t && sched[cursor].subAlpha <= 0.001f) {
            dispatchScheduled(sched[cursor]);
            cursor++;
        }

        if (t == 0) {
            // Tick 0 never steps world physics (matches baseline t==0 exactly)
            continue;
        }

        if (cursor < sched.size() && sched[cursor].frame == t && sched[cursor].subAlpha > 0.001f) {
            float prevA = 0.0f;
            while (cursor < sched.size() && sched[cursor].frame == t) {
                float a = std::clamp(sched[cursor].subAlpha, prevA, 0.999f);
                float partDt = simDt * (a - prevA);
                if (partDt > 1e-5f) {
                    stepSimWorldTick(pl, partDt);
                    for (auto* orb : s_fc.stepActivatedOrbs) orbsActivatedThisRun.push_back(orb);
                    if (s_fc.simReachedEnd) return checkOrbsOk();
                    auto s1 = s_fc.simP1.lock();
                    auto s2 = s_fc.simP2.lock();
                    if (s_fc.simDead || (s1 && s1->m_isDead) || (s_fc.simIsDual && s2 && s2->m_isDead)) {
                        return false;
                    }
                }
                dispatchScheduled(sched[cursor]);
                prevA = a;
                cursor++;
            }
            float remDt = simDt * std::max(0.0f, 1.0f - prevA);
            if (remDt > 1e-5f) {
                stepSimWorldTick(pl, remDt);
                for (auto* orb : s_fc.stepActivatedOrbs) orbsActivatedThisRun.push_back(orb);
            }
        } else {
            stepSimWorldTick(pl, simDt);
            for (auto* orb : s_fc.stepActivatedOrbs) orbsActivatedThisRun.push_back(orb);
        }

        if (s_fc.simJumpRecorded) {
            testActivatedAnyJump = true;
            if (s_fc.simJumpFromRing && job.baseRing && s_fc.simJumpRing == job.baseRing) {
                testActivatedBaseRing = true;
            }
        }

        if (s_fc.simReachedEnd) {
            return checkOrbsOk();
        }

        auto sim1 = s_fc.simP1.lock();
        auto sim2 = s_fc.simP2.lock();
        if (s_fc.simDead || (sim1 && sim1->m_isDead) || (s_fc.simIsDual && sim2 && sim2->m_isDead)) {
            return false;
        }

        // Fast convergence: once target click & release have run and the remaining scheduled inputs
        // are identical to baseline, matching baseline state means the rest of the level matches too.
        if (t >= settleCheckStart && targetPressExecuted && targetReleaseExecuted && sim1 &&
            t >= 0 && static_cast<size_t>(t) < s_fc.baselineTrail.size()) {
            auto const& bp = s_fc.baselineTrail[static_cast<size_t>(t)];
            if (bp.valid) {
                auto holdIt = sim1->m_holdingButtons.find(1);
                bool curHold = (holdIt != sim1->m_holdingButtons.end() && holdIt->second);
                if (curHold == bp.holdingJump &&
                    checkOrbsOk() &&
                    encodePlayerModeMask(sim1.data(), s_fc.simIsDual) == bp.modeMask &&
                    sim1->m_isOnGround == bp.onGround &&
                    std::abs(sim1->getPositionX() - bp.x) < 0.25f &&
                    std::abs(sim1->getPositionY() - bp.y) < 0.25f &&
                    std::abs(static_cast<float>(sim1->m_yVelocity) - bp.yVel) < 0.08f) {
                    return true;
                }
            }
        }
    }

    (void)testActivatedAnyJump;
    if (!checkOrbsOk()) {
        return false;
    }

    if (auto sim1 = s_fc.simP1.lock()) {
        if (encodePlayerModeMask(sim1.data(), s_fc.simIsDual) != job.expectedModeMaskAtHorizon) {
            return false;
        }
        if (std::abs(sim1->getPositionX() - job.expectedXAtHorizon) > 95.0f) {
            return false;
        }
    }

    return true;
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
    if (!pl) {
        showQuickToast("Open a level first to analyze macro", ToastIcon::Warning, 1.0f);
        return;
    }
    auto const& evs = getRuntimeState().replayEvents;
    if (evs.empty()) {
        showQuickToast("Select or load a macro first", ToastIcon::Warning, 1.0f);
        return;
    }
    if (!s_fc.hasStartSnap) {
        onPlayLayerReset(pl);
    }
    if (!s_fc.hasStartSnap) {
        showQuickToast("Level start snapshot not ready", ToastIcon::Error, 1.0f);
        return;
    }
    if (!ensureSimPlayers(pl)) {
        showQuickToast("Level objects not ready for simulation", ToastIcon::Error, 1.0f);
        return;
    }

    if (s_fc.analyzing) {
        cancelAnalysis();
    }
    clearWorldMarkers();
    s_fc.entries.clear();
    s_fc.eventToEntryIdx.clear();
    s_fc.probeJobs.clear();
    s_fc.baselineTrail.clear();
    s_fc.hasCachedData = false;
    s_fc.playbackActive = false;
    s_fc.cachedTotalRaw = 0.0f;
    s_fc.analyzing = true;
    s_fc.progressStep = 1;
    s_fc.currentEventIndex = 0;
    s_fc.activeJobIdx = 0;
    s_fc.baselineTick = 0;
    s_fc.baselineEventCursor = 0;
    s_fc.baselineDead = false;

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
    s_fc.baselineMaxTick = maxF + kMaxHorizonTicks + 4;
    s_fc.baselineTrail.resize(static_cast<size_t>(s_fc.baselineMaxTick + 2));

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

        // Prevent phantom 0.1f spawn clicks from frame <= 0 or orphaned initial releases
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
            job.anchorFrame = std::max(0, job.eventFrame - kMaxProbeShift - 1);

            int nextSameFrame = job.eventFrame + 140;
            if (i + 1 < evs.size()) {
                nextSameFrame = std::max(job.eventFrame, evs[i + 1].frame);
            }
            job.horizonFrame = std::min(s_fc.baselineMaxTick, std::max(job.eventFrame + 110, nextSameFrame + 24));
            job.horizonFrame = std::min(job.horizonFrame, job.eventFrame + kMaxHorizonTicks);

            // Never shift before frame 1
            job.minDeltaAllowed = std::max(job.minDeltaAllowed, 1 - job.eventFrame);

            for (int p = static_cast<int>(i) - 1; p >= 0; --p) {
                if (evs[p].player2 == ev.player2 && evs[p].button == ev.button && evs[p].down != ev.down) {
                    int diff = evs[p].frame - job.eventFrame + 1;
                    job.minDeltaAllowed = std::max(job.minDeltaAllowed, std::min(0, diff));
                    break;
                }
            }
            for (size_t n = i + 1; n < evs.size(); ++n) {
                if (evs[n].player2 == ev.player2 && evs[n].button == ev.button && evs[n].down != ev.down) {
                    if (ev.down) {
                        job.pairedReleaseIdx = static_cast<int>(n);
                        job.pairedReleaseOrigFrame = evs[n].frame;
                    } else {
                        int diff = evs[n].frame - job.eventFrame - 1;
                        job.maxDeltaAllowed = std::min(job.maxDeltaAllowed, std::max(0, diff));
                    }
                    break;
                }
            }
            if (ev.down) {
                for (size_t n = i + 1; n < evs.size(); ++n) {
                    if (evs[n].player2 == ev.player2 && evs[n].button == ev.button && evs[n].down) {
                        int diff = evs[n].frame - job.eventFrame - 2;
                        job.maxDeltaAllowed = std::min(job.maxDeltaAllowed, std::max(0, diff));
                        break;
                    }
                }
            }
        }

        s_fc.probeJobs.push_back(std::move(job));
    }

    {
        SimLiveGuard guard(pl);
        restoreWorldSnap(pl, s_fc.levelStartSnap);
    }
    refreshHudNumbersAndStyle();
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
    s_fc.analyzing = false;
    s_fc.progressStep = 0;
    s_fc.simulating = false;
    s_fc.pendingAnalyzeMacroName.clear();
    restoreSavedRingStates();
}

void clearAnalysis() {
    cancelAnalysis();
    clearWorldMarkers();
    s_fc.entries.clear();
    s_fc.eventToEntryIdx.clear();
    s_fc.probeJobs.clear();
    s_fc.baselineTrail.clear();
    s_fc.hasCachedData = false;
    s_fc.playbackActive = false;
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
    s_fc.entries.clear();
    s_fc.eventToEntryIdx.clear();
    s_fc.hasCachedData = false;
    s_fc.playbackActive = false;
    s_fc.cachedTotalRaw = 0.0f;
    s_fc.activePlaybackName.clear();
    s_fc.analyzedFingerprint = 0;
    s_fc.liveStats = FrameCounterStats{};
    s_fc.triggeredThisRun.clear();
    std::memset(s_fc.hasPressedThisRun, 0, sizeof(s_fc.hasPressedThisRun));
    refreshHudNumbersAndStyle();
}

static void inferSimStateAtX(PlayLayer* pl, PlayerObject* p, float targetX) {
    if (!pl || !p || !pl->m_objects || p->m_isGoingLeft) return;
    float bestSpeedX = -1e9f;
    float bestSpeed = p->m_playerSpeed;
    float bestModeX = -1e9f;
    GameObjectType bestMode = GameObjectType::Modifier;
    float bestSizeX = -1e9f;
    bool bestMini = (p->m_vehicleSize < 0.85f);

    struct GravEv {
        float x;
        int kind; // 0 = normal, 1 = inverse, 2 = toggle
    };
    std::vector<GravEv> gravEvs;

    for (unsigned int i = 0; i < pl->m_objects->count(); ++i) {
        auto* obj = static_cast<GameObject*>(pl->m_objects->objectAtIndex(i));
        if (!obj || reinterpret_cast<std::uintptr_t>(obj) < 0x10000) continue;
        if (obj->m_isGroupDisabled || obj->m_isGroupDisabledTemp || obj->m_shouldDeactivate) continue;
        float ox = obj->getPositionX();
        if (ox > targetX) continue;

        switch (obj->m_objectID) {
            case 200:  if (ox > bestSpeedX) { bestSpeedX = ox; bestSpeed = 0.7f; } break;
            case 201:  if (ox > bestSpeedX) { bestSpeedX = ox; bestSpeed = 0.9f; } break;
            case 202:  if (ox > bestSpeedX) { bestSpeedX = ox; bestSpeed = 1.1f; } break;
            case 203:  if (ox > bestSpeedX) { bestSpeedX = ox; bestSpeed = 1.3f; } break;
            case 1334: if (ox > bestSpeedX) { bestSpeedX = ox; bestSpeed = 1.6f; } break;
            case 99:   if (ox > bestSizeX) { bestSizeX = ox; bestMini = false; } break;
            case 101:  if (ox > bestSizeX) { bestSizeX = ox; bestMini = true; } break;
            default: break;
        }
        switch (obj->m_objectType) {
            case GameObjectType::CubePortal:
            case GameObjectType::ShipPortal:
            case GameObjectType::BallPortal:
            case GameObjectType::UfoPortal:
            case GameObjectType::WavePortal:
            case GameObjectType::RobotPortal:
            case GameObjectType::SpiderPortal:
            case GameObjectType::SwingPortal:
                if (ox > bestModeX) {
                    bestModeX = ox;
                    bestMode = obj->m_objectType;
                }
                break;
            case GameObjectType::RegularSizePortal:
                if (ox > bestSizeX) { bestSizeX = ox; bestMini = false; }
                break;
            case GameObjectType::MiniSizePortal:
                if (ox > bestSizeX) { bestSizeX = ox; bestMini = true; }
                break;
            case GameObjectType::NormalGravityPortal:
                gravEvs.push_back({ox, 0});
                break;
            case GameObjectType::InverseGravityPortal:
                gravEvs.push_back({ox, 1});
                break;
            case GameObjectType::GravityTogglePortal:
                gravEvs.push_back({ox, 2});
                break;
            default:
                break;
        }
    }

    if (bestSpeedX > -1e8f) p->m_playerSpeed = bestSpeed;
    if (bestModeX > -1e8f) {
        p->toggleFlyMode(false, true);
        p->toggleRollMode(false, true);
        p->toggleBirdMode(false, true);
        p->toggleDartMode(false, true);
        p->toggleRobotMode(false, true);
        p->toggleSpiderMode(false, true);
        p->toggleSwingMode(false, true);
        switch (bestMode) {
            case GameObjectType::ShipPortal:   p->toggleFlyMode(true, true); break;
            case GameObjectType::BallPortal:   p->toggleRollMode(true, true); break;
            case GameObjectType::UfoPortal:    p->toggleBirdMode(true, true); break;
            case GameObjectType::WavePortal:   p->toggleDartMode(true, true); break;
            case GameObjectType::RobotPortal:  p->toggleRobotMode(true, true); break;
            case GameObjectType::SpiderPortal: p->toggleSpiderMode(true, true); break;
            case GameObjectType::SwingPortal:  p->toggleSwingMode(true, true); break;
            default: break;
        }
    }
    if (bestSizeX > -1e8f) p->togglePlayerScale(bestMini, true);
    if (!gravEvs.empty()) {
        std::stable_sort(gravEvs.begin(), gravEvs.end(), [](GravEv const& a, GravEv const& b) {
            return a.x < b.x;
        });
        bool upside = s_fc.levelStartSnap.p1.m_isUpsideDown;
        for (auto const& ge : gravEvs) {
            if (ge.kind == 0) upside = false;
            else if (ge.kind == 1) upside = true;
            else upside = !upside;
        }
        p->flipGravity(upside, true);
    }
}

void stepAnalysis() {
    auto* pl = PlayLayer::get();
    if (!pl) {
        if (s_fc.analyzing) cancelAnalysis();
        return;
    }

    if (!s_fc.analyzing) return;

    auto const& evs = getRuntimeState().replayEvents;
    if (!ensureSimPlayers(pl) || evs.empty()) {
        cancelAnalysis();
        return;
    }

    using Clock = std::chrono::steady_clock;
    auto tStart = Clock::now();
    auto elapsedMs = [&]() {
        return std::chrono::duration<double, std::milli>(Clock::now() - tStart).count();
    };

    SimLiveGuard guard(pl);

    float simDt = getEffectiveSimDt(pl);

    if (s_fc.progressStep == 1) {
        auto markDivergeAtTick = [&](int tick) {
            for (auto& j : s_fc.probeJobs) {
                if (!j.forceExcluded && tick > j.eventFrame && tick <= j.horizonFrame) {
                    j.firstDivergeTick = std::min(j.firstDivergeTick, tick);
                }
            }
        };

        while (s_fc.baselineTick <= s_fc.baselineMaxTick) {
            int t = s_fc.baselineTick;

            auto bSim1 = s_fc.simP1.lock();
            auto bSim2 = s_fc.simP2.lock();

            for (auto& job : s_fc.probeJobs) {
                if (!job.forceExcluded && job.anchorFrame == t && !s_fc.baselineDead) {
                    job.anchorSnap = captureWorldSnap(t, pl, bSim1.data(), bSim2.data(), s_fc.simIsDual);
                    job.capturedAnchor = true;
                    job.baselineValid = true;
                }
            }

            // Collect events scheduled on tick t (preserving CBF stepOffset order)
            struct TickEv {
                size_t idx;
                float subAlpha;
                bool down;
                int button;
                bool player2;
            };
            std::vector<TickEv> tickEvents;
            bool resyncedThisTick = false;

            while (s_fc.baselineEventCursor < evs.size() && evs[s_fc.baselineEventCursor].frame <= t) {
                size_t curIdx = s_fc.baselineEventCursor;
                auto const& ev = evs[curIdx];
                bool p2 = ev.player2;
                if (!pl->m_levelSettings || !pl->m_levelSettings->m_twoPlayerMode) {
                    p2 = false;
                }
                if (!p2 && bSim1 && ev.x > 5.0f && !resyncedThisTick && !s_fc.simReachedEnd) {
                    float dx = std::abs(bSim1->getPositionX() - ev.x);
                    float dy = std::abs(bSim1->getPositionY() - ev.y);
                    if (s_fc.baselineDead || dx > 16.0f || dy > 28.0f) {
                        if (s_fc.baselineDead || dx > 20.0f || dy > 36.0f) {
                            markDivergeAtTick(t);
                        }
                        if (s_fc.baselineDead || dx > 24.0f || dy > 42.0f) {
                            inferSimStateAtX(pl, bSim1.data(), ev.x);
                        }
                        cocos2d::CCPoint evPt{ev.x, ev.y};
                        bSim1->setPosition(evPt);
                        bSim1->m_position = evPt;
                        bSim1->m_lastPosition = evPt;
                        bSim1->setRotation(ev.rotation);
                        bSim1->m_yVelocity = ev.yVel;
                        if (std::abs(ev.yVel) < 0.01 && !bSim1->m_isShip && !bSim1->m_isDart && !bSim1->m_isSwing) {
                            bSim1->m_isOnGround = true;
                        }
                        bSim1->m_isDead = false;
                        bSim1->m_isObjectRectDirty = true;
                        hideSimEffects(bSim1.data());
                        s_fc.simDead = false;
                        s_fc.baselineDead = false;
                        resyncedThisTick = true;
                    }
                }
                float sa = (ev.frame == t) ? static_cast<float>(std::clamp(ev.stepOffset, 0.0, 0.999)) : 0.0f;
                tickEvents.push_back({curIdx, sa, ev.down, ev.button, p2});
                s_fc.baselineEventCursor++;
            }

            if (tickEvents.size() > 1) {
                std::stable_sort(tickEvents.begin(), tickEvents.end(), [](TickEv const& a, TickEv const& b) {
                    return a.subAlpha < b.subAlpha;
                });
            }

            for (auto& job : s_fc.probeJobs) {
                if (!job.forceExcluded && job.eventFrame == t && !s_fc.baselineDead) {
                    job.eventSnap = captureWorldSnap(t, pl, bSim1.data(), bSim2.data(), s_fc.simIsDual);
                    job.capturedEvent = true;
                }
            }

            bool hasMidStep = false;
            for (auto const& te : tickEvents) {
                if (te.subAlpha > 0.001f) {
                    hasMidStep = true;
                    break;
                }
            }

            s_fc.simJumpRecorded = false;
            if (t == 0) {
                for (auto const& te : tickEvents) {
                    applySimButton(pl, te.down, te.button, te.player2);
                }
            } else if (!s_fc.baselineDead && !s_fc.simReachedEnd) {
                if (hasMidStep) {
                    float prevA = 0.0f;
                    for (auto const& te : tickEvents) {
                        float a = std::clamp(te.subAlpha, prevA, 0.999f);
                        float partDt = simDt * (a - prevA);
                        if (partDt > 1e-5f && !s_fc.baselineDead && !s_fc.simReachedEnd) {
                            stepSimWorldTick(pl, partDt);
                            bSim1 = s_fc.simP1.lock();
                            if (s_fc.simDead || (bSim1 && bSim1->m_isDead)) {
                                s_fc.baselineDead = true;
                                markDivergeAtTick(t);
                            }
                        }
                        if (!s_fc.baselineDead && !s_fc.simReachedEnd) {
                            applySimButton(pl, te.down, te.button, te.player2);
                        }
                        prevA = a;
                    }
                    float remDt = simDt * std::max(0.0f, 1.0f - prevA);
                    if (remDt > 1e-5f && !s_fc.baselineDead && !s_fc.simReachedEnd) {
                        stepSimWorldTick(pl, remDt);
                        bSim1 = s_fc.simP1.lock();
                        if (s_fc.simDead || (bSim1 && bSim1->m_isDead)) {
                            s_fc.baselineDead = true;
                            markDivergeAtTick(t);
                        }
                    }
                } else {
                    for (auto const& te : tickEvents) {
                        applySimButton(pl, te.down, te.button, te.player2);
                    }
                    stepSimWorldTick(pl, simDt);
                    bSim1 = s_fc.simP1.lock();
                    if (s_fc.simDead || (bSim1 && bSim1->m_isDead)) {
                        s_fc.baselineDead = true;
                        markDivergeAtTick(t);
                    }
                }
            }

            bSim1 = s_fc.simP1.lock();
            if (t >= 0 && static_cast<size_t>(t) < s_fc.baselineTrail.size() && bSim1) {
                auto& bp = s_fc.baselineTrail[static_cast<size_t>(t)];
                bp.x = bSim1->getPositionX();
                bp.y = bSim1->getPositionY();
                bp.yVel = static_cast<float>(bSim1->m_yVelocity);
                bp.modeMask = encodePlayerModeMask(bSim1.data(), s_fc.simIsDual);
                bp.onGround = bSim1->m_isOnGround;
                auto hIt = bSim1->m_holdingButtons.find(1);
                bp.holdingJump = (hIt != bSim1->m_holdingButtons.end() && hIt->second);
                bp.valid = !s_fc.baselineDead;
            }

            for (auto& job : s_fc.probeJobs) {
                if (job.forceExcluded) continue;
                if (t == job.eventFrame && bSim1 && pl->m_levelLength > 0.0f && !s_fc.baselineDead) {
                    job.percentAtEvent = std::clamp(
                        (bSim1->getPositionX() / pl->m_levelLength) * 100.0f,
                        0.0f,
                        100.0f
                    );
                }
                if (job.down && !job.baseActivated && !s_fc.baselineDead &&
                    t >= job.eventFrame && t <= job.eventFrame + 16 && s_fc.simJumpRecorded) {
                    bool matchP1 = (!job.player2 || !s_fc.simIsDual);
                    if (s_fc.simJumpPlayer1 == matchP1) {
                        job.baseActivated = true;
                        job.baseFromRing = s_fc.simJumpFromRing;
                        job.baseRing = s_fc.simJumpRing;
                        job.baseActivationFrame = t;
                    }
                }
                if (std::abs(t - job.eventFrame) <= 3 && !s_fc.baselineDead) {
                    for (auto* orb : s_fc.stepActivatedOrbs) {
                        if (std::find(job.requiredOrbsNearEvent.begin(), job.requiredOrbsNearEvent.end(), orb) == job.requiredOrbsNearEvent.end()) {
                            job.requiredOrbsNearEvent.push_back(orb);
                        }
                    }
                }
                if (t == job.horizonFrame && bSim1 && !s_fc.baselineDead) {
                    job.expectedModeMaskAtHorizon = encodePlayerModeMask(bSim1.data(), s_fc.simIsDual);
                    job.expectedXAtHorizon = bSim1->getPositionX();
                }
            }

            s_fc.baselineTick++;
            if (s_fc.simReachedEnd) {
                break;
            }
            if ((s_fc.baselineTick & 31) == 0 && elapsedMs() >= kStepBudgetMs) {
                return;
            }
        }

        // Resolve valid anchor and horizon spans cleanly (never discard a job just because a downstream section diverged)
        for (auto& job : s_fc.probeJobs) {
            if (job.forceExcluded) continue;
            if (!job.capturedAnchor && job.capturedEvent) {
                job.anchorFrame = job.eventFrame;
                job.anchorSnap = job.eventSnap;
                job.minDeltaAllowed = 0;
                job.capturedAnchor = true;
            }
            job.baselineValid = job.capturedAnchor;
            if (!job.baselineValid) continue;

            int h = std::min(job.horizonFrame, static_cast<int>(s_fc.baselineTrail.size()) - 1);
            if (job.firstDivergeTick <= h) {
                h = job.firstDivergeTick - 1;
            }
            while (h >= job.eventFrame + 4 && !s_fc.baselineTrail[static_cast<size_t>(h)].valid) {
                --h;
            }
            if (h >= job.eventFrame + 4 &&
                static_cast<size_t>(h) < s_fc.baselineTrail.size() &&
                s_fc.baselineTrail[static_cast<size_t>(h)].valid) {
                job.horizonFrame = h;
                job.expectedModeMaskAtHorizon = s_fc.baselineTrail[static_cast<size_t>(h)].modeMask;
                job.expectedXAtHorizon = s_fc.baselineTrail[static_cast<size_t>(h)].x;
            } else {
                job.baselineValid = false;
            }
        }

        s_fc.progressStep = 2;
        s_fc.activeJobIdx = 0;
        s_fc.entries.clear();
        s_fc.entries.reserve(s_fc.probeJobs.size());
        s_fc.eventToEntryIdx.clear();
        return;
    }

    if (s_fc.progressStep == 2) {
        while (s_fc.activeJobIdx < s_fc.probeJobs.size()) {
            ProbeJob activeJob = s_fc.probeJobs[s_fc.activeJobIdx];
            FrameWindowEntry entry;
            entry.eventIndex = activeJob.eventIndex;
            entry.frame = activeJob.eventFrame;
            entry.down = activeJob.down;
            entry.player2 = activeJob.player2;
            entry.percent = activeJob.percentAtEvent;

            bool baseOk = !activeJob.forceExcluded && activeJob.baselineValid && activeJob.eventFrame > 0 &&
                          runShiftedOffsetTest(pl, activeJob, 0, 0.0f, false);
            if (!baseOk && !activeJob.forceExcluded && activeJob.baselineValid && activeJob.eventFrame > 0) {
                int origH = activeJob.horizonFrame;
                constexpr std::array<int, 4> kFallbackOffsets = {48, 24, 12, 6};
                for (int off : kFallbackOffsets) {
                    int shortH = std::min(origH, activeJob.eventFrame + off);
                    if (shortH >= activeJob.eventFrame + 4 &&
                        shortH < static_cast<int>(s_fc.baselineTrail.size()) &&
                        s_fc.baselineTrail[static_cast<size_t>(shortH)].valid) {
                        activeJob.horizonFrame = shortH;
                        activeJob.expectedModeMaskAtHorizon = s_fc.baselineTrail[static_cast<size_t>(shortH)].modeMask;
                        activeJob.expectedXAtHorizon = s_fc.baselineTrail[static_cast<size_t>(shortH)].x;
                        if (runShiftedOffsetTest(pl, activeJob, 0, 0.0f, false)) {
                            baseOk = true;
                            break;
                        }
                    }
                }
            }

            if (!baseOk) {
                entry.earlyFrames = 0;
                entry.lateFrames = 0;
                entry.window = 0;
                entry.windowFloat = 0.0f;
                entry.excluded = true;
            } else {
                int early = 0;
                bool earlyFailed = false;
                for (int d = -1; d >= activeJob.minDeltaAllowed; --d) {
                    if (runShiftedOffsetTest(pl, activeJob, d, 0.0f, false)) {
                        early++;
                    } else {
                        earlyFailed = true;
                        break;
                    }
                }

                int late = 0;
                bool lateFailed = false;
                for (int d = 1; d <= activeJob.maxDeltaAllowed; ++d) {
                    if (runShiftedOffsetTest(pl, activeJob, d, 0.0f, false)) {
                        late++;
                        if (early + late + 1 > kMaxTrackedWindow + 1) {
                            break;
                        }
                    } else {
                        lateFailed = true;
                        break;
                    }
                }

                int intWindow = early + late + 1;
                if ((!earlyFailed && !lateFailed && early >= kMaxProbeShift && late >= kMaxProbeShift) ||
                    intWindow > kMaxTrackedWindow + 1) {
                    entry.earlyFrames = early;
                    entry.lateFrames = late;
                    entry.window = intWindow;
                    entry.windowFloat = static_cast<float>(intWindow);
                    entry.excluded = true;
                } else {
                    float tEarly = -static_cast<float>(early) - 0.5f;
                    if (earlyFailed) {
                        int failTick = -early - 1;
                        float lo = 0.0f;
                        float hi = 1.0f;
                        for (int step = 0; step < kSubframeBinarySteps; ++step) {
                            float mid = 0.5f * (lo + hi);
                            if (runShiftedOffsetTest(pl, activeJob, failTick, mid, true)) {
                                hi = mid;
                            } else {
                                lo = mid;
                            }
                        }
                        tEarly = static_cast<float>(failTick) + hi;
                    }

                    float tLate = static_cast<float>(late) + 0.5f;
                    if (lateFailed) {
                        int passTick = late;
                        float lo = 0.0f;
                        float hi = 1.0f;
                        for (int step = 0; step < kSubframeBinarySteps; ++step) {
                            float mid = 0.5f * (lo + hi);
                            if (runShiftedOffsetTest(pl, activeJob, passTick, mid, true)) {
                                lo = mid;
                            } else {
                                hi = mid;
                            }
                        }
                        tLate = static_cast<float>(passTick) + lo;
                    }

                    float wf = std::max(0.1f, tLate - tEarly);
                    wf = std::round(wf * 10.0f) * 0.1f;
                    if (wf < 0.1f) wf = 0.1f;

                    entry.earlyFrames = early;
                    entry.lateFrames = late;
                    entry.windowFloat = wf;
                    entry.window = std::max(1, static_cast<int>(std::ceil(wf - 1e-4f)));
                    entry.excluded = (wf <= 0.0f || wf > static_cast<float>(kMaxTrackedWindow) + 0.001f);
                }
            }

            s_fc.eventToEntryIdx[entry.eventIndex] = s_fc.entries.size();
            s_fc.entries.push_back(entry);
            s_fc.activeJobIdx++;

            if (elapsedMs() >= kStepBudgetMs) {
                return;
            }
        }

        s_fc.probeJobs.clear();
        s_fc.baselineTrail.clear();
        s_fc.analyzing = false;
        s_fc.progressStep = 0;
        s_fc.analyzedFingerprint = computeMacroFingerprint(pl);

        recomputeRawTotalsForEntries(s_fc.entries, s_fc.cachedTotalRaw);

        s_fc.hasCachedData = true;
        s_fc.playbackActive = true;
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
        refreshHudNumbersAndStyle();

        auto stats = getCachedMacroStats();
        showQuickToast(
            fmt::format("Showcase '{}' ready ({} timings, {:.2f} raw)", outName, stats.analyzedCount, s_fc.cachedTotalRaw),
            ToastIcon::Success,
            1.35f
        );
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

    // 1. Check unsaved session Showcases first
    for (auto const& ss : s_fc.sessionShowcases) {
        if (ss.name == name) {
            auto& rt = getRuntimeState();
            rt.replayEvents = ss.events;
            rt.replayPlaybackCursor = 0;
            rt.replayDirty = false;
            rt.continueAfterPlayback = false;
            if (auto* pl = PlayLayer::get(); pl && pl->m_started && !pl->m_hasCompletedLevel && rt.totalFrames > 0) {
                while (rt.replayPlaybackCursor < rt.replayEvents.size() &&
                       rt.replayEvents[rt.replayPlaybackCursor].frame < rt.totalFrames) {
                    rt.replayPlaybackCursor++;
                }
            }

            s_fc.analyzing = false;
            s_fc.progressStep = 0;
            s_fc.entries = ss.entries;
            recomputeRawTotalsForEntries(s_fc.entries, s_fc.cachedTotalRaw);
            s_fc.eventToEntryIdx.clear();
            for (size_t i = 0; i < s_fc.entries.size(); ++i) {
                s_fc.eventToEntryIdx[s_fc.entries[i].eventIndex] = i;
            }
            s_fc.hasCachedData = true;
            s_fc.playbackActive = armPlay;
            s_fc.activePlaybackName = ss.name;
            s_fc.sourceMacroName = ss.sourceMacro;
            s_fc.analyzedFingerprint = computeMacroFingerprint(PlayLayer::get());
            s_fc.liveStats = FrameCounterStats{};
            s_fc.liveStats.totalShowcaseRaw = s_fc.cachedTotalRaw;
            s_fc.triggeredThisRun.assign(rt.replayEvents.size(), false);
            std::memset(s_fc.hasPressedThisRun, 0, sizeof(s_fc.hasPressedThisRun));

            if (armPlay) {
                Config::get().setInt("replay.state", 2);
                Config::get().setString("replay.filename", s_fc.sourceMacroName);
                Config::get().markDirty();
            }
            refreshHudNumbersAndStyle();
            if (notify) {
                showQuickToast(fmt::format("Loaded showcase '{}'", ss.name), ToastIcon::Success, 0.85f);
            }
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
        std::unordered_map<size_t, size_t> mapIdx;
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
            mapIdx[e.eventIndex] = loadedEntries.size();
            loadedEntries.push_back(e);
        }

        auto& rt = getRuntimeState();
        rt.replayEvents = std::move(loadedEvents);
        rt.replayPlaybackCursor = 0;
        rt.replayDirty = false;
        rt.continueAfterPlayback = false;
        if (auto* pl = PlayLayer::get(); pl && pl->m_started && !pl->m_hasCompletedLevel && rt.totalFrames > 0) {
            while (rt.replayPlaybackCursor < rt.replayEvents.size() &&
                   rt.replayEvents[rt.replayPlaybackCursor].frame < rt.totalFrames) {
                rt.replayPlaybackCursor++;
            }
        }

        s_fc.analyzing = false;
        s_fc.progressStep = 0;
        s_fc.entries = std::move(loadedEntries);
        recomputeRawTotalsForEntries(s_fc.entries, s_fc.cachedTotalRaw);
        s_fc.eventToEntryIdx = std::move(mapIdx);
        s_fc.hasCachedData = true;
        s_fc.playbackActive = armPlay;
        s_fc.activePlaybackName = clean;
        s_fc.sourceMacroName = root.contains("sourceMacro") ? root["sourceMacro"].asString().unwrapOr(clean) : clean;
        s_fc.analyzedFingerprint = computeMacroFingerprint(PlayLayer::get());
        s_fc.liveStats = FrameCounterStats{};
        s_fc.liveStats.totalShowcaseRaw = s_fc.cachedTotalRaw;
        s_fc.triggeredThisRun.assign(rt.replayEvents.size(), false);
        std::memset(s_fc.hasPressedThisRun, 0, sizeof(s_fc.hasPressedThisRun));

        if (armPlay) {
            Config::get().setInt("replay.state", 2);
            Config::get().setString("replay.filename", s_fc.sourceMacroName);
            Config::get().markDirty();
        }

        refreshHudNumbersAndStyle();

        if (notify) {
            showQuickToast(fmt::format("Loaded showcase '{}' ({} inputs)", clean, rt.replayEvents.size()), ToastIcon::Success, 0.85f);
        }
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

void onPlayLayerInit(void* playLayerPtr) {
    auto* pl = static_cast<PlayLayer*>(playLayerPtr);
    cancelAnalysis();
    cleanupSimPlayers();
    s_fc.probeJobs.clear();
    s_fc.baselineTrail.clear();
    if (s_fc.startSnapPlPtr != pl) {
        s_fc.levelStartSnap = WorldSimSnap{};
        s_fc.hasStartSnap = false;
        s_fc.startSnapPlPtr = nullptr;
    }
    clearHudNodes();
    clearWorldMarkers();
    s_fc.isPaused = false;
    s_fc.liveStats = FrameCounterStats{};
    s_fc.triggeredThisRun.clear();
    std::memset(s_fc.hasPressedThisRun, 0, sizeof(s_fc.hasPressedThisRun));

    // Never auto-start a Showcase when entering/re-entering a level!
    stopPlaybackCounter();

    uint64_t lvlId = (pl && pl->m_level) ? static_cast<uint64_t>(pl->m_level->m_levelID.value()) : 0;
    if (s_fc.startSnapLevelId != lvlId) {
        invalidateCache();
        s_fc.startSnapLevelId = lvlId;
    }

    ensureHudBuilt(pl);
    loadSfxSoundsIfNeeded();
}

void onPlayLayerReset(void* playLayerPtr) {
    auto* pl = static_cast<PlayLayer*>(playLayerPtr);
    if (!pl) return;

    clearWorldMarkers();
    s_fc.isPaused = false;
    s_fc.liveStats = FrameCounterStats{};
    s_fc.liveStats.totalShowcaseRaw = s_fc.cachedTotalRaw;
    s_fc.triggeredThisRun.assign(getRuntimeState().replayEvents.size(), false);
    std::memset(s_fc.hasPressedThisRun, 0, sizeof(s_fc.hasPressedThisRun));

    for (int i = 0; i < kBucketCount; ++i) {
        if (auto* glow = s_fc.hudRowGlows[i]) {
            glow->stopAllActions();
            glow->setVisible(false);
        }
        if (auto* lbl = s_fc.hudCountLabels[i]) {
            lbl->stopAllActions();
            lbl->setScale(kHudBaseScale);
            lbl->setColor(kBuckets[i].color);
        }
    }

    if (pl->m_player1) {
        s_fc.levelStartSnap.frame = 0;
        s_fc.levelStartSnap.isDual = pl->m_gameState.m_isDualMode;
        s_fc.levelStartSnap.gameState = SimGameStateBackup::capture(pl->m_gameState);
        s_fc.levelStartSnap.p1 = capturePlayerSnap(pl->m_player1);
        if (pl->m_player2) {
            s_fc.levelStartSnap.p2 = capturePlayerSnap(pl->m_player2);
        }
        s_fc.levelStartSnap.touchedObjects.clear();
        s_fc.levelStartSnap.activatedOrbs.clear();
        s_fc.hasStartSnap = true;
        s_fc.startSnapPlPtr = pl;
    }

    ensureHudBuilt(pl);
    refreshHudNumbersAndStyle();
}

void onPlayLayerQuit(void* playLayerPtr) {
    (void)playLayerPtr;
    cancelAnalysis();
    stopPlaybackCounter();
    s_fc.isPaused = false;
    cleanupSimPlayers();
    s_fc.probeJobs.clear();
    s_fc.baselineTrail.clear();
    s_fc.levelStartSnap = WorldSimSnap{};
    s_fc.hasStartSnap = false;
    s_fc.startSnapPlPtr = nullptr;
    clearHudNodes();
    s_fc.softGlowTex = nullptr;
}

void setPaused(bool paused) {
    s_fc.isPaused = paused;
    refreshHudNumbersAndStyle();
}

void onPlaybackInput(size_t eventIndex, bool isPlayer1) {
    if (!s_fc.hasCachedData || !s_fc.playbackActive) return;

    auto const& cfg = Config::get();
    auto const& evs = getRuntimeState().replayEvents;
    if (eventIndex < evs.size() && evs[eventIndex].frame <= 0) {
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
        // Guard against any phantom orphaned release right at spawn
        return;
    } else {
        s_fc.hasPressedThisRun[pIdx][btn] = false;
    }

    if (!entry.down && !cfg.getBool("frame_counter.include_releases", true)) {
        return;
    }
    float wf = (entry.windowFloat > 0.001f) ? entry.windowFloat : static_cast<float>(entry.window);
    if (entry.excluded || !std::isfinite(wf) || wf <= 0.0f || wf > static_cast<float>(kMaxTrackedWindow) + 0.001f) {
        return;
    }

    if (eventIndex < s_fc.triggeredThisRun.size()) {
        if (s_fc.triggeredThisRun[eventIndex]) return;
        s_fc.triggeredThisRun[eventIndex] = true;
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
        recomputeRawTotalsForEntries(s_fc.entries, s_fc.cachedTotalRaw);
        s_fc.liveStats.totalShowcaseRaw = s_fc.cachedTotalRaw;
        s_fc.liveStats.precisionProgressPct = (s_fc.cachedTotalRaw > 1e-5f)
            ? std::clamp((s_fc.liveStats.rawPrecision / s_fc.cachedTotalRaw) * 100.0f, 0.0f, 100.0f)
            : 0.0f;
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
    playBucketSound(std::clamp(bucketIdx, 0, kBucketCount - 1));
}

bool isSimulating() {
    return s_fc.simulating;
}

bool isSimPlayer(void* playerPtr) {
    auto* p = static_cast<PlayerObject*>(playerPtr);
    if (!s_fc.simulating || !p) return false;
    auto sim1 = s_fc.simP1.lock();
    auto sim2 = s_fc.simP2.lock();
    return (sim1 && p == sim1.data()) || (sim2 && p == sim2.data());
}

void onSimPlayerDestroyed(void* playerPtr) {
    auto* p = static_cast<PlayerObject*>(playerPtr);
    if (!s_fc.simulating || !p) return;
    auto sim1 = s_fc.simP1.lock();
    auto sim2 = s_fc.simP2.lock();
    if ((sim1 && p == sim1.data()) || (sim2 && p == sim2.data())) {
        p->m_isDead = true;
        s_fc.simDead = true;
    }
}

void onSimJumpActivated(void* playerPtr, void* ringPtr) {
    if (!s_fc.simulating || !playerPtr) return;
    auto* p = static_cast<PlayerObject*>(playerPtr);
    auto sim1 = s_fc.simP1.lock();
    auto sim2 = s_fc.simP2.lock();
    bool isP1 = (sim1 && p == sim1.data());
    bool isP2 = (sim2 && p == sim2.data());
    if (!isP1 && !isP2) return;

    auto* ring = static_cast<RingObject*>(ringPtr);
    if (!s_fc.simJumpRecorded) {
        s_fc.simJumpRecorded = true;
        s_fc.simJumpPlayer1 = isP1;
        s_fc.simJumpFromRing = (ring != nullptr);
        s_fc.simJumpRing = ring;
    } else if (ring && s_fc.simJumpPlayer1 == isP1) {
        s_fc.simJumpFromRing = true;
        s_fc.simJumpRing = ring;
    }
    if (ring) {
        markSimObjectActivated(ring);
    }
}

void onSimReachedEnd() {
    if (s_fc.simulating) {
        s_fc.simReachedEnd = true;
    }
}

bool isSimObjectActivated(void* objPtr) {
    auto* obj = static_cast<GameObject*>(objPtr);
    if (!obj) return true;
    return s_fc.simActivatedOrbs.count(obj) > 0;
}

void markSimObjectActivated(void* objPtr) {
    auto* obj = static_cast<GameObject*>(objPtr);
    if (!obj) return;
    if (auto* ring = typeinfo_cast<RingObject*>(obj)) {
        saveAndTrackRingState(ring);
    }
    if (s_fc.simActivatedOrbs.insert(obj).second) {
        s_fc.stepActivatedOrbs.push_back(obj);
    }
}

void filterCollisionObjects(void* bglPtr, void* playerPtr, void* srcVecPtr, int objectCount, void* outVecPtr) {
    auto* bgl = static_cast<GJBaseGameLayer*>(bglPtr);
    auto* player = static_cast<PlayerObject*>(playerPtr);
    auto* src = static_cast<std::vector<GameObject*>*>(srcVecPtr);
    auto* out = static_cast<std::vector<GameObject*>*>(outVecPtr);
    s_fc.stepEffectBackups.clear();
    if (!bgl || !player || !src || !out) return;

    int count = std::clamp(objectCount, 0, static_cast<int>(src->size()));
    out->reserve(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) {
        auto* obj = (*src)[i];
        if (!obj || reinterpret_cast<std::uintptr_t>(obj) < 0x10000) continue;

        bool isRing = isRingObjectType(obj->m_objectType);
        bool isPadOrGs = isPadOrGravityOrSizeObject(obj);
        bool isPortal = isSimPortalType(obj);

        if (isPortal && s_fc.simTouchedObjects.count(obj) > 0) {
            continue;
        }

        if (obj->m_objectType == GameObjectType::Solid ||
            obj->m_objectType == GameObjectType::Hazard ||
            obj->m_objectType == GameObjectType::AnimatedHazard ||
            obj->m_objectType == GameObjectType::Slope ||
            obj->m_objectType == GameObjectType::Breakable ||
            obj->m_objectType == GameObjectType::CollisionObject ||
            isPhysicsModifierBlockId(obj->m_objectID) ||
            isRing ||
            isPadOrGs) {
            if (isRing || isPadOrGs) {
                bool alreadyActivated = (s_fc.simActivatedOrbs.count(obj) > 0);
                if (auto* eff = typeinfo_cast<EffectGameObject*>(obj)) {
                    s_fc.stepEffectBackups.push_back({
                        eff,
                        eff->m_activated,
                        eff->m_activatedByPlayer1,
                        eff->m_activatedByPlayer2,
                        isPortal
                    });
                    eff->m_activated = alreadyActivated;
                    eff->m_activatedByPlayer1 = alreadyActivated;
                    eff->m_activatedByPlayer2 = alreadyActivated;
                }
                if (isRing) {
                    if (auto* ring = typeinfo_cast<RingObject*>(obj)) {
                        saveAndTrackRingState(ring);
                        ring->m_isActivated = alreadyActivated;
                        if (!alreadyActivated) {
                            s_fc.stepCandidateRings.push_back(ring);
                        }
                    }
                }
            }
            out->push_back(obj);
        } else {
            applySimSpecialCollision(bgl, player, obj);
        }
    }
}

void postCollisionCheckObjects(void* bglPtr, void* playerPtr) {
    (void)playerPtr;
    for (auto const& bk : s_fc.stepEffectBackups) {
        if (!bk.obj || reinterpret_cast<std::uintptr_t>(bk.obj) < 0x10000) continue;
        bool nowUsed = bk.obj->m_activated || bk.obj->m_activatedByPlayer1 || bk.obj->m_activatedByPlayer2;
        if (nowUsed) {
            if (bk.isPortal) {
                s_fc.simTouchedObjects.insert(bk.obj);
            }
            markSimObjectActivated(bk.obj);
        }
        bk.obj->m_activated = bk.activated;
        bk.obj->m_activatedByPlayer1 = bk.p1;
        bk.obj->m_activatedByPlayer2 = bk.p2;
    }
    s_fc.stepEffectBackups.clear();
    if (auto* pl = PlayLayer::get(); pl && static_cast<GJBaseGameLayer*>(pl) == bglPtr) {
        pl->m_playerDied = false;
    }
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
        if (s_fc.progressStep == 1) {
            st.currentIndex = s_fc.baselineEventCursor;
            st.statusText = fmt::format("Analyzing baseline ({}/{})", s_fc.baselineTick, std::max(1, s_fc.baselineMaxTick));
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
