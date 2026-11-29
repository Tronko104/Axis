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
#include <deque>
#include <filesystem>
#include <fstream>
#include <map>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

using namespace geode::prelude;
using axis::core::Config;

namespace axis::hacks::frame_counter {

namespace {

// ============================================================================
// Core Simulation Constants (Accuracy-First, Short-Horizon, Zero Checkpoints)
// ============================================================================
constexpr double kDefaultTps = 240.0;
constexpr int kMaxShiftFrames = 12;              // Early [-12..0], Late [0..+12]
constexpr int kSnapLeadTicks = 14;               // Snapshot taken 14 ticks before input
constexpr int kSubFrameSteps = 4;                // 1/16th frame (0.0625f) CBF binary refinement
constexpr int kRingBufferSize = 256;             // Sliding tick snapshot ring (> max lead + horizon)
constexpr int kContinuousMarginTicks = 16;       // Wave/Ship/Swing survival margin past next input
constexpr int kContinuousNearbyCap = 56;         // Threshold for "nearby next input" on Wave/Ship
constexpr int kContinuousMaxHorizon = 72;        // Hard cap (<100) for Wave/Ship/Swing
constexpr int kContinuousFixedHorizon = 48;      // Fixed short horizon when no nearby input
constexpr int kDiscretePressNearbyCap = 64;
constexpr int kDiscretePressMaxHorizon = 80;     // Hard cap (<100) for Cube/Ball/UFO/Robot/Spider press
constexpr int kDiscretePressFixedHorizon = 72;
constexpr int kDiscreteReleaseNearbyCap = 48;
constexpr int kDiscreteReleaseMaxHorizon = 64;   // Hard cap (<100) for discrete release
constexpr int kDiscreteReleaseFixedHorizon = 56;
constexpr int kBaselineTailTicks = 96;           // Clean tail past last input
constexpr double kStepBudgetMs = 14.0;           // Per-frame main-thread work budget
constexpr double kAntiClipWindowSec = 0.100;     // 100 ms polyphonic SFX anti-clipping window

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

constexpr std::array<BucketVisualMeta, kBucketCount> kBuckets = {{
    {"<=12", "<=12f", "9-12f.wav", {217, 102, 255}, 0.50f, 523.25f,  155.0f},
    {"<10",  "<10f",  "9-12f.wav", {123, 123, 255}, 0.56f, 587.33f,  165.0f},
    {"6-8",  "6-8f",  "7-8f.wav",  {56,  182, 255}, 0.62f, 659.25f,  175.0f},
    {"5-6",  "5-6f",  "5-6f.wav",  {64,  240, 255}, 0.68f, 783.99f,  185.0f},
    {"4-5",  "4-5f",  "4f.wav",    {77,  255, 107}, 0.75f, 880.00f,  195.0f},
    {"3-4",  "3-4f",  "3f.wav",    {255, 228, 77},  0.82f, 1046.50f, 210.0f},
    {"2-3",  "2-3f",  "2f.wav",    {255, 160, 51},  0.88f, 1174.66f, 225.0f},
    {"1-2",  "1-2f",  "2f.wav",    {255, 92,  77},  0.94f, 1318.51f, 240.0f},
    {"0-1",  "0-1f",  "1f.wav",    {255, 77,  136}, 1.00f, 1567.98f, 270.0f},
}};

// ============================================================================
// Complete Deterministic Player & Dynamic-World Snapshot Structures
// ============================================================================
struct SinglePlayerSnapshot {
    bool valid = false;

    // Spatial & transform
    cocos2d::CCPoint nodePos{0.f, 0.f};
    cocos2d::CCPoint position{0.f, 0.f};
    cocos2d::CCPoint lastPosition{0.f, 0.f};
    cocos2d::CCPoint lastGroundedPos{0.f, 0.f};
    cocos2d::CCPoint lastPortalPos{0.f, 0.f};
    float rotation = 0.f;
    float rotationX = 0.f;
    float rotationY = 0.f;
    float scaleX = 1.f;
    float scaleY = 1.f;

    // Velocities & physics scalars
    double yVelocity = 0.0;
    double yVelocityBeforeSlope = 0.0;
    double groundYVelocity = 0.0;
    double yVelocityRelated = 0.0;
    double yStart = 0.0;
    double fallSpeed = 0.0;
    float fallStartY = 0.f;
    double platformerXVelocity = 0.0;
    float playerSpeed = 0.9f;
    double speedMultiplier = 1.0;
    double gravity = 0.958199;
    float gravityMod = 1.0f;
    float vehicleSize = 1.0f;
    double accelerationOrSpeed = 0.0;
    bool isAccelerating = false;
    float diagonalYStep = 0.f;

    // Gamemode & orientation flags
    bool isShip = false;
    bool isBird = false;
    bool isBall = false;
    bool isDart = false;
    bool isRobot = false;
    bool isSpider = false;
    bool isSwing = false;
    bool isUpsideDown = false;
    bool isGoingLeft = false;
    bool isSideways = false;
    bool isPlatformer = false;
    bool isOnIce = false;
    bool isLocked = false;
    bool wasTeleported = false;
    bool fixGravityBug = false;
    bool fixRobotJump = false;
    bool enable22Changes = true;
    bool enableImpulseFix = false;

    // Ground & slope physics state
    bool isOnGround = false;
    bool touchingGround = false;
    bool wasTouchingGround = false;
    bool wasCollidingTopOrBottom = false;
    int stateOnGround = 0;
    bool isOnSlope = false;
    bool wasOnSlope = false;
    bool isCollidingWithSlope = false;
    bool isCurrentSlopeTop = false;
    bool slopeIsDownhill = false;
    GameObject* currentSlope = nullptr;
    GameObject* currentSlope2 = nullptr;
    GameObject* currentPotentialSlope = nullptr;
    int collidingWithSlopeId = 0;
    float slopeAngle = 0.f;
    float slopeAngleRadians = 0.f;
    float slopeVelocity = 0.f;
    double currentSlopeYVelocity = 0.0;
    double slopeRotation = 0.0;
    double slopeCenterOffset = 0.0;
    double lastSlopeSnapY = 0.0;
    double lastSlopeSnapOffset = 0.0;
    double slopeStartTime = 0.0;
    double slopeEndTime = 0.0;
    std::unordered_map<int, GameObject*> potentialSlopeMap;

    // Dash state
    bool isDashing = false;
    double dashX = 0.0;
    double dashY = 0.0;
    double dashAngle = 0.0;
    double dashStartTime = 0.0;
    DashRingObject* dashRing = nullptr;

    // Input / hold / buffer / orb / special state
    std::map<int, bool> holdingButtons;
    bool holdingLeft = false;
    bool holdingRight = false;
    bool leftPressedFirst = false;
    bool jumpBuffered = false;
    bool wasJumpBuffered = false;
    unsigned char stateJumpBuffered = 0;
    bool statePreJump = false;
    bool wasRobotJump = false;
    int stateNoAutoJump = 0;
    bool stateRingJump = false;
    bool ringJumpedSincePress = false;
    bool usedRingThisStep = false;
    bool touchedRing = false;
    bool touchedCustomRing = false;
    bool touchedGravityPortal = false;
    bool landedSinceFlip = false;
    bool hasStartedFalling = false;
    bool isRising = false;
    int stateHitHead = 0;
    int stateDartSlide = 0;
    int stateFlipGravity = 0;
    int stateBoostX = 0;
    int stateBoostY = 0;
    int stateScale = 0;
    int stateForce = 0;
    cocos2d::CCPoint stateForceVector{0.f, 0.f};
    std::unordered_set<int> usedRings;
    std::unordered_set<int> touchedRings;
    std::vector<GameObject*> touchingRings;
    GameObject* lastActivatedPortal = nullptr;
    GameObject* lastGroundObject = nullptr;
    GameObject* preLastGroundObject = nullptr;
    GameObject* objectSnappedTo = nullptr;

    // Rotation, hitbox scale & collision timing
    float width = 30.f;
    float height = 30.f;
    float spriteWidthScale = 1.f;
    float spriteHeightScale = 1.f;
    float rotationSpeed = 0.f;
    float rotateSpeed = 0.f;
    bool isRotating = false;
    bool ballSpinning = false;
    float ballRollSpeed = 0.f;
    double totalTime = 0.0;
    double lastJumpTime = 0.0;
    double lastFlipTime = 0.0;
    double lastLandTime = 0.0;
    double lastSpiderFlipTime = 0.0;
    double gameModeChangedTime = 0.0;
    int lastCollisionLeft = -1;
    int lastCollisionRight = -1;
    int lastCollisionBottom = -1;
    int lastCollisionTop = -1;
    int prevCollisionBottom = -1;
    int prevCollisionTop = -1;

    // Extended 2.2091 collision/slope/reverse/force state
    bool noPotentialSlope = false;
    bool slopeResnapped = false;
    bool slopeSlidingMaybeRotated = false;
    double slopeSpeedBonus = 0.0;
    bool lastSlopeSnapAtFarEdge = false;
    bool lastSlopeSnapAtNearEdge = false;
    double collidedTopMinY = 0.0;
    double collidedBottomMaxY = 0.0;
    double collidedLeftMaxX = 0.0;
    double collidedRightMinX = 0.0;
    GameObject* collidedObject = nullptr;
    GameObject* collidingWithLeft = nullptr;
    GameObject* collidingWithRight = nullptr;
    double scaleXRelated2 = 0.0;
    double scaleXRelated3 = 0.0;
    double scaleXRelated4 = 0.0;
    double scaleXRelated5 = 0.0;
    double snapDistance = 0.0;
    bool specialGroundHit = false;
    bool reverseSync = false;
    int reverseCooldown = 0;
    double maybeReverseSpeed = 0.0;
    double reverseSyncStep = 0.0;
    bool touchedPad = false;
    bool disablePlayerSqueeze = false;
    bool hasEverJumped = false;
    bool isSliding = false;
    bool affectedByForces = false;
    bool isOutOfBounds = false;
    int groundObjectMaterial = 0;
    bool brokeBlockSincePress = false;
    std::map<int, bool> touchedForceIds;
    int stateNoWallPush = 0;
    double lastGroundXDeltaTime = 0.0;
    bool decreaseBoostSlide = false;
    bool isBeingSpawnedByDualPortal = false;
    float lastMovedTime = 0.f;
    float playerSpeedAC = 0.f;
};

struct DynObjectState {
    GameObject* obj = nullptr;
    double posX = 0.0;
    double posY = 0.0;
    float rotX = 0.f;
    float rotY = 0.f;
    bool disabled = false;
    bool groupDisabled = false;
    bool groupDisabledTemp = false;
};

struct TickSnapshot {
    int frame = -1;
    bool valid = false;
    float timeWarp = 1.0f;
    bool isDualMode = false;
    float groundY1 = 0.f;
    float groundY2 = 0.f;
    bool hasGround1 = false;
    bool hasGround2 = false;
    float flyCameraY = 0.f;
    float flyCameraTargetY = 0.f;
    bool flyGroundActive = false;
    SinglePlayerSnapshot p1;
    SinglePlayerSnapshot p2;
    std::vector<DynObjectState> dynObjs;
};

struct BaselineEvent {
    int frame = 0;
    double stepOffset = 0.0;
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

    int prevOppFrame = -1;
    int nextOppFrame = -1;
    int nextSamePlayerFrame = -1;
    int nextSamePlayerDownFrame = -1;

    int snapFrame = 0;
    int horizonFrame = 0;
    bool horizonResolved = false;
    bool probed = false;
    bool forceExcluded = false;
    uint16_t modeAtInput = 0;
    float percentAtInput = 0.0f;
};

struct SessionShowcase {
    std::string name;
    std::string sourceMacro;
    std::vector<ReplayInputEvent> events;
    std::vector<FrameWindowEntry> entries;
};

// ============================================================================
// Persistent World-Space Ring Marker Node
// ============================================================================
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

private:
    bool initMarker(float windowFloat, cocos2d::ccColor3B color) {
        if (!CCNode::init()) return false;
        this->setContentSize({0.f, 0.f});
        this->setAnchorPoint({0.5f, 0.5f});

        auto* draw = cocos2d::CCDrawNode::create();
        if (!draw) return false;
        draw->setBlendFunc({GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA});
        this->addChild(draw, 1);

        constexpr int kSegs = 40;
        constexpr float kInnerR = 7.4f;
        constexpr float kOuterR = 12.6f;

        cocos2d::ccColor4F fillCol{color.r / 255.0f, color.g / 255.0f, color.b / 255.0f, 1.0f};
        cocos2d::ccColor4F blackCol{0.0f, 0.0f, 0.0f, 1.0f};
        cocos2d::ccColor4F noBorder{0.0f, 0.0f, 0.0f, 0.0f};

        std::array<cocos2d::CCPoint, kSegs> innerPts{};
        std::array<cocos2d::CCPoint, kSegs> outerPts{};
        std::array<cocos2d::CCPoint, kSegs> outerStroke{};
        std::array<cocos2d::CCPoint, kSegs> innerStroke{};

        for (int i = 0; i < kSegs; ++i) {
            float ang = (2.0f * 3.14159265f * static_cast<float>(i)) / static_cast<float>(kSegs);
            float cs = std::cos(ang);
            float sn = std::sin(ang);
            innerPts[i] = cocos2d::CCPoint{cs * kInnerR, sn * kInnerR};
            outerPts[i] = cocos2d::CCPoint{cs * kOuterR, sn * kOuterR};
            outerStroke[i] = cocos2d::CCPoint{cs * (kOuterR + 0.1f), sn * (kOuterR + 0.1f)};
            innerStroke[i] = cocos2d::CCPoint{cs * (kInnerR - 0.1f), sn * (kInnerR - 0.1f)};
        }

        for (int i = 0; i < kSegs; ++i) {
            int next = (i + 1) % kSegs;
            cocos2d::CCPoint quad[4] = {innerPts[i], outerPts[i], outerPts[next], innerPts[next]};
            draw->drawPolygon(quad, 4, fillCol, 0.0f, noBorder);
        }
        for (int i = 0; i < kSegs; ++i) {
            int next = (i + 1) % kSegs;
            draw->drawSegment(outerStroke[i], outerStroke[next], 1.35f, blackCol);
            draw->drawSegment(innerStroke[i], innerStroke[next], 1.25f, blackCol);
        }

        bool showDecimal = std::abs(windowFloat - std::round(windowFloat)) > 0.08f && windowFloat < 10.0f;
        std::string txt = showDecimal
            ? fmt::format("{:.1f}", std::clamp(windowFloat, 0.1f, static_cast<float>(kMaxTrackedWindow)))
            : fmt::format("{}", std::clamp(static_cast<int>(std::lround(windowFloat)), 1, kMaxTrackedWindow));
        if (auto* lbl = cocos2d::CCLabelBMFont::create(txt.c_str(), "bigFont.fnt")) {
            lbl->setColor(color);
            lbl->setScale(0.46f);
            lbl->setAnchorPoint({1.0f, 0.5f});
            lbl->setPosition({-(kOuterR + 4.5f), 0.0f});
            this->addChild(lbl, 2);
        }
        return true;
    }
};

// ============================================================================
// Runtime Engine State
// ============================================================================
struct EngineState {
    // Lifecycle
    bool analyzing = false;
    bool liveSyncAnalyzing = false;
    bool liveSyncResetting = false;
    bool baselineStarted = false;
    bool baselineSteppingNow = false;
    bool baselineInSecondHalf = false;
    bool allowBaselineButton = false;
    bool baselineDead = false;
    bool baselineReachedEnd = false;
    int baselineDeathTick = -1;
    int baselineFrame = 0;
    int baselineTargetTick = 0;
    int baselineLastInputFrame = 0;
    int baselineStuckBatches = 0;
    double activeTps = kDefaultTps;
    bool useExternalCbf = false;
    bool useVanillaCbs = false;
    bool macroHasSubFrame = false;

    // Audio mute state during analysis
    bool analysisMutedAudio = false;
    bool savedMasterMute = false;

    // Baseline schedule & ring buffer
    std::vector<BaselineEvent> baselineSchedule;
    size_t baselineEventCursor = 0;
    std::array<TickSnapshot, kRingBufferSize> ring{};
    std::unordered_map<GameObject*, DynObjectState> dynTrackBaseline;
    std::vector<GameObject*> dynamicObjects;
    std::unordered_set<GameObject*> dynamicObjectsSet;

    // Shadow PlayerObject probing state (ZERO CheckpointObject!)
    bool shadowSimulating = false;
    bool shadowDead = false;
    int shadowLastDeathObjId = -1;
    float shadowLastDeathX = 0.0f;
    float shadowLastDeathY = 0.0f;
    PlayerObject* shadowP1 = nullptr;
    PlayerObject* shadowP2 = nullptr;
    std::unordered_set<GameObject*> shadowTouchedSpecials;
    std::unordered_set<GameObject*> shadowActivatedOrbs;
    std::vector<std::pair<GameObject*, bool>> shadowSavedOrbActivation;
    std::unordered_set<GameObject*> shadowSavedOrbSet;

    // Probe jobs & results
    std::vector<ProbeJob> jobs;
    size_t nextHorizonCheckIdx = 0;
    size_t nextProbeIdx = 0;
    int probedCount = 0;
    int verifyZeroFailures = 0;
    int verifyZeroDriftWarnings = 0;

    // Cached Showcase & live playback HUD state
    bool hasCachedData = false;
    bool playbackActive = false;
    bool isPaused = false;
    bool pendingShowcaseReset = false;
    uint64_t boundLevelId = 0;
    PlayLayer* boundPlayLayer = nullptr;
    std::string activePlaybackName;
    std::string sourceMacroName;
    std::string pendingAnalyzeMacroName;
    std::vector<SessionShowcase> sessionShowcases;
    std::vector<FrameWindowEntry> entries;
    std::unordered_map<size_t, size_t> eventToEntryIdx;
    float cachedTotalRaw = 0.0f;
    FrameCounterStats liveStats;
    std::vector<bool> triggeredThisRun;

    // HUD Cocos2d nodes
    cocos2d::CCNode* hudContainer = nullptr;
    cocos2d::CCNode* bottomRightContainer = nullptr;
    cocos2d::CCNode* topCenterContainer = nullptr;
    std::array<cocos2d::CCLabelBMFont*, kBucketCount> hudCountLabels{};
    std::array<cocos2d::CCSprite*, kBucketCount> hudRowGlows{};
    cocos2d::CCLabelBMFont* hudMsLabel = nullptr;
    cocos2d::CCLabelBMFont* hudHzLabel = nullptr;
    cocos2d::CCLabelBMFont* hudPctLabel = nullptr;
    cocos2d::CCLabelBMFont* hudRawLabel = nullptr;
    cocos2d::CCLabelBMFont* hudLevelPctLabel = nullptr;
    cocos2d::CCNode* analyzingBanner = nullptr;
    cocos2d::CCLabelBMFont* analyzingLabel = nullptr;
    cocos2d::CCSprite* analyzingBarFill = nullptr;
    Ref<cocos2d::CCTexture2D> softGlowTex;
    std::vector<WeakRef<cocos2d::CCNode>> worldMarkers;
    cocos2d::CCPoint lastMarkerPos{-99999.f, -99999.f};
    int markerOverlapStack = 0;

    // Procedural / WAV Bell SFX
    bool sfxLoaded = false;
    std::array<FMOD::Sound*, kBucketCount> sfxSounds{};
    std::vector<FMOD::Channel*> activeSfxChannels;
    std::deque<double> recentSfxTimes;
};

EngineState s_fc;

// ============================================================================
// Utility & Persistence Helpers
// ============================================================================
static std::filesystem::path getPlaybacksDir() {
    auto dir = std::filesystem::path(Mod::get()->getSaveDir().native()) / "frame_showcases";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir;
}

static std::filesystem::path getUserSfxDir() {
    auto dir = std::filesystem::path(Mod::get()->getSaveDir().native()) / "frame_counter_sfx";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir;
}

static std::string sanitizeFilename(std::string const& raw) {
    std::string out;
    out.reserve(raw.size());
    for (unsigned char c : raw) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '_' || c == '-' || c == ' ' || c == '(' || c == ')') {
            out.push_back(static_cast<char>(c));
        } else if (c == '.' || c == '/' || c == '\\') {
            out.push_back('_');
        }
    }
    while (!out.empty() && out.front() == ' ') out.erase(out.begin());
    while (!out.empty() && out.back() == ' ') out.pop_back();
    if (out.empty()) out = "showcase";
    if (out.size() > 64) out.resize(64);
    return out;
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

static bool isPauseLayerOpen() {
    auto* scene = cocos2d::CCDirector::sharedDirector()->getRunningScene();
    if (!scene) return false;
    if (scene->getChildByType<PauseLayer>(0) != nullptr) return true;
    auto* children = scene->getChildren();
    if (!children) return false;
    for (unsigned int i = 0; i < children->count(); ++i) {
        if (typeinfo_cast<PauseLayer*>(children->objectAtIndex(i)) != nullptr) {
            return true;
        }
    }
    return false;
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

static float computeRawContribution(float windowFloat) {
    if (!std::isfinite(windowFloat) || windowFloat <= 0.0f ||
        windowFloat > static_cast<float>(kMaxTrackedWindow) + 0.001f) {
        return 0.0f;
    }
    double w = static_cast<double>(std::clamp(windowFloat, 0.05f, static_cast<float>(kMaxTrackedWindow)));
    double wEff = 0.35 + 0.65 * w;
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

// ============================================================================
// Audio Mute Guard & Bell SFX System
// ============================================================================
static void syncAnalysisMuteState(bool active) {
    auto* fmod = FMODAudioEngine::sharedEngine();
    if (!fmod || !fmod->m_system) return;
    FMOD::ChannelGroup* masterGroup = nullptr;
    if (fmod->m_system->getMasterChannelGroup(&masterGroup) != FMOD_OK || !masterGroup) return;

    if (active) {
        if (!s_fc.analysisMutedAudio) {
            bool curMute = false;
            s_fc.savedMasterMute = (masterGroup->getMute(&curMute) == FMOD_OK) ? curMute : false;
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

static void stopActiveBellSfx() {
    for (auto* ch : s_fc.activeSfxChannels) {
        if (ch) {
            bool playing = false;
            if (ch->isPlaying(&playing) == FMOD_OK && playing) {
                ch->stop();
            }
        }
    }
    s_fc.activeSfxChannels.clear();
    s_fc.recentSfxTimes.clear();
}

static void unloadSfxSounds() {
    stopActiveBellSfx();
    for (auto& snd : s_fc.sfxSounds) {
        if (snd) {
            snd->release();
            snd = nullptr;
        }
    }
    s_fc.sfxLoaded = false;
}

static FMOD::Sound* createProceduralBellSound(FMOD::System* sys, float freqHz, float decayMs) {
    if (!sys) return nullptr;
    constexpr int kRate = 44100;
    int samples = std::clamp(static_cast<int>((decayMs / 1000.0f) * kRate), 2048, kRate);
    std::vector<int16_t> pcm(static_cast<size_t>(samples));
    double tau = std::max(0.025, static_cast<double>(decayMs) / 3600.0);
    for (int i = 0; i < samples; ++i) {
        double t = static_cast<double>(i) / kRate;
        double attack = std::min(1.0, t / 0.0025);
        double env = attack * std::exp(-t / tau);
        double env2 = attack * std::exp(-t / (tau * 0.42));
        double w1 = std::sin(2.0 * 3.141592653589793 * freqHz * t);
        double w2 = std::sin(2.0 * 3.141592653589793 * (freqHz * 2.0) * t);
        double w3 = std::sin(2.0 * 3.141592653589793 * (freqHz * 3.0) * t);
        double s = 0.62 * w1 * env + 0.24 * w2 * env2 + 0.09 * w3 * env2;
        pcm[static_cast<size_t>(i)] = static_cast<int16_t>(std::clamp(s, -0.95, 0.95) * 32000.0);
    }

    FMOD_CREATESOUNDEXINFO ex{};
    ex.cbsize = sizeof(ex);
    ex.length = static_cast<unsigned int>(pcm.size() * sizeof(int16_t));
    ex.numchannels = 1;
    ex.defaultfrequency = kRate;
    ex.format = FMOD_SOUND_FORMAT_PCM16;

    FMOD::Sound* sound = nullptr;
    FMOD_MODE mode = FMOD_OPENMEMORY | FMOD_OPENRAW | FMOD_CREATESAMPLE | FMOD_LOOP_OFF;
    if (sys->createSound(reinterpret_cast<const char*>(pcm.data()), mode, &ex, &sound) != FMOD_OK) {
        return nullptr;
    }
    return sound;
}

static void loadSfxSoundsIfNeeded() {
    if (s_fc.sfxLoaded) return;
    auto* fmod = FMODAudioEngine::sharedEngine();
    if (!fmod || !fmod->m_system) return;

    auto userDir = getUserSfxDir();
    auto resDir = std::filesystem::path(Mod::get()->getResourcesDir().native());
    std::error_code ec;

    for (int i = 0; i < kBucketCount; ++i) {
        FMOD::Sound* snd = nullptr;
        std::array<std::filesystem::path, 3> candidates = {
            userDir / kBuckets[i].wavName,
            resDir / kBuckets[i].wavName,
            resDir / "sfx" / kBuckets[i].wavName
        };
        for (auto const& cand : candidates) {
            if (std::filesystem::exists(cand, ec)) {
                std::string pStr = cand.string();
                if (fmod->m_system->createSound(pStr.c_str(), FMOD_CREATESAMPLE | FMOD_LOOP_OFF, nullptr, &snd) == FMOD_OK && snd) {
                    break;
                }
                snd = nullptr;
            }
        }
        if (!snd) {
            snd = createProceduralBellSound(fmod->m_system, kBuckets[i].fallbackFreqHz, kBuckets[i].fallbackDecayMs);
        }
        s_fc.sfxSounds[i] = snd;
    }
    s_fc.sfxLoaded = true;
}

static void playBucketSound(int bucketIdx) {
    if (bucketIdx < 0 || bucketIdx >= kBucketCount) return;
    auto& cfg = Config::get();
    if (!cfg.getBool("frame_counter.sfx_enabled", true)) return;
    float masterVol = std::clamp(cfg.getFloat("frame_counter.sfx_volume", 0.85f), 0.0f, 1.0f);
    if (masterVol <= 0.001f) return;

    loadSfxSoundsIfNeeded();
    auto* fmod = FMODAudioEngine::sharedEngine();
    if (!fmod || !fmod->m_system || !s_fc.sfxSounds[bucketIdx]) return;

    using Clock = std::chrono::steady_clock;
    double nowSec = std::chrono::duration<double>(Clock::now().time_since_epoch()).count();
    while (!s_fc.recentSfxTimes.empty() && (nowSec - s_fc.recentSfxTimes.front()) > kAntiClipWindowSec) {
        s_fc.recentSfxTimes.pop_front();
    }
    int density = static_cast<int>(s_fc.recentSfxTimes.size());
    s_fc.recentSfxTimes.push_back(nowSec);

    float polyAtten = 1.0f / std::sqrt(1.0f + 0.55f * static_cast<float>(density));
    float vol = std::clamp(masterVol * kBuckets[bucketIdx].baseSfxVol * polyAtten, 0.0f, 1.0f);

    // Prune finished channels
    s_fc.activeSfxChannels.erase(
        std::remove_if(s_fc.activeSfxChannels.begin(), s_fc.activeSfxChannels.end(), [](FMOD::Channel* ch) {
            if (!ch) return true;
            bool playing = false;
            return (ch->isPlaying(&playing) != FMOD_OK || !playing);
        }),
        s_fc.activeSfxChannels.end()
    );

    FMOD::Channel* ch = nullptr;
    if (fmod->m_system->playSound(s_fc.sfxSounds[bucketIdx], nullptr, true, &ch) == FMOD_OK && ch) {
        ch->setVolume(vol);
        ch->setPaused(false);
        s_fc.activeSfxChannels.push_back(ch);
    }
}

// ============================================================================
// Complete PlayerPhysicsSnapshot Capture & Restore (ZERO CheckpointObject)
// ============================================================================
static void hideShadowPlayerEffects(PlayerObject* p) {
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

static void captureSinglePlayer(SinglePlayerSnapshot& dst, PlayerObject* src) {
    dst = SinglePlayerSnapshot{};
    if (!src) return;
    dst.valid = true;

    dst.nodePos = src->getPosition();
    dst.position = src->m_position;
    dst.lastPosition = src->m_lastPosition;
    dst.lastGroundedPos = src->m_lastGroundedPos;
    dst.lastPortalPos = src->m_lastPortalPos;
    dst.rotation = src->getRotation();
    dst.rotationX = src->getRotationX();
    dst.rotationY = src->getRotationY();
    dst.scaleX = src->getScaleX();
    dst.scaleY = src->getScaleY();

    dst.yVelocity = src->m_yVelocity;
    dst.yVelocityBeforeSlope = src->m_yVelocityBeforeSlope;
    dst.groundYVelocity = src->m_groundYVelocity;
    dst.yVelocityRelated = src->m_yVelocityRelated;
    dst.yStart = src->m_yStart;
    dst.fallSpeed = src->m_fallSpeed;
    dst.fallStartY = src->m_fallStartY;
    dst.platformerXVelocity = src->m_platformerXVelocity;
    dst.playerSpeed = src->m_playerSpeed;
    dst.speedMultiplier = src->m_speedMultiplier;
    dst.gravity = src->m_gravity;
    dst.gravityMod = src->m_gravityMod;
    dst.vehicleSize = src->m_vehicleSize;
    dst.accelerationOrSpeed = src->m_accelerationOrSpeed;
    dst.isAccelerating = src->m_isAccelerating;
    dst.diagonalYStep = src->m_diagonalYStep;

    dst.isShip = src->m_isShip;
    dst.isBird = src->m_isBird;
    dst.isBall = src->m_isBall;
    dst.isDart = src->m_isDart;
    dst.isRobot = src->m_isRobot;
    dst.isSpider = src->m_isSpider;
    dst.isSwing = src->m_isSwing;
    dst.isUpsideDown = src->m_isUpsideDown;
    dst.isGoingLeft = src->m_isGoingLeft;
    dst.isSideways = src->m_isSideways;
    dst.isPlatformer = src->m_isPlatformer;
    dst.isOnIce = src->m_isOnIce;
    dst.isLocked = src->m_isLocked;
    dst.wasTeleported = src->m_wasTeleported;
    dst.fixGravityBug = src->m_fixGravityBug;
    dst.fixRobotJump = src->m_fixRobotJump;
    dst.enable22Changes = src->m_enable22Changes;
    dst.enableImpulseFix = src->m_enableImpulseFix;

    dst.isOnGround = src->m_isOnGround;
    dst.touchingGround = src->m_touchingGround;
    dst.wasTouchingGround = src->m_wasTouchingGround;
    dst.wasCollidingTopOrBottom = src->m_wasCollidingTopOrBottom;
    dst.stateOnGround = src->m_stateOnGround;
    dst.isOnSlope = src->m_isOnSlope;
    dst.wasOnSlope = src->m_wasOnSlope;
    dst.isCollidingWithSlope = src->m_isCollidingWithSlope;
    dst.isCurrentSlopeTop = src->m_isCurrentSlopeTop;
    dst.slopeIsDownhill = src->m_slopeIsDownhill;
    dst.currentSlope = src->m_currentSlope;
    dst.currentSlope2 = src->m_currentSlope2;
    dst.currentPotentialSlope = src->m_currentPotentialSlope;
    dst.collidingWithSlopeId = src->m_collidingWithSlopeId;
    dst.slopeAngle = src->m_slopeAngle;
    dst.slopeAngleRadians = src->m_slopeAngleRadians;
    dst.slopeVelocity = src->m_slopeVelocity;
    dst.currentSlopeYVelocity = src->m_currentSlopeYVelocity;
    dst.slopeRotation = src->m_slopeRotation;
    dst.slopeCenterOffset = src->m_slopeCenterOffset;
    dst.lastSlopeSnapY = src->m_lastSlopeSnapY;
    dst.lastSlopeSnapOffset = src->m_lastSlopeSnapOffset;
    dst.slopeStartTime = src->m_slopeStartTime;
    dst.slopeEndTime = src->m_slopeEndTime;
    dst.potentialSlopeMap = src->m_potentialSlopeMap;

    dst.isDashing = src->m_isDashing;
    dst.dashX = src->m_dashX;
    dst.dashY = src->m_dashY;
    dst.dashAngle = src->m_dashAngle;
    dst.dashStartTime = src->m_dashStartTime;
    dst.dashRing = src->m_dashRing;

    dst.holdingButtons = src->m_holdingButtons;
    dst.holdingLeft = src->m_holdingLeft;
    dst.holdingRight = src->m_holdingRight;
    dst.leftPressedFirst = src->m_leftPressedFirst;
    dst.jumpBuffered = src->m_jumpBuffered;
    dst.wasJumpBuffered = src->m_wasJumpBuffered;
    dst.stateJumpBuffered = src->m_stateJumpBuffered;
    dst.statePreJump = src->m_statePreJump;
    dst.wasRobotJump = src->m_wasRobotJump;
    dst.stateNoAutoJump = src->m_stateNoAutoJump;
    dst.stateRingJump = src->m_stateRingJump;
    dst.ringJumpedSincePress = src->m_ringJumpedSincePress;
    dst.usedRingThisStep = src->m_usedRingThisStep;
    dst.touchedRing = src->m_touchedRing;
    dst.touchedCustomRing = src->m_touchedCustomRing;
    dst.touchedGravityPortal = src->m_touchedGravityPortal;
    dst.landedSinceFlip = src->m_landedSinceFlip;
    dst.hasStartedFalling = src->m_hasStartedFalling;
    dst.isRising = src->m_isRising;
    dst.stateHitHead = src->m_stateHitHead;
    dst.stateDartSlide = src->m_stateDartSlide;
    dst.stateFlipGravity = src->m_stateFlipGravity;
    dst.stateBoostX = src->m_stateBoostX;
    dst.stateBoostY = src->m_stateBoostY;
    dst.stateScale = src->m_stateScale;
    dst.stateForce = src->m_stateForce;
    dst.stateForceVector = src->m_stateForceVector;
    dst.usedRings = src->m_usedRings;
    dst.touchedRings = src->m_touchedRings;
    dst.touchingRings.clear();
    if (src->m_touchingRings) {
        unsigned int n = src->m_touchingRings->count();
        dst.touchingRings.reserve(n);
        for (unsigned int i = 0; i < n; ++i) {
            if (auto* g = typeinfo_cast<GameObject*>(src->m_touchingRings->objectAtIndex(i))) {
                dst.touchingRings.push_back(g);
            }
        }
    }
    dst.lastActivatedPortal = src->m_lastActivatedPortal;
    dst.lastGroundObject = src->m_lastGroundObject;
    dst.preLastGroundObject = src->m_preLastGroundObject;
    dst.objectSnappedTo = src->m_objectSnappedTo;

    dst.width = src->m_width;
    dst.height = src->m_height;
    dst.spriteWidthScale = src->m_spriteWidthScale;
    dst.spriteHeightScale = src->m_spriteHeightScale;
    dst.rotationSpeed = src->m_rotationSpeed;
    dst.rotateSpeed = src->m_rotateSpeed;
    dst.isRotating = src->m_isRotating;
    dst.ballSpinning = src->m_ballSpinning;
    dst.ballRollSpeed = src->m_ballRollSpeed;
    dst.totalTime = src->m_totalTime;
    dst.lastJumpTime = src->m_lastJumpTime;
    dst.lastFlipTime = src->m_lastFlipTime;
    dst.lastLandTime = src->m_lastLandTime;
    dst.lastSpiderFlipTime = src->m_lastSpiderFlipTime;
    dst.gameModeChangedTime = src->m_gameModeChangedTime;
    dst.lastCollisionLeft = src->m_lastCollisionLeft;
    dst.lastCollisionRight = src->m_lastCollisionRight;
    dst.lastCollisionBottom = src->m_lastCollisionBottom;
    dst.lastCollisionTop = src->m_lastCollisionTop;
    dst.prevCollisionBottom = src->m_prevCollisionBottom;
    dst.prevCollisionTop = src->m_prevCollisionTop;

    dst.noPotentialSlope = src->m_noPotentialSlope;
    dst.slopeResnapped = src->m_slopeResnapped;
    dst.slopeSlidingMaybeRotated = src->m_slopeSlidingMaybeRotated;
    dst.slopeSpeedBonus = src->m_slopeSpeedBonus;
    dst.lastSlopeSnapAtFarEdge = src->m_lastSlopeSnapAtFarEdge;
    dst.lastSlopeSnapAtNearEdge = src->m_lastSlopeSnapAtNearEdge;
    dst.collidedTopMinY = src->m_collidedTopMinY;
    dst.collidedBottomMaxY = src->m_collidedBottomMaxY;
    dst.collidedLeftMaxX = src->m_collidedLeftMaxX;
    dst.collidedRightMinX = src->m_collidedRightMinX;
    dst.collidedObject = src->m_collidedObject;
    dst.collidingWithLeft = src->m_collidingWithLeft;
    dst.collidingWithRight = src->m_collidingWithRight;
    dst.scaleXRelated2 = src->m_scaleXRelated2;
    dst.scaleXRelated3 = src->m_scaleXRelated3;
    dst.scaleXRelated4 = src->m_scaleXRelated4;
    dst.scaleXRelated5 = src->m_scaleXRelated5;
    dst.snapDistance = src->m_snapDistance;
    dst.specialGroundHit = src->m_specialGroundHit;
    dst.reverseSync = src->m_reverseSync;
    dst.reverseCooldown = src->m_reverseCooldown;
    dst.maybeReverseSpeed = src->m_maybeReverseSpeed;
    dst.reverseSyncStep = src->m_reverseSyncStep;
    dst.touchedPad = src->m_touchedPad;
    dst.disablePlayerSqueeze = src->m_disablePlayerSqueeze;
    dst.hasEverJumped = src->m_hasEverJumped;
    dst.isSliding = src->m_isSliding;
    dst.affectedByForces = src->m_affectedByForces;
    dst.isOutOfBounds = src->m_isOutOfBounds;
    dst.groundObjectMaterial = src->m_groundObjectMaterial;
    dst.brokeBlockSincePress = src->m_brokeBlockSincePress;
    dst.touchedForceIds = src->m_touchedForceIds;
    dst.stateNoWallPush = src->m_stateNoWallPush;
    dst.lastGroundXDeltaTime = src->m_lastGroundXDeltaTime;
    dst.decreaseBoostSlide = src->m_decreaseBoostSlide;
    dst.isBeingSpawnedByDualPortal = src->m_isBeingSpawnedByDualPortal;
    dst.lastMovedTime = src->m_lastMovedTime;
    dst.playerSpeedAC = src->m_playerSpeedAC;
}

static void restoreSinglePlayer(PlayerObject* dst, SinglePlayerSnapshot const& src) {
    if (!dst || !src.valid) return;

    dst->setPosition(src.nodePos);
    dst->setRotation(src.rotation);
    dst->setRotationX(src.rotationX);
    dst->setRotationY(src.rotationY);
    dst->setScaleX(src.scaleX);
    dst->setScaleY(src.scaleY);

    dst->m_position = src.position;
    dst->m_lastPosition = src.lastPosition;
    dst->m_lastGroundedPos = src.lastGroundedPos;
    dst->m_lastPortalPos = src.lastPortalPos;

    dst->m_yVelocity = src.yVelocity;
    dst->m_yVelocityBeforeSlope = src.yVelocityBeforeSlope;
    dst->m_groundYVelocity = src.groundYVelocity;
    dst->m_yVelocityRelated = src.yVelocityRelated;
    dst->m_yStart = src.yStart;
    dst->m_fallSpeed = src.fallSpeed;
    dst->m_fallStartY = src.fallStartY;
    dst->m_platformerXVelocity = src.platformerXVelocity;
    dst->m_playerSpeed = src.playerSpeed;
    dst->m_speedMultiplier = src.speedMultiplier;
    dst->m_gravity = src.gravity;
    dst->m_gravityMod = src.gravityMod;
    dst->m_vehicleSize = src.vehicleSize;
    dst->m_accelerationOrSpeed = src.accelerationOrSpeed;
    dst->m_isAccelerating = src.isAccelerating;
    dst->m_diagonalYStep = src.diagonalYStep;

    dst->m_isShip = src.isShip;
    dst->m_isBird = src.isBird;
    dst->m_isBall = src.isBall;
    dst->m_isDart = src.isDart;
    dst->m_isRobot = src.isRobot;
    dst->m_isSpider = src.isSpider;
    dst->m_isSwing = src.isSwing;
    dst->m_isUpsideDown = src.isUpsideDown;
    dst->m_isGoingLeft = src.isGoingLeft;
    dst->m_isSideways = src.isSideways;
    dst->m_isPlatformer = src.isPlatformer;
    dst->m_isOnIce = src.isOnIce;
    dst->m_isLocked = src.isLocked;
    dst->m_wasTeleported = src.wasTeleported;
    dst->m_fixGravityBug = src.fixGravityBug;
    dst->m_fixRobotJump = src.fixRobotJump;
    dst->m_enable22Changes = src.enable22Changes;
    dst->m_enableImpulseFix = src.enableImpulseFix;

    dst->m_isOnGround = src.isOnGround;
    dst->m_touchingGround = src.touchingGround;
    dst->m_wasTouchingGround = src.wasTouchingGround;
    dst->m_wasCollidingTopOrBottom = src.wasCollidingTopOrBottom;
    dst->m_stateOnGround = src.stateOnGround;
    dst->m_isOnSlope = src.isOnSlope;
    dst->m_wasOnSlope = src.wasOnSlope;
    dst->m_isCollidingWithSlope = src.isCollidingWithSlope;
    dst->m_isCurrentSlopeTop = src.isCurrentSlopeTop;
    dst->m_slopeIsDownhill = src.slopeIsDownhill;
    dst->m_currentSlope = src.currentSlope;
    dst->m_currentSlope2 = src.currentSlope2;
    dst->m_currentPotentialSlope = src.currentPotentialSlope;
    dst->m_collidingWithSlopeId = src.collidingWithSlopeId;
    dst->m_slopeAngle = src.slopeAngle;
    dst->m_slopeAngleRadians = src.slopeAngleRadians;
    dst->m_slopeVelocity = src.slopeVelocity;
    dst->m_currentSlopeYVelocity = src.currentSlopeYVelocity;
    dst->m_slopeRotation = src.slopeRotation;
    dst->m_slopeCenterOffset = src.slopeCenterOffset;
    dst->m_lastSlopeSnapY = src.lastSlopeSnapY;
    dst->m_lastSlopeSnapOffset = src.lastSlopeSnapOffset;
    dst->m_slopeStartTime = src.slopeStartTime;
    dst->m_slopeEndTime = src.slopeEndTime;
    dst->m_potentialSlopeMap = src.potentialSlopeMap;

    dst->m_isDashing = src.isDashing;
    dst->m_dashX = src.dashX;
    dst->m_dashY = src.dashY;
    dst->m_dashAngle = src.dashAngle;
    dst->m_dashStartTime = src.dashStartTime;
    dst->m_dashRing = src.dashRing;

    dst->m_holdingButtons = src.holdingButtons;
    dst->m_holdingLeft = src.holdingLeft;
    dst->m_holdingRight = src.holdingRight;
    dst->m_leftPressedFirst = src.leftPressedFirst;
    dst->m_jumpBuffered = src.jumpBuffered;
    dst->m_wasJumpBuffered = src.wasJumpBuffered;
    dst->m_stateJumpBuffered = src.stateJumpBuffered;
    dst->m_statePreJump = src.statePreJump;
    dst->m_wasRobotJump = src.wasRobotJump;
    dst->m_stateNoAutoJump = src.stateNoAutoJump;
    dst->m_stateRingJump = src.stateRingJump;
    dst->m_ringJumpedSincePress = src.ringJumpedSincePress;
    dst->m_usedRingThisStep = src.usedRingThisStep;
    dst->m_touchedRing = src.touchedRing;
    dst->m_touchedCustomRing = src.touchedCustomRing;
    dst->m_touchedGravityPortal = src.touchedGravityPortal;
    dst->m_landedSinceFlip = src.landedSinceFlip;
    dst->m_hasStartedFalling = src.hasStartedFalling;
    dst->m_isRising = src.isRising;
    dst->m_stateHitHead = src.stateHitHead;
    dst->m_stateDartSlide = src.stateDartSlide;
    dst->m_stateFlipGravity = src.stateFlipGravity;
    dst->m_stateBoostX = src.stateBoostX;
    dst->m_stateBoostY = src.stateBoostY;
    dst->m_stateScale = src.stateScale;
    dst->m_stateForce = src.stateForce;
    dst->m_stateForceVector = src.stateForceVector;
    dst->m_usedRings = src.usedRings;
    dst->m_touchedRings = src.touchedRings;
    if (dst->m_touchingRings) {
        dst->m_touchingRings->removeAllObjects();
        for (auto* g : src.touchingRings) {
            if (g) dst->m_touchingRings->addObject(g);
        }
    }
    dst->m_lastActivatedPortal = src.lastActivatedPortal;
    dst->m_lastGroundObject = src.lastGroundObject;
    dst->m_preLastGroundObject = src.preLastGroundObject;
    dst->m_objectSnappedTo = src.objectSnappedTo;

    dst->m_width = src.width;
    dst->m_height = src.height;
    dst->m_spriteWidthScale = src.spriteWidthScale;
    dst->m_spriteHeightScale = src.spriteHeightScale;
    dst->m_rotationSpeed = src.rotationSpeed;
    dst->m_rotateSpeed = src.rotateSpeed;
    dst->m_isRotating = src.isRotating;
    dst->m_ballSpinning = src.ballSpinning;
    dst->m_ballRollSpeed = src.ballRollSpeed;
    dst->m_totalTime = src.totalTime;
    dst->m_lastJumpTime = src.lastJumpTime;
    dst->m_lastFlipTime = src.lastFlipTime;
    dst->m_lastLandTime = src.lastLandTime;
    dst->m_lastSpiderFlipTime = src.lastSpiderFlipTime;
    dst->m_gameModeChangedTime = src.gameModeChangedTime;
    dst->m_lastCollisionLeft = src.lastCollisionLeft;
    dst->m_lastCollisionRight = src.lastCollisionRight;
    dst->m_lastCollisionBottom = src.lastCollisionBottom;
    dst->m_lastCollisionTop = src.lastCollisionTop;
    dst->m_prevCollisionBottom = src.prevCollisionBottom;
    dst->m_prevCollisionTop = src.prevCollisionTop;

    dst->m_noPotentialSlope = src.noPotentialSlope;
    dst->m_slopeResnapped = src.slopeResnapped;
    dst->m_slopeSlidingMaybeRotated = src.slopeSlidingMaybeRotated;
    dst->m_slopeSpeedBonus = src.slopeSpeedBonus;
    dst->m_lastSlopeSnapAtFarEdge = src.lastSlopeSnapAtFarEdge;
    dst->m_lastSlopeSnapAtNearEdge = src.lastSlopeSnapAtNearEdge;
    dst->m_collidedTopMinY = src.collidedTopMinY;
    dst->m_collidedBottomMaxY = src.collidedBottomMaxY;
    dst->m_collidedLeftMaxX = src.collidedLeftMaxX;
    dst->m_collidedRightMinX = src.collidedRightMinX;
    dst->m_collidedObject = src.collidedObject;
    dst->m_collidingWithLeft = src.collidingWithLeft;
    dst->m_collidingWithRight = src.collidingWithRight;
    dst->m_scaleXRelated2 = src.scaleXRelated2;
    dst->m_scaleXRelated3 = src.scaleXRelated3;
    dst->m_scaleXRelated4 = src.scaleXRelated4;
    dst->m_scaleXRelated5 = src.scaleXRelated5;
    dst->m_snapDistance = src.snapDistance;
    dst->m_specialGroundHit = src.specialGroundHit;
    dst->m_reverseSync = src.reverseSync;
    dst->m_reverseCooldown = src.reverseCooldown;
    dst->m_maybeReverseSpeed = src.maybeReverseSpeed;
    dst->m_reverseSyncStep = src.reverseSyncStep;
    dst->m_touchedPad = src.touchedPad;
    dst->m_disablePlayerSqueeze = src.disablePlayerSqueeze;
    dst->m_hasEverJumped = src.hasEverJumped;
    dst->m_isSliding = src.isSliding;
    dst->m_affectedByForces = src.affectedByForces;
    dst->m_isOutOfBounds = src.isOutOfBounds;
    dst->m_groundObjectMaterial = src.groundObjectMaterial;
    dst->m_brokeBlockSincePress = src.brokeBlockSincePress;
    dst->m_touchedForceIds = src.touchedForceIds;
    dst->m_stateNoWallPush = src.stateNoWallPush;
    dst->m_lastGroundXDeltaTime = src.lastGroundXDeltaTime;
    dst->m_decreaseBoostSlide = src.decreaseBoostSlide;
    dst->m_isBeingSpawnedByDualPortal = src.isBeingSpawnedByDualPortal;
    dst->m_lastMovedTime = src.lastMovedTime;
    dst->m_playerSpeedAC = src.playerSpeedAC;

    if (dst->m_collisionLogTop) dst->m_collisionLogTop->removeAllObjects();
    if (dst->m_collisionLogBottom) dst->m_collisionLogBottom->removeAllObjects();
    if (dst->m_collisionLogLeft) dst->m_collisionLogLeft->removeAllObjects();
    if (dst->m_collisionLogRight) dst->m_collisionLogRight->removeAllObjects();

    dst->m_isDead = false;
    dst->m_maybeIsColliding = false;
    dst->m_isObjectRectDirty = true;
    dst->m_isOrientedBoxDirty = true;
    hideShadowPlayerEffects(dst);
}

static inline void applyDynObjState(DynObjectState const& st) {
    if (!st.obj) return;
    st.obj->m_positionX = st.posX;
    st.obj->m_positionY = st.posY;
    st.obj->setPosition({static_cast<float>(st.posX), static_cast<float>(st.posY)});
    st.obj->m_rotationXOffset = st.rotX;
    st.obj->m_rotationYOffset = st.rotY;
    st.obj->m_isDisabled = st.disabled;
    st.obj->m_isGroupDisabled = st.groupDisabled;
    st.obj->m_isGroupDisabledTemp = st.groupDisabledTemp;
    st.obj->m_isObjectRectDirty = true;
    st.obj->m_isOrientedBoxDirty = true;
}

static inline DynObjectState readDynObjState(GameObject* obj) {
    DynObjectState st;
    st.obj = obj;
    st.posX = obj->m_positionX;
    st.posY = obj->m_positionY;
    st.rotX = obj->m_rotationXOffset;
    st.rotY = obj->m_rotationYOffset;
    st.disabled = obj->m_isDisabled;
    st.groupDisabled = obj->m_isGroupDisabled;
    st.groupDisabledTemp = obj->m_isGroupDisabledTemp;
    return st;
}

static void scanNearbyDynamicObjects(PlayLayer* pl, TickSnapshot& outSnap) {
    if (!pl || !pl->m_player1) return;
    auto scanAround = [&](PlayerObject* p) {
        if (!p) return;
        int secX = std::max(0, static_cast<int>(p->m_position.x / 100.0f));
        int maxSec = static_cast<int>(pl->m_sections.size()) - 1;
        int lo = std::max(0, secX - 2);
        int hi = std::min(maxSec, secX + 2);
        for (int sx = lo; sx <= hi; ++sx) {
            auto* col = pl->m_sections[static_cast<size_t>(sx)];
            if (!col) continue;
            for (auto* cell : *col) {
                if (!cell) continue;
                for (GameObject* obj : *cell) {
                    if (!obj || obj->m_isDecoration || obj->m_isDecoration2) continue;
                    DynObjectState cur = readDynObjState(obj);
                    auto it = s_fc.dynTrackBaseline.find(obj);
                    if (it == s_fc.dynTrackBaseline.end()) {
                        s_fc.dynTrackBaseline.emplace(obj, cur);
                    } else {
                        auto const& prev = it->second;
                        bool changed =
                            std::abs(cur.posX - prev.posX) > 1e-3 ||
                            std::abs(cur.posY - prev.posY) > 1e-3 ||
                            std::abs(cur.rotX - prev.rotX) > 1e-3 ||
                            std::abs(cur.rotY - prev.rotY) > 1e-3 ||
                            cur.disabled != prev.disabled ||
                            cur.groupDisabled != prev.groupDisabled ||
                            cur.groupDisabledTemp != prev.groupDisabledTemp;
                        if (changed) {
                            it->second = cur;
                            if (s_fc.dynamicObjectsSet.insert(obj).second) {
                                s_fc.dynamicObjects.push_back(obj);
                            }
                        }
                    }
                }
            }
        }
    };

    scanAround(pl->m_player1);
    if (pl->m_gameState.m_isDualMode && pl->m_player2) {
        scanAround(pl->m_player2);
    }

    // Snapshot only nearby dynamic objects (pruning far-behind ones to stay lightweight)
    outSnap.dynObjs.clear();
    if (!s_fc.dynamicObjects.empty()) {
        float px = pl->m_player1->m_position.x;
        outSnap.dynObjs.reserve(s_fc.dynamicObjects.size());
        for (GameObject* obj : s_fc.dynamicObjects) {
            if (!obj) continue;
            if (std::abs(static_cast<float>(obj->m_positionX) - px) > 700.0f) continue;
            outSnap.dynObjs.push_back(readDynObjState(obj));
        }
    }
}

static void captureTickSnapshot(PlayLayer* pl, int frame) {
    if (!pl || !pl->m_player1 || frame < 0) return;
    TickSnapshot& snap = s_fc.ring[static_cast<size_t>(frame % kRingBufferSize)];
    snap.frame = frame;
    snap.valid = true;
    snap.timeWarp = std::clamp(pl->m_gameState.m_timeWarp, 0.05f, 1.0f);
    snap.isDualMode = pl->m_gameState.m_isDualMode;
    snap.hasGround1 = (pl->m_groundLayer != nullptr);
    snap.groundY1 = pl->m_groundLayer ? pl->m_groundLayer->getPositionY() : 0.f;
    snap.hasGround2 = (pl->m_groundLayer2 != nullptr);
    snap.groundY2 = pl->m_groundLayer2 ? pl->m_groundLayer2->getPositionY() : 0.f;
    snap.flyCameraY = pl->m_gameState.m_flyCameraY;
    snap.flyCameraTargetY = pl->m_gameState.m_flyCameraTargetY;
    snap.flyGroundActive = pl->m_gameState.m_flyGroundActive;

    captureSinglePlayer(snap.p1, pl->m_player1);
    if (pl->m_gameState.m_isDualMode && pl->m_player2) {
        captureSinglePlayer(snap.p2, pl->m_player2);
    } else {
        snap.p2 = SinglePlayerSnapshot{};
    }

    scanNearbyDynamicObjects(pl, snap);
}

static TickSnapshot const* getTickSnapshot(int frame) {
    if (frame < 0) return nullptr;
    auto const& snap = s_fc.ring[static_cast<size_t>(frame % kRingBufferSize)];
    if (!snap.valid || snap.frame != frame) return nullptr;
    return &snap;
}

// ============================================================================
// Shadow PlayerObject Management & Special Collision Handling
// ============================================================================
static void destroyShadowPlayers() {
    auto cleanupOne = [](PlayerObject*& slot) {
        if (!slot) return;
        if (slot->m_collisionLogTop) slot->m_collisionLogTop->removeAllObjects();
        if (slot->m_collisionLogBottom) slot->m_collisionLogBottom->removeAllObjects();
        if (slot->m_collisionLogLeft) slot->m_collisionLogLeft->removeAllObjects();
        if (slot->m_collisionLogRight) slot->m_collisionLogRight->removeAllObjects();
        if (slot->m_touchingRings) slot->m_touchingRings->removeAllObjects();
        if (slot->getParent()) slot->removeFromParent();
        slot = nullptr;
    };
    cleanupOne(s_fc.shadowP1);
    cleanupOne(s_fc.shadowP2);
}

static bool ensureShadowPlayers(PlayLayer* pl, bool needP2) {
    if (!pl || !pl->m_objectLayer) return false;
    auto ensureOne = [&](PlayerObject*& slot, const char* id) {
        if (slot && !slot->getParent()) slot = nullptr;
        if (!slot) {
            slot = PlayerObject::create(1, 1, pl, pl->m_objectLayer, true);
            if (slot) {
                slot->setID(id);
                hideShadowPlayerEffects(slot);
                pl->m_objectLayer->addChild(slot);
            }
        }
    };
    ensureOne(s_fc.shadowP1, "axis-fc-shadow-p1");
    if (needP2) {
        ensureOne(s_fc.shadowP2, "axis-fc-shadow-p2");
    }
    return s_fc.shadowP1 != nullptr && (!needP2 || s_fc.shadowP2 != nullptr);
}

static void recordOrbActivationBeforeMutate(GameObject* obj) {
    if (!obj) return;
    if (s_fc.shadowSavedOrbSet.insert(obj).second) {
        s_fc.shadowSavedOrbActivation.emplace_back(obj, obj->m_isActivated);
    }
}

static void restoreTrialOrbActivations() {
    for (auto const& [obj, wasAct] : s_fc.shadowSavedOrbActivation) {
        if (obj) obj->m_isActivated = wasAct;
    }
    s_fc.shadowSavedOrbActivation.clear();
    s_fc.shadowSavedOrbSet.clear();
}

static bool intersectsObjectAccurate(PlayerObject* player, GameObject* obj) {
    auto pRect = player->getObjectRect();
    if (obj->m_objectRadius > 0.0f) {
        auto center = obj->getPosition();
        float r = obj->m_objectRadius;
        float cx = std::clamp(center.x, pRect.getMinX(), pRect.getMaxX());
        float cy = std::clamp(center.y, pRect.getMinY(), pRect.getMaxY());
        float dx = center.x - cx;
        float dy = center.y - cy;
        return (dx * dx + dy * dy) <= (r * r);
    }
    return pRect.intersectsRect(obj->getObjectRect());
}

static void applyShadowSpecialCollision(GJBaseGameLayer* bgl, PlayerObject* player, GameObject* obj) {
    if (!bgl || !player || !obj ||
        reinterpret_cast<std::uintptr_t>(player) < 0x10000 ||
        reinterpret_cast<std::uintptr_t>(obj) < 0x10000 ||
        obj->m_isDisabled || obj->m_isGroupDisabled || obj->m_isGroupDisabledTemp) {
        return;
    }

    if (!intersectsObjectAccurate(player, obj)) {
        return;
    }

    // Special modifier blocks (Wave D-block, H-block, J-block, S-block)
    switch (obj->m_objectID) {
        case 1828: // D-block (Wave slide on solids)
            player->m_stateDartSlide = 2;
            return;
        case 1859: // H-block (Cube head hit protection)
            player->m_stateHitHead = 2;
            return;
        case 1813: // J-block (No auto jump)
            player->m_stateNoAutoJump = 2;
            return;
        case 1829: // S-block (Stop dashing)
            player->stopDashing();
            return;
        // Speed portals
        case 200:  player->m_playerSpeed = 0.7f; return;
        case 201:  player->m_playerSpeed = 0.9f; return;
        case 202:  player->m_playerSpeed = 1.1f; return;
        case 203:  player->m_playerSpeed = 1.3f; return;
        case 1334: player->m_playerSpeed = 1.6f; return;
        default: break;
    }

    // Orbs (RingObject): register in player->m_touchingRings and fire native ringJump when buffered
    if (auto* ring = typeinfo_cast<RingObject*>(obj)) {
        if (player->m_touchingRings) {
            bool alreadyListed = false;
            unsigned int cnt = player->m_touchingRings->count();
            for (unsigned int i = 0; i < cnt; ++i) {
                if (player->m_touchingRings->objectAtIndex(i) == ring) {
                    alreadyListed = true;
                    break;
                }
            }
            if (!alreadyListed) {
                player->m_touchingRings->addObject(ring);
            }
        }
        player->m_touchedRing = true;
        bool alreadyUsedInTrial = s_fc.shadowActivatedOrbs.count(ring) > 0 && !ring->m_isMultiTriggered;
        if (!alreadyUsedInTrial && (player->m_jumpBuffered || player->m_statePreJump)) {
            recordOrbActivationBeforeMutate(ring);
            ring->m_isActivated = false;
            player->ringJump(ring, false);
            if (ring->m_isActivated) {
                s_fc.shadowActivatedOrbs.insert(ring);
            }
        }
        return;
    }

    // One-shot portals & jump pads per trial
    if (!s_fc.shadowTouchedSpecials.insert(obj).second) {
        return;
    }

    switch (obj->m_objectType) {
        case GameObjectType::CubePortal:
            player->toggleFlyMode(false, true);
            player->toggleRollMode(false, true);
            player->toggleBirdMode(false, true);
            player->toggleDartMode(false, true);
            player->toggleRobotMode(false, true);
            player->toggleSpiderMode(false, true);
            player->toggleSwingMode(false, true);
            break;
        case GameObjectType::ShipPortal:
            player->toggleFlyMode(true, true);
            break;
        case GameObjectType::BallPortal:
            player->toggleRollMode(true, true);
            break;
        case GameObjectType::UfoPortal:
            player->toggleBirdMode(true, true);
            break;
        case GameObjectType::WavePortal:
            player->toggleDartMode(true, true);
            break;
        case GameObjectType::RobotPortal:
            player->toggleRobotMode(true, true);
            break;
        case GameObjectType::SpiderPortal:
            player->toggleSpiderMode(true, true);
            break;
        case GameObjectType::SwingPortal:
            player->toggleSwingMode(true, true);
            break;
        case GameObjectType::RegularSizePortal:
            player->togglePlayerScale(false, true);
            break;
        case GameObjectType::MiniSizePortal:
            player->togglePlayerScale(true, true);
            break;
        case GameObjectType::NormalGravityPortal:
            player->flipGravity(false, true);
            break;
        case GameObjectType::InverseGravityPortal:
            player->flipGravity(true, true);
            break;
        case GameObjectType::GravityTogglePortal:
            player->flipGravity(!player->m_isUpsideDown, true);
            break;
        case GameObjectType::YellowJumpPad:
        case GameObjectType::PinkJumpPad:
        case GameObjectType::RedJumpPad:
        case GameObjectType::SpiderPad: {
            if (auto* eff = typeinfo_cast<EffectGameObject*>(obj); eff && eff->m_isReverse) {
                player->reversePlayer(eff);
            }
            float bumpMod = (player->m_isShip || player->m_isBird || player->m_isSwing) ? 0.8f : 1.0f;
            player->bumpPlayer(bumpMod, static_cast<int>(obj->m_objectType), true, nullptr);
            break;
        }
        case GameObjectType::GravityPad: {
            if (auto* eff = typeinfo_cast<EffectGameObject*>(obj)) {
                bool targetDir = !player->m_isSideways ? eff->isFacingDown() : eff->isFacingLeft();
                if (player->m_isUpsideDown == targetDir) {
                    if (eff->m_isReverse) {
                        player->reversePlayer(eff);
                    }
                    player->propellPlayer(0.8f, true, 10);
                    player->flipGravity(!targetDir, true);
                }
            }
            break;
        }
        default:
            break;
    }
}

static void filterShadowCollisionObjectsImpl(void* bglPtr, void* playerPtr, void* srcVecPtr, int objectCount, void* outVecPtr) {
    auto* bgl = static_cast<GJBaseGameLayer*>(bglPtr);
    auto* player = static_cast<PlayerObject*>(playerPtr);
    auto* src = static_cast<std::vector<GameObject*>*>(srcVecPtr);
    auto* out = static_cast<std::vector<GameObject*>*>(outVecPtr);
    if (!bgl || !player || !src || !out) return;

    int count = std::clamp(objectCount, 0, static_cast<int>(src->size()));
    out->reserve(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) {
        auto* obj = (*src)[static_cast<size_t>(i)];
        if (!obj || reinterpret_cast<std::uintptr_t>(obj) < 0x10000) continue;
        if (obj->m_objectType == GameObjectType::Solid ||
            obj->m_objectType == GameObjectType::Breakable ||
            obj->m_objectType == GameObjectType::Hazard ||
            obj->m_objectType == GameObjectType::AnimatedHazard ||
            obj->m_objectType == GameObjectType::Slope) {
            out->push_back(obj);
        } else {
            applyShadowSpecialCollision(bgl, player, obj);
        }
    }
}

// ============================================================================
// Shadow Binary-Search Trial Engine (Exact Snapshot Restore, Short Horizon)
// ============================================================================
struct LocalTrialEvent {
    int frame = 0;
    double subAlpha = 0.0;
    bool down = true;
    int button = 1;
    bool player2 = false;
    size_t origIdx = 0;
};

static void applyShadowButton(PlayerObject* p, bool down, int button) {
    if (!p) return;
    auto btn = static_cast<PlayerButton>(std::clamp(button, 1, 3));
    if (down) {
        std::vector<RingObject*> eligibleRings;
        if (p->m_touchingRings) {
            unsigned int n = p->m_touchingRings->count();
            for (unsigned int i = 0; i < n; ++i) {
                if (auto* ring = typeinfo_cast<RingObject*>(p->m_touchingRings->objectAtIndex(i))) {
                    bool alreadyUsed = s_fc.shadowActivatedOrbs.count(ring) > 0 && !ring->m_isMultiTriggered;
                    if (!alreadyUsed) {
                        recordOrbActivationBeforeMutate(ring);
                        ring->m_isActivated = false;
                        eligibleRings.push_back(ring);
                    }
                }
            }
        }
        p->pushButton(btn);
        for (auto* ring : eligibleRings) {
            if (ring && ring->m_isActivated) {
                s_fc.shadowActivatedOrbs.insert(ring);
            }
        }
    } else {
        p->releaseButton(btn);
    }
}

static void advanceShadowSubstep(PlayLayer* pl, PlayerObject* p, float dt) {
    if (!pl || !p || p->m_isDead || s_fc.shadowDead) return;
    p->resetCollisionLog(false);

    p->m_lastPosition = p->getPosition();
    p->update(dt);
    p->m_position = p->getPosition();
    if (p->m_touchingRings) p->m_touchingRings->removeAllObjects();
    pl->checkCollisions(p, dt, false);
    p->m_position = p->getPosition();
    hideShadowPlayerEffects(p);
}

static bool runShadowTrial(
    PlayLayer* pl,
    ProbeJob const& job,
    double shiftFrames,
    float* outEndX = nullptr,
    float* outEndY = nullptr
) {
    TickSnapshot const* startSnap = getTickSnapshot(job.snapFrame);
    if (!pl || !startSnap || !startSnap->p1.valid) return false;

    bool dualAtStart = startSnap->isDualMode && startSnap->p2.valid;
    if (!ensureShadowPlayers(pl, dualAtStart)) return false;

    // Build local schedule for (snapFrame, horizonFrame] with ONLY job.eventIndex shifted
    double targetTime = static_cast<double>(job.eventFrame) + job.eventStepOffset + shiftFrames;
    int shiftedFrame = static_cast<int>(std::floor(targetTime + 1e-7));
    double shiftedAlpha = std::clamp(targetTime - static_cast<double>(shiftedFrame), 0.0, 0.999);
    if (shiftedFrame <= job.snapFrame) {
        shiftedFrame = job.snapFrame + 1;
        shiftedAlpha = 0.0;
    }

    std::vector<LocalTrialEvent> localEvs;
    localEvs.reserve(16);
    for (auto const& bev : s_fc.baselineSchedule) {
        int ef = bev.frame;
        double ea = bev.stepOffset;
        if (bev.origIdx == job.eventIndex) {
            ef = shiftedFrame;
            ea = shiftedAlpha;
        }
        if (ef > job.snapFrame && ef <= job.horizonFrame) {
            localEvs.push_back({ef, ea, bev.down, bev.button, bev.player2, bev.origIdx});
        }
    }
    std::stable_sort(localEvs.begin(), localEvs.end(), [](LocalTrialEvent const& a, LocalTrialEvent const& b) {
        if (a.frame != b.frame) return a.frame < b.frame;
        if (std::abs(a.subAlpha - b.subAlpha) > 1e-4) return a.subAlpha < b.subAlpha;
        return a.origIdx < b.origIdx;
    });

    // Restore exact full physics snapshot onto shadow PlayerObject(s)
    s_fc.shadowTouchedSpecials.clear();
    s_fc.shadowActivatedOrbs.clear();
    s_fc.shadowDead = false;
    s_fc.shadowLastDeathObjId = -1;
    s_fc.shadowLastDeathX = 0.0f;
    s_fc.shadowLastDeathY = 0.0f;
    s_fc.shadowSimulating = true;

    restoreSinglePlayer(s_fc.shadowP1, startSnap->p1);
    if (dualAtStart && s_fc.shadowP2) {
        restoreSinglePlayer(s_fc.shadowP2, startSnap->p2);
    }

    // Apply initial moving-object positions at snapFrame
    for (auto const& d : startSnap->dynObjs) {
        applyDynObjState(d);
    }

    bool twoPlayer = (pl->m_levelSettings && pl->m_levelSettings->m_twoPlayerMode);
    size_t cursor = 0;

    for (int t = job.snapFrame + 1; t <= job.horizonFrame; ++t) {
        TickSnapshot const* tickSnap = getTickSnapshot(t);
        float tw = tickSnap ? tickSnap->timeWarp : 1.0f;
        bool dualNow = dualAtStart && (!tickSnap || tickSnap->isDualMode);
        if (tickSnap) {
            if (tickSnap->hasGround1 && pl->m_groundLayer) pl->m_groundLayer->setPositionY(tickSnap->groundY1);
            if (tickSnap->hasGround2 && pl->m_groundLayer2) pl->m_groundLayer2->setPositionY(tickSnap->groundY2);
            pl->m_gameState.m_flyCameraY = tickSnap->flyCameraY;
            pl->m_gameState.m_flyCameraTargetY = tickSnap->flyCameraTargetY;
            pl->m_gameState.m_flyGroundActive = tickSnap->flyGroundActive;
            for (auto const& d : tickSnap->dynObjs) {
                applyDynObjState(d);
            }
        }

        float stepDt = static_cast<float>((60.0 / s_fc.activeTps) * static_cast<double>(tw));

        // Gather all events scheduled on tick t
        size_t evBegin = cursor;
        bool hasSubFrameOnTick = false;
        while (cursor < localEvs.size() && localEvs[cursor].frame == t) {
            if (localEvs[cursor].subAlpha > 0.005) {
                hasSubFrameOnTick = true;
            }
            ++cursor;
        }
        size_t evEnd = cursor;

        auto dispatchEv = [&](LocalTrialEvent const& ev) {
            bool useP2 = (twoPlayer && dualNow && ev.player2);
            if (useP2) {
                applyShadowButton(s_fc.shadowP2, ev.down, ev.button);
            } else {
                applyShadowButton(s_fc.shadowP1, ev.down, ev.button);
                if (dualNow && !twoPlayer && s_fc.shadowP2) {
                    applyShadowButton(s_fc.shadowP2, ev.down, ev.button);
                }
            }
        };

        if (!hasSubFrameOnTick) {
            for (size_t i = evBegin; i < evEnd; ++i) {
                dispatchEv(localEvs[i]);
            }
            advanceShadowSubstep(pl, s_fc.shadowP1, stepDt);
            if (!s_fc.shadowDead && !s_fc.shadowP1->m_isDead) {
                s_fc.shadowP1->updateRotation(stepDt);
            }
            if (dualNow && s_fc.shadowP2 && !s_fc.shadowDead) {
                advanceShadowSubstep(pl, s_fc.shadowP2, stepDt);
                if (!s_fc.shadowDead && !s_fc.shadowP2->m_isDead) {
                    s_fc.shadowP2->updateRotation(stepDt);
                }
            }
        } else {
            // Sub-frame / CBF split-step execution
            double prevAlpha = 0.0;
            for (size_t i = evBegin; i < evEnd; ++i) {
                double a = std::clamp(localEvs[i].subAlpha, prevAlpha, 0.999);
                float subDt = stepDt * static_cast<float>(a - prevAlpha);
                if (subDt > 1e-5f) {
                    advanceShadowSubstep(pl, s_fc.shadowP1, subDt);
                    if (dualNow && s_fc.shadowP2 && !s_fc.shadowDead) {
                        advanceShadowSubstep(pl, s_fc.shadowP2, subDt);
                    }
                    if (s_fc.shadowDead || s_fc.shadowP1->m_isDead ||
                        (dualNow && s_fc.shadowP2 && s_fc.shadowP2->m_isDead)) {
                        break;
                    }
                }
                dispatchEv(localEvs[i]);
                prevAlpha = a;
            }
            if (!s_fc.shadowDead && !s_fc.shadowP1->m_isDead) {
                float remDt = stepDt * static_cast<float>(std::max(0.0, 1.0 - prevAlpha));
                if (remDt > 1e-5f) {
                    advanceShadowSubstep(pl, s_fc.shadowP1, remDt);
                    if (dualNow && s_fc.shadowP2 && !s_fc.shadowDead) {
                        advanceShadowSubstep(pl, s_fc.shadowP2, remDt);
                    }
                }
                if (!s_fc.shadowDead && !s_fc.shadowP1->m_isDead) {
                    s_fc.shadowP1->updateRotation(stepDt);
                    if (dualNow && s_fc.shadowP2 && !s_fc.shadowP2->m_isDead) {
                        s_fc.shadowP2->updateRotation(stepDt);
                    }
                }
            }
        }

        if (s_fc.shadowDead || s_fc.shadowP1->m_isDead ||
            (dualNow && s_fc.shadowP2 && s_fc.shadowP2->m_isDead)) {
            restoreTrialOrbActivations();
            s_fc.shadowSimulating = false;
            return false;
        }
    }

    if (outEndX || outEndY) {
        PlayerObject* target = (twoPlayer && dualAtStart && job.player2 && s_fc.shadowP2) ? s_fc.shadowP2 : s_fc.shadowP1;
        auto endPos = target->getPosition();
        if (outEndX) *outEndX = endPos.x;
        if (outEndY) *outEndY = endPos.y;
    }

    restoreTrialOrbActivations();
    s_fc.shadowSimulating = false;
    return true;
}

static void probeSingleJob(PlayLayer* pl, ProbeJob& job) {
    job.probed = true;
    s_fc.probedCount++;

    FrameWindowEntry entry;
    entry.eventIndex = job.eventIndex;
    entry.frame = job.eventFrame;
    entry.stepOffset = job.eventStepOffset;
    entry.down = job.down;
    entry.player2 = job.player2;
    entry.button = job.button;
    entry.percent = job.percentAtInput;

    if (job.forceExcluded || job.horizonFrame <= job.eventFrame) {
        entry.excluded = true;
        s_fc.eventToEntryIdx[entry.eventIndex] = s_fc.entries.size();
        s_fc.entries.push_back(entry);
        return;
    }

    // Save current PlayLayer ground/fly/dynamic-object state so probing NEVER mutates Baseline!
    float savedG1 = pl->m_groundLayer ? pl->m_groundLayer->getPositionY() : 0.f;
    float savedG2 = pl->m_groundLayer2 ? pl->m_groundLayer2->getPositionY() : 0.f;
    float savedFlyY = pl->m_gameState.m_flyCameraY;
    float savedFlyTargetY = pl->m_gameState.m_flyCameraTargetY;
    bool savedFlyActive = pl->m_gameState.m_flyGroundActive;

    std::vector<DynObjectState> savedDynNow;
    savedDynNow.reserve(s_fc.dynamicObjects.size());
    for (GameObject* obj : s_fc.dynamicObjects) {
        if (obj) savedDynNow.push_back(readDynObjState(obj));
    }

    auto restoreWorldState = [&]() {
        if (pl->m_groundLayer) pl->m_groundLayer->setPositionY(savedG1);
        if (pl->m_groundLayer2) pl->m_groundLayer2->setPositionY(savedG2);
        pl->m_gameState.m_flyCameraY = savedFlyY;
        pl->m_gameState.m_flyCameraTargetY = savedFlyTargetY;
        pl->m_gameState.m_flyGroundActive = savedFlyActive;
        for (auto const& st : savedDynNow) {
            applyDynObjState(st);
        }
    };

    // 1. VerifyZero (shift = 0.0): exclude click automatically if shift 0 dies!
    float zeroX = 0.f, zeroY = 0.f;
    bool zeroAlive = runShadowTrial(pl, job, 0.0, &zeroX, &zeroY);
    if (!zeroAlive) {
        restoreWorldState();
        s_fc.verifyZeroFailures++;
        entry.excluded = true;
        entry.window = 0;
        entry.windowFloat = 0.0f;
        log::warn(
            "[FrameCounter] Job #{} (f={} {} mode=0x{:x} snap={} h={}) failed VerifyZero (deathObj={} pos=({:.1f},{:.1f})) -> excluded",
            job.eventIndex, job.eventFrame, job.down ? "DOWN" : "UP", job.modeAtInput, job.snapFrame, job.horizonFrame,
            s_fc.shadowLastDeathObjId, s_fc.shadowLastDeathX, s_fc.shadowLastDeathY
        );
        s_fc.eventToEntryIdx[entry.eventIndex] = s_fc.entries.size();
        s_fc.entries.push_back(entry);
        return;
    }

    // Optional parity check against real Baseline position at horizonFrame
    if (auto const* hSnap = getTickSnapshot(job.horizonFrame)) {
        auto const& bp = (job.player2 && hSnap->isDualMode && hSnap->p2.valid) ? hSnap->p2 : hSnap->p1;
        float dx = std::abs(zeroX - bp.position.x);
        float dy = std::abs(zeroY - bp.position.y);
        if ((dx > 3.0f || dy > 3.0f) && s_fc.verifyZeroDriftWarnings < 8) {
            s_fc.verifyZeroDriftWarnings++;
            log::warn(
                "[FrameCounter] VerifyZero parity drift on #{} (f={} mode=0x{:x}): shadow=({:.1f},{:.1f}) vs base=({:.1f},{:.1f})",
                job.eventIndex, job.eventFrame, job.modeAtInput, zeroX, zeroY, bp.position.x, bp.position.y
            );
        }
    }

    bool useSubFrame = s_fc.macroHasSubFrame || Config::get().getBool("frame_counter.subframe_cbf", false);

    // 2. Separate Early Binary Search (gallop outward from 0 so a nearby hazard is never jumped over)
    int maxEarly = std::min(kMaxShiftFrames, std::max(0, job.eventFrame - job.snapFrame - 1));
    if (job.prevOppFrame > 0) {
        maxEarly = std::min(maxEarly, std::max(0, job.eventFrame - job.prevOppFrame - 1));
    }

    int earlyInt = 0;
    bool earlyBounded = false;
    if (maxEarly > 0) {
        int lastAlive = 0;
        int firstDead = -1;
        int probe = 1;
        while (probe <= maxEarly) {
            if (runShadowTrial(pl, job, -static_cast<double>(probe))) {
                lastAlive = probe;
                if (probe == maxEarly) break;
                probe = std::min(maxEarly, probe * 2);
            } else {
                firstDead = probe;
                break;
            }
        }
        if (firstDead > 0) {
            earlyBounded = true;
            int lo = lastAlive;
            int hi = firstDead - 1;
            while (lo < hi) {
                int mid = (lo + hi + 1) / 2;
                if (runShadowTrial(pl, job, -static_cast<double>(mid))) {
                    lo = mid;
                } else {
                    hi = mid - 1;
                }
            }
            earlyInt = lo;
        } else {
            earlyInt = maxEarly;
        }
    }

    double earlyExact = static_cast<double>(earlyInt);
    if (useSubFrame && earlyBounded) {
        double lo = static_cast<double>(earlyInt);
        double hi = static_cast<double>(earlyInt + 1);
        for (int s = 0; s < kSubFrameSteps; ++s) {
            double mid = 0.5 * (lo + hi);
            if (runShadowTrial(pl, job, -mid)) {
                lo = mid;
            } else {
                hi = mid;
            }
        }
        earlyExact = lo;
    }

    // 3. Separate Late Binary Search (gallop outward from 0 + binary search)
    int maxLate = std::min(kMaxShiftFrames, std::max(0, job.horizonFrame - job.eventFrame - 1));
    if (job.nextOppFrame > job.eventFrame) {
        maxLate = std::min(maxLate, std::max(0, job.nextOppFrame - job.eventFrame - 1));
    }

    int lateInt = 0;
    bool lateBounded = false;
    if (maxLate > 0) {
        int lastAlive = 0;
        int firstDead = -1;
        int probe = 1;
        while (probe <= maxLate) {
            if (runShadowTrial(pl, job, static_cast<double>(probe))) {
                lastAlive = probe;
                if (probe == maxLate) break;
                probe = std::min(maxLate, probe * 2);
            } else {
                firstDead = probe;
                break;
            }
        }
        if (firstDead > 0) {
            lateBounded = true;
            int lo = lastAlive;
            int hi = firstDead - 1;
            while (lo < hi) {
                int mid = (lo + hi + 1) / 2;
                if (runShadowTrial(pl, job, static_cast<double>(mid))) {
                    lo = mid;
                } else {
                    hi = mid - 1;
                }
            }
            lateInt = lo;
        } else {
            lateInt = maxLate;
        }
    }

    double lateExact = static_cast<double>(lateInt);
    if (useSubFrame && lateBounded) {
        double lo = static_cast<double>(lateInt);
        double hi = static_cast<double>(lateInt + 1);
        for (int s = 0; s < kSubFrameSteps; ++s) {
            double mid = 0.5 * (lo + hi);
            if (runShadowTrial(pl, job, mid)) {
                lo = mid;
            } else {
                hi = mid;
            }
        }
        lateExact = lo;
    }

    restoreWorldState();

    // 4. Compute exact frame window & bucket exclusion
    double rawWin = 0.0;
    if (useSubFrame && earlyBounded && lateBounded) {
        rawWin = std::max(0.0625, earlyExact + lateExact);
    } else {
        rawWin = 1.0 + earlyExact + lateExact;
    }

    bool unboundedFree = (!earlyBounded && !lateBounded && rawWin >= static_cast<double>(kMaxTrackedWindow));
    bool overLimit = (rawWin > static_cast<double>(kMaxTrackedWindow) + 0.001);

    entry.earlyFrames = earlyInt;
    entry.lateFrames = lateInt;
    entry.windowFloat = static_cast<float>(rawWin);
    entry.window = std::max(1, static_cast<int>(std::lround(rawWin)));
    entry.excluded = unboundedFree || overLimit;

    log::info(
        "[FrameCounter] #{} f={} {} mode=0x{:x} h={} -> early={}{} late={}{} win={:.2f} excl={}",
        job.eventIndex,
        job.eventFrame,
        job.down ? "DOWN" : "UP",
        job.modeAtInput,
        job.horizonFrame,
        earlyInt, earlyBounded ? "(F)" : "(C)",
        lateInt, lateBounded ? "(F)" : "(C)",
        entry.windowFloat,
        entry.excluded ? 1 : 0
    );

    s_fc.eventToEntryIdx[entry.eventIndex] = s_fc.entries.size();
    s_fc.entries.push_back(entry);
}

static void resolveJobHorizonAtInputFrame(PlayLayer* pl, ProbeJob& job) {
    if (job.horizonResolved) return;
    job.horizonResolved = true;

    PlayerObject* p = (job.player2 && pl->m_gameState.m_isDualMode && pl->m_player2) ? pl->m_player2 : pl->m_player1;
    job.modeAtInput = encodeSinglePlayerMode(p);
    job.percentAtInput = pl ? std::clamp(pl->getCurrentPercent(), 0.0f, 100.0f) : 0.0f;

    bool isContinuous = (job.modeAtInput & kModeContinuousMask) != 0;
    int horizon = job.eventFrame + kContinuousFixedHorizon;

    if (isContinuous) {
        // Wave / Ship / Swing: strictly short survival horizon to prevent vertical drift accumulation
        if (job.nextSamePlayerFrame > job.eventFrame &&
            (job.nextSamePlayerFrame - job.eventFrame) <= kContinuousNearbyCap) {
            horizon = std::min(job.nextSamePlayerFrame + kContinuousMarginTicks, job.eventFrame + kContinuousMaxHorizon);
        } else {
            horizon = job.eventFrame + kContinuousFixedHorizon;
        }
    } else if (job.down) {
        // Discrete press (Cube/Ball/UFO/Robot/Spider): survive through jump arc / landing (<100 frames)
        if (job.nextSamePlayerDownFrame > job.eventFrame &&
            (job.nextSamePlayerDownFrame - job.eventFrame) <= kDiscretePressNearbyCap) {
            horizon = std::min(job.nextSamePlayerDownFrame + kContinuousMarginTicks, job.eventFrame + kDiscretePressMaxHorizon);
        } else {
            horizon = job.eventFrame + kDiscretePressFixedHorizon;
        }
    } else {
        // Discrete release (Robot/Dash/held-jump release)
        bool isRobotOrDash = ((job.modeAtInput & kModeRobot) != 0) || (p && p->m_isDashing);
        if (isRobotOrDash && job.nextSamePlayerFrame > job.eventFrame &&
            (job.nextSamePlayerFrame - job.eventFrame) <= kDiscreteReleaseNearbyCap) {
            horizon = std::min(job.nextSamePlayerFrame + kContinuousMarginTicks, job.eventFrame + kDiscreteReleaseMaxHorizon);
        } else if (job.nextSamePlayerDownFrame > job.eventFrame &&
                   (job.nextSamePlayerDownFrame - job.eventFrame) <= kDiscreteReleaseNearbyCap) {
            horizon = std::min(job.nextSamePlayerDownFrame + kContinuousMarginTicks, job.eventFrame + kDiscreteReleaseMaxHorizon);
        } else {
            horizon = job.eventFrame + kDiscreteReleaseFixedHorizon;
        }
    }

    // Guarantee horizon fits inside the sliding ring buffer relative to snapFrame
    int maxRingSpan = kRingBufferSize - 24;
    horizon = std::min(horizon, job.snapFrame + maxRingSpan);
    job.horizonFrame = std::max(job.eventFrame + 12, std::min(horizon, s_fc.baselineTargetTick));
}

// ============================================================================
// Baseline Guard (No CheckpointObject, No Soft-Death, Real 60Hz Cadence)
// ============================================================================
struct BaselineStepGuard {
    PlayLayer* pl = nullptr;
    bool prevPaused = false;
    bool prevPractice = false;
    bool prevCos = false;
    bool prevCbs = false;
    bool prevPlCos = false;
    bool prevPlCbs = false;

    explicit BaselineStepGuard(PlayLayer* layer) : pl(layer) {
        s_fc.baselineSteppingNow = true;
        bool disableSteps = s_fc.useExternalCbf;
        if (pl) {
            prevPaused = pl->m_isPaused;
            prevPractice = pl->m_isPracticeMode;
            prevPlCos = pl->m_clickOnSteps;
            prevPlCbs = pl->m_clickBetweenSteps;
            pl->m_isPaused = false;
            pl->m_isPracticeMode = false;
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
        syncAnalysisMuteState(true);
    }

    ~BaselineStepGuard() {
        if (auto* fmod = FMODAudioEngine::sharedEngine()) {
            fmod->stopAllEffects();
        }
        if (auto* gm = GameManager::sharedState()) {
            gm->setGameVariable("0176", prevCos);
            gm->setGameVariable("0177", prevCbs);
        }
        if (pl && pl == PlayLayer::get()) {
            pl->m_isPaused = prevPaused;
            pl->m_isPracticeMode = prevPractice;
            pl->m_clickOnSteps = prevPlCos;
            pl->m_clickBetweenSteps = prevPlCbs;
        }
        s_fc.baselineSteppingNow = false;
        s_fc.allowBaselineButton = false;
    }
};

// ============================================================================
// HUD, World Markers & Analysis Progress Banner
// ============================================================================
static void clearWorldMarkers() {
    for (auto& ref : s_fc.worldMarkers) {
        if (auto node = ref.lock()) {
            node->removeFromParent();
        }
    }
    s_fc.worldMarkers.clear();
    s_fc.lastMarkerPos = cocos2d::CCPoint{-99999.f, -99999.f};
    s_fc.markerOverlapStack = 0;
}

static void clearHudNodes() {
    if (s_fc.hudContainer && s_fc.hudContainer->getParent()) s_fc.hudContainer->removeFromParent();
    if (s_fc.bottomRightContainer && s_fc.bottomRightContainer->getParent()) s_fc.bottomRightContainer->removeFromParent();
    if (s_fc.topCenterContainer && s_fc.topCenterContainer->getParent()) s_fc.topCenterContainer->removeFromParent();
    if (s_fc.analyzingBanner && s_fc.analyzingBanner->getParent()) s_fc.analyzingBanner->removeFromParent();

    s_fc.hudContainer = nullptr;
    s_fc.bottomRightContainer = nullptr;
    s_fc.topCenterContainer = nullptr;
    s_fc.hudCountLabels.fill(nullptr);
    s_fc.hudRowGlows.fill(nullptr);
    s_fc.hudMsLabel = nullptr;
    s_fc.hudHzLabel = nullptr;
    s_fc.hudPctLabel = nullptr;
    s_fc.hudRawLabel = nullptr;
    s_fc.hudLevelPctLabel = nullptr;
    s_fc.analyzingBanner = nullptr;
    s_fc.analyzingLabel = nullptr;
    s_fc.analyzingBarFill = nullptr;
    clearWorldMarkers();
}

static cocos2d::CCTexture2D* getSoftGlowTexture() {
    if (s_fc.softGlowTex) return s_fc.softGlowTex.data();
    constexpr int kSz = 32;
    std::array<uint8_t, kSz * kSz * 4> pixels{};
    float half = (kSz - 1) * 0.5f;
    for (int y = 0; y < kSz; ++y) {
        for (int x = 0; x < kSz; ++x) {
            float dx = (static_cast<float>(x) - half) / half;
            float dy = (static_cast<float>(y) - half) / half;
            float r = std::sqrt(dx * dx + dy * dy);
            float a = std::clamp(1.0f - r, 0.0f, 1.0f);
            a = a * a;
            size_t idx = static_cast<size_t>((y * kSz + x) * 4);
            pixels[idx + 0] = 255;
            pixels[idx + 1] = 255;
            pixels[idx + 2] = 255;
            pixels[idx + 3] = static_cast<uint8_t>(a * 255.0f);
        }
    }
    auto* tex = new cocos2d::CCTexture2D();
    if (tex->initWithData(pixels.data(), cocos2d::kCCTexture2DPixelFormat_RGBA8888, kSz, kSz, {static_cast<float>(kSz), static_cast<float>(kSz)})) {
        tex->autorelease();
        s_fc.softGlowTex = tex;
        return tex;
    }
    delete tex;
    return nullptr;
}

static cocos2d::CCNode* createSmallCapsTitleNode() {
    auto* root = cocos2d::CCNode::create();
    if (!root) return nullptr;
    auto* lbl = cocos2d::CCLabelBMFont::create("AXIS COUNTER", "bigFont.fnt");
    if (lbl) {
        lbl->setScale(0.24f);
        lbl->setColor({210, 214, 228});
        lbl->setOpacity(210);
        root->addChild(lbl);
    }
    return root;
}

static void refreshHudNumbersAndStyle() {
    bool isAnalyzingNow = s_fc.analyzing || s_fc.liveSyncAnalyzing;
    bool showLive = s_fc.playbackActive && s_fc.hasCachedData && !isAnalyzingNow;
    bool showBanner = isAnalyzingNow;
    float hudScale = std::clamp(Config::get().getFloat("frame_counter.hud_scale", 1.0f), 0.5f, 2.0f);

    if (s_fc.hudContainer) {
        s_fc.hudContainer->setVisible(showLive);
        s_fc.hudContainer->setScale(hudScale);
    }
    if (s_fc.bottomRightContainer) {
        s_fc.bottomRightContainer->setVisible(showLive);
        s_fc.bottomRightContainer->setScale(hudScale);
    }
    if (s_fc.topCenterContainer) {
        s_fc.topCenterContainer->setVisible(showLive);
        s_fc.topCenterContainer->setScale(hudScale);
    }
    if (s_fc.analyzingBanner) {
        s_fc.analyzingBanner->setVisible(showBanner);
        if (showBanner) {
            auto st = getStatus();
            int pct = static_cast<int>(std::round(st.progress * 100.0f));
            if (s_fc.analyzingLabel) {
                s_fc.analyzingLabel->setString(
                    fmt::format(
                        "{} {} / {} inputs ({}%)",
                        s_fc.liveSyncAnalyzing ? "Live-Sync" : "Analyzing",
                        st.analyzedInputs,
                        st.totalInputs,
                        pct
                    ).c_str()
                );
            }
            if (s_fc.analyzingBarFill) {
                s_fc.analyzingBarFill->setScaleX(std::clamp(st.progress, 0.02f, 1.0f));
            }
        }
    }

    if (!showLive) return;

    for (int i = 0; i < kBucketCount; ++i) {
        if (auto* lbl = s_fc.hudCountLabels[i]) {
            lbl->setString(fmt::format("{}", s_fc.liveStats.bucketCounts[i]).c_str());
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
    if (s_fc.hudLevelPctLabel) {
        float lvlPct = 0.0f;
        if (auto* pl = PlayLayer::get()) {
            lvlPct = std::clamp(pl->getCurrentPercent(), 0.0f, 100.0f);
        }
        s_fc.hudLevelPctLabel->setString(fmt::format("{:.2f}%", lvlPct).c_str());
    }
}

static void ensureHudBuilt(PlayLayer* pl) {
    if (!pl || !pl->m_uiLayer) return;
    if (s_fc.hudContainer && s_fc.hudContainer->getParent()) return;

    clearHudNodes();
    auto winSize = cocos2d::CCDirector::sharedDirector()->getWinSize();

    // 1. Left-side 9-tier bucket stack
    float totalH = kBucketCount * kHudRowStep + 10.0f;
    auto* root = cocos2d::CCNode::create();
    root->setAnchorPoint({0.f, 0.5f});
    root->setContentSize({110.f, totalH});
    root->setPosition({8.f, winSize.height * 0.52f});
    pl->m_uiLayer->addChild(root, 160);
    s_fc.hudContainer = root;

    auto* glowTex = getSoftGlowTexture();
    for (int i = 0; i < kBucketCount; ++i) {
        float y = totalH - 12.0f - static_cast<float>(i) * kHudRowStep;
        if (auto* keyLbl = cocos2d::CCLabelBMFont::create(kBuckets[i].shortLabel, "bigFont.fnt")) {
            keyLbl->setScale(kHudBaseScale);
            keyLbl->setColor(kBuckets[i].color);
            keyLbl->setAnchorPoint({0.f, 0.5f});
            keyLbl->setPosition({kHudLabelColX, y});
            root->addChild(keyLbl, 2);
        }
        if (auto* cntLbl = cocos2d::CCLabelBMFont::create("0", "bigFont.fnt")) {
            cntLbl->setScale(kHudBaseScale);
            cntLbl->setColor(kBuckets[i].color);
            cntLbl->setAnchorPoint({0.f, 0.5f});
            cntLbl->setPosition({kHudCountColX, y});
            root->addChild(cntLbl, 2);
            s_fc.hudCountLabels[i] = cntLbl;
        }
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
    }

    // 2. Bottom-right precision readout (ms / Hz / % / Raw)
    auto* botRoot = cocos2d::CCNode::create();
    botRoot->setAnchorPoint({1.f, 0.f});
    botRoot->setContentSize({110.f, 76.f});
    botRoot->setPosition({winSize.width - 8.f, 8.f});
    pl->m_uiLayer->addChild(botRoot, 161);
    s_fc.bottomRightContainer = botRoot;

    auto mkRightLbl = [&](const char* txt, float y, cocos2d::ccColor3B col) -> cocos2d::CCLabelBMFont* {
        auto* l = cocos2d::CCLabelBMFont::create(txt, "bigFont.fnt");
        if (l) {
            l->setScale(kHudBaseScale * 0.92f);
            l->setColor(col);
            l->setAnchorPoint({1.f, 0.5f});
            l->setPosition({106.f, y});
            botRoot->addChild(l, 2);
        }
        return l;
    };
    s_fc.hudMsLabel = mkRightLbl("0.00ms", 62.f, {220, 224, 240});
    s_fc.hudHzLabel = mkRightLbl("0Hz", 44.f, {175, 215, 255});
    s_fc.hudPctLabel = mkRightLbl("0.00%", 26.f, {120, 255, 160});
    s_fc.hudRawLabel = mkRightLbl("0.00", 8.f, {255, 255, 255});

    // 3. Top-center level % + AXIS COUNTER title
    auto* topRoot = cocos2d::CCNode::create();
    topRoot->setAnchorPoint({0.5f, 1.f});
    topRoot->setContentSize({140.f, 34.f});
    topRoot->setPosition({winSize.width * 0.5f, winSize.height - 4.f});
    pl->m_uiLayer->addChild(topRoot, 162);
    s_fc.topCenterContainer = topRoot;

    if (auto* lvlPct = cocos2d::CCLabelBMFont::create("0.00%", "bigFont.fnt")) {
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

    // 4. Non-blocking analysis progress banner (top-center)
    auto* banner = cocos2d::CCNode::create();
    banner->setAnchorPoint({0.5f, 1.f});
    banner->setContentSize({230.f, 36.f});
    banner->setPosition({winSize.width * 0.5f, winSize.height - 10.f});
    banner->setVisible(false);
    pl->m_uiLayer->addChild(banner, 170);
    s_fc.analyzingBanner = banner;

    if (auto* bg = cocos2d::CCLayerColor::create({16, 18, 28, 210}, 230.f, 36.f)) {
        banner->addChild(bg, 0);
    }
    if (auto* aLbl = cocos2d::CCLabelBMFont::create("Analyzing macro...", "bigFont.fnt")) {
        aLbl->setScale(0.32f);
        aLbl->setColor({240, 244, 255});
        aLbl->setPosition({115.f, 24.f});
        banner->addChild(aLbl, 2);
        s_fc.analyzingLabel = aLbl;
    }
    if (auto* barBg = cocos2d::CCLayerColor::create({42, 46, 66, 230}, 206.f, 6.f)) {
        barBg->setPosition({12.f, 7.f});
        banner->addChild(barBg, 1);
    }
    if (auto* fill = cocos2d::CCSprite::create("square02b_001.png")) {
        fill->setAnchorPoint({0.f, 0.f});
        fill->setColor({110, 210, 255});
        auto sz = fill->getContentSize();
        fill->setScaleY(sz.height > 0.f ? (6.f / sz.height) : 1.f);
        fill->setScaleX(0.02f);
        fill->setPosition({12.f, 7.f});
        // Wrap in container scaled to 206px width so setScaleX(0..1) maps cleanly
        auto* wrap = cocos2d::CCNode::create();
        wrap->setPosition({12.f, 7.f});
        fill->setPosition({0.f, 0.f});
        float baseW = (sz.width > 0.f) ? (206.f / sz.width) : 1.f;
        wrap->setScaleX(baseW);
        wrap->addChild(fill);
        banner->addChild(wrap, 2);
        s_fc.analyzingBarFill = fill;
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
    float dx = pos.x - s_fc.lastMarkerPos.x;
    float dy = pos.y - s_fc.lastMarkerPos.y;
    if ((dx * dx + dy * dy) < 196.0f) {
        s_fc.markerOverlapStack = (s_fc.markerOverlapStack + 1) % 3;
    } else {
        s_fc.markerOverlapStack = 0;
    }
    s_fc.lastMarkerPos = pos;

    cocos2d::CCPoint drawPos = pos;
    if (s_fc.markerOverlapStack == 1) drawPos.y += 14.0f;
    else if (s_fc.markerOverlapStack == 2) drawPos.y -= 14.0f;

    if (auto* ring = PersistentRingNode::create(windowFloat, kBuckets[bucketIdx].color)) {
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
        lbl->setColor({255, 255, 255});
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
                cocos2d::CCFadeOut::create(0.32f),
                cocos2d::CCScaleTo::create(0.32f, 1.35f, 0.80f),
                nullptr
            ),
            cocos2d::CCHide::create(),
            nullptr
        ));
    }
}

static void resetLiveRunState(size_t eventCount) {
    clearWorldMarkers();
    stopActiveBellSfx();
    s_fc.liveStats = FrameCounterStats{};
    s_fc.liveStats.totalShowcaseRaw = s_fc.cachedTotalRaw;
    s_fc.triggeredThisRun.assign(eventCount, false);
    for (int i = 0; i < kBucketCount; ++i) {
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
    for (auto const& entry : s_fc.entries) {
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
        rebuilt.lastWindowMs = (wf / static_cast<float>(kDefaultTps)) * 1000.0f;
        rebuilt.lastWindowHz = std::max(1, static_cast<int>(std::lround(kDefaultTps / std::max(0.05, static_cast<double>(wf)))));
        float rawDelta = computeRawContribution(wf);
        rebuilt.rawPrecision += rawDelta;
        rebuilt.withNerves += rawDelta * computeNervesMultiplier(entry.percent);
    }
    rebuilt.precisionProgressPct = (s_fc.cachedTotalRaw > 1e-5f)
        ? std::clamp((rebuilt.rawPrecision / s_fc.cachedTotalRaw) * 100.0f, 0.0f, 100.0f)
        : 0.0f;
    s_fc.liveStats = rebuilt;
}

static void finishCleanupPlayLayer(PlayLayer* pl, bool triggerShowcaseReset) {
    destroyShadowPlayers();
    syncAnalysisMuteState(false);
    s_fc.dynTrackBaseline.clear();
    s_fc.dynamicObjects.clear();
    s_fc.dynamicObjectsSet.clear();
    s_fc.baselineSchedule.clear();
    for (auto& slot : s_fc.ring) {
        slot.valid = false;
        slot.frame = -1;
        slot.dynObjs.clear();
    }

    if (pl && pl == PlayLayer::get()) {
        if (triggerShowcaseReset && !pl->m_isPaused && !isPauseLayerOpen()) {
            pl->removeAllCheckpoints();
            pl->m_isPracticeMode = false;
            pl->resetLevel();
        } else if (triggerShowcaseReset) {
            s_fc.pendingShowcaseReset = true;
        }
    }
}

// ============================================================================
// Saved Showcases Disk Serialization (.fwc.json)
// ============================================================================
static bool savePlaybackToDisk(
    std::string const& name,
    std::string const& sourceMacro,
    std::vector<ReplayInputEvent> const& events,
    std::vector<FrameWindowEntry> const& entries
) {
    matjson::Value root = matjson::Value::object();
    root["format"] = "axis-fwc-v2";
    root["sourceMacro"] = sourceMacro;

    std::vector<matjson::Value> inArr;
    inArr.reserve(events.size());
    for (auto const& ev : events) {
        matjson::Value it = matjson::Value::object();
        it["f"] = ev.frame;
        it["b"] = ev.button;
        it["p2"] = ev.player2;
        it["d"] = ev.down;
        if (ev.stepOffset > 0.0001) it["o"] = ev.stepOffset;
        inArr.push_back(std::move(it));
    }
    root["inputs"] = std::move(inArr);

    std::vector<matjson::Value> winArr;
    winArr.reserve(entries.size());
    for (auto const& e : entries) {
        matjson::Value it = matjson::Value::object();
        it["i"] = static_cast<int>(e.eventIndex);
        it["f"] = e.frame;
        it["o"] = e.stepOffset;
        it["d"] = e.down;
        it["p2"] = e.player2;
        it["b"] = e.button;
        it["pct"] = e.percent;
        it["e"] = e.earlyFrames;
        it["l"] = e.lateFrames;
        it["w"] = e.window;
        it["wf"] = e.windowFloat;
        it["ex"] = e.excluded;
        winArr.push_back(std::move(it));
    }
    root["windows"] = std::move(winArr);

    auto path = getPlaybacksDir() / (sanitizeFilename(name) + ".fwc.json");
    return writeTextAtomic(path, root.dump(matjson::NO_INDENTATION));
}

static bool loadPlaybackFromDisk(
    std::string const& name,
    std::string& outSourceMacro,
    std::vector<ReplayInputEvent>& outEvents,
    std::vector<FrameWindowEntry>& outEntries
) {
    auto path = getPlaybacksDir() / (sanitizeFilename(name) + ".fwc.json");
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) return false;
    std::string txt((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    auto parsed = matjson::parse(txt);
    if (!parsed.isOk() || !parsed.unwrap().isObject()) return false;
    auto const& root = parsed.unwrap();

    outSourceMacro = root.contains("sourceMacro") ? root["sourceMacro"].asString().unwrapOr("") : "";
    outEvents.clear();
    outEntries.clear();

    if (root.contains("inputs") && root["inputs"].isArray()) {
        for (auto const& it : root["inputs"].asArray().unwrap()) {
            if (!it.isObject()) continue;
            ReplayInputEvent ev;
            ev.frame = static_cast<int>(it["f"].asInt().unwrapOr(0));
            ev.button = static_cast<int>(it["b"].asInt().unwrapOr(1));
            ev.player2 = it["p2"].asBool().unwrapOr(false);
            ev.down = it["d"].asBool().unwrapOr(true);
            ev.stepOffset = it.contains("o") ? it["o"].asDouble().unwrapOr(0.0) : 0.0;
            outEvents.push_back(ev);
        }
    }
    if (root.contains("windows") && root["windows"].isArray()) {
        for (auto const& it : root["windows"].asArray().unwrap()) {
            if (!it.isObject()) continue;
            FrameWindowEntry e;
            e.eventIndex = static_cast<size_t>(std::max<int64_t>(0, it["i"].asInt().unwrapOr(0)));
            e.frame = static_cast<int>(it["f"].asInt().unwrapOr(0));
            e.stepOffset = it.contains("o") ? it["o"].asDouble().unwrapOr(0.0) : 0.0;
            e.down = it["d"].asBool().unwrapOr(true);
            e.player2 = it["p2"].asBool().unwrapOr(false);
            e.button = static_cast<int>(it["b"].asInt().unwrapOr(1));
            e.percent = static_cast<float>(it["pct"].asDouble().unwrapOr(0.0));
            e.earlyFrames = static_cast<int>(it["e"].asInt().unwrapOr(0));
            e.lateFrames = static_cast<int>(it["l"].asInt().unwrapOr(0));
            e.window = static_cast<int>(it["w"].asInt().unwrapOr(0));
            e.windowFloat = static_cast<float>(it["wf"].asDouble().unwrapOr(static_cast<double>(e.window)));
            e.excluded = it["ex"].asBool().unwrapOr(false);
            outEntries.push_back(e);
        }
    }
    return !outEvents.empty();
}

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

} // anonymous namespace

// ============================================================================
// Public API Implementation
// ============================================================================
int bucketIndexForWindow(float windowFloat) {
    if (!std::isfinite(windowFloat) || windowFloat <= 0.0f ||
        windowFloat > static_cast<float>(kMaxTrackedWindow) + 0.001f) {
        return -1;
    }
    if (windowFloat <= 1.001f) return static_cast<int>(FrameWindowBucket::W0to1);
    if (windowFloat <= 2.001f) return static_cast<int>(FrameWindowBucket::W1to2);
    if (windowFloat <= 3.001f) return static_cast<int>(FrameWindowBucket::W2to3);
    if (windowFloat <= 4.001f) return static_cast<int>(FrameWindowBucket::W3to4);
    if (windowFloat <= 5.001f) return static_cast<int>(FrameWindowBucket::W4to5);
    if (windowFloat <= 6.001f) return static_cast<int>(FrameWindowBucket::W5to6);
    if (windowFloat <= 8.001f) return static_cast<int>(FrameWindowBucket::W6to8);
    if (windowFloat <  10.001f) return static_cast<int>(FrameWindowBucket::Lt10);
    return static_cast<int>(FrameWindowBucket::Le12);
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

    if (s_fc.analyzing || s_fc.liveSyncAnalyzing) {
        cancelAnalysis();
    }

    clearWorldMarkers();
    stopActiveBellSfx();
    destroyShadowPlayers();

    s_fc.entries.clear();
    s_fc.eventToEntryIdx.clear();
    s_fc.jobs.clear();
    s_fc.baselineSchedule.clear();
    s_fc.dynTrackBaseline.clear();
    s_fc.dynamicObjects.clear();
    s_fc.dynamicObjectsSet.clear();
    for (auto& slot : s_fc.ring) {
        slot.valid = false;
        slot.frame = -1;
        slot.dynObjs.clear();
    }

    auto const& fast = Config::get().fast();
    s_fc.activeTps = fast.physicsTpsEnabled ? static_cast<double>(std::clamp(fast.physicsTps, 60, 3600)) : kDefaultTps;
    s_fc.useExternalCbf = isExternalCbfModActive();
    s_fc.useVanillaCbs = !s_fc.useExternalCbf && isVanillaCbsActive();
    s_fc.macroHasSubFrame = false;

    if (s_fc.pendingAnalyzeMacroName.empty()) {
        s_fc.sourceMacroName = Config::get().getString("replay.filename", "axis_replay");
    } else {
        s_fc.sourceMacroName = s_fc.pendingAnalyzeMacroName;
        s_fc.pendingAnalyzeMacroName.clear();
    }
    if (s_fc.sourceMacroName.empty()) s_fc.sourceMacroName = "axis_replay";

    int maxFrame = 0;
    s_fc.baselineSchedule.reserve(evs.size());
    for (size_t i = 0; i < evs.size(); ++i) {
        auto const& ev = evs[i];
        if (ev.frame > maxFrame) maxFrame = ev.frame;
        double off = std::clamp(ev.stepOffset, 0.0, 0.999);
        if (off > 0.005) s_fc.macroHasSubFrame = true;
        s_fc.baselineSchedule.push_back({
            ev.frame,
            off,
            ev.down,
            std::clamp(ev.button, 1, 3),
            ev.player2,
            i
        });
    }
    std::stable_sort(s_fc.baselineSchedule.begin(), s_fc.baselineSchedule.end(), [](BaselineEvent const& a, BaselineEvent const& b) {
        if (a.frame != b.frame) return a.frame < b.frame;
        if (std::abs(a.stepOffset - b.stepOffset) > 1e-4) return a.stepOffset < b.stepOffset;
        return a.origIdx < b.origIdx;
    });

    s_fc.baselineLastInputFrame = maxFrame;
    s_fc.baselineTargetTick = maxFrame + kBaselineTailTicks;

    // Build deterministic job list (both clicks and releases supported!)
    bool hasDown[2][4]{};
    s_fc.jobs.reserve(evs.size());
    for (size_t i = 0; i < evs.size(); ++i) {
        auto const& ev = evs[i];
        int pIdx = ev.player2 ? 1 : 0;
        int btn = std::clamp(ev.button, 1, 3);

        ProbeJob job;
        job.eventIndex = i;
        job.eventFrame = ev.frame;
        job.eventStepOffset = std::clamp(ev.stepOffset, 0.0, 0.999);
        job.down = ev.down;
        job.player2 = ev.player2;
        job.button = btn;
        job.snapFrame = std::max(0, ev.frame - kSnapLeadTicks);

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
            for (int p = static_cast<int>(i) - 1; p >= 0; --p) {
                auto const& pe = evs[static_cast<size_t>(p)];
                if (pe.player2 == ev.player2 && std::clamp(pe.button, 1, 3) == btn && pe.down != ev.down) {
                    job.prevOppFrame = pe.frame;
                    break;
                }
            }
            for (size_t n = i + 1; n < evs.size(); ++n) {
                auto const& ne = evs[n];
                if (ne.player2 != ev.player2 || std::clamp(ne.button, 1, 3) != btn) continue;
                if (job.nextSamePlayerFrame < 0 && ne.frame > ev.frame) {
                    job.nextSamePlayerFrame = ne.frame;
                }
                if (job.nextOppFrame < 0 && ne.down != ev.down && ne.frame > ev.frame) {
                    job.nextOppFrame = ne.frame;
                }
                if (job.nextSamePlayerDownFrame < 0 && ne.down && ne.frame > ev.frame) {
                    job.nextSamePlayerDownFrame = ne.frame;
                }
                if (job.nextSamePlayerFrame >= 0 && job.nextOppFrame >= 0 && job.nextSamePlayerDownFrame >= 0) {
                    break;
                }
            }
        }
        s_fc.jobs.push_back(job);
    }

    s_fc.analyzing = true;
    s_fc.liveSyncAnalyzing = false;
    s_fc.liveSyncResetting = false;
    s_fc.baselineStarted = false;
    s_fc.baselineSteppingNow = false;
    s_fc.baselineInSecondHalf = false;
    s_fc.baselineDead = false;
    s_fc.baselineReachedEnd = false;
    s_fc.baselineDeathTick = -1;
    s_fc.baselineFrame = 0;
    s_fc.baselineEventCursor = 0;
    s_fc.baselineStuckBatches = 0;
    s_fc.nextHorizonCheckIdx = 0;
    s_fc.nextProbeIdx = 0;
    s_fc.probedCount = 0;
    s_fc.verifyZeroFailures = 0;
    s_fc.verifyZeroDriftWarnings = 0;
    s_fc.playbackActive = false;
    s_fc.pendingShowcaseReset = false;
    s_fc.boundPlayLayer = pl;
    s_fc.boundLevelId = pl->m_level ? static_cast<uint64_t>(pl->m_level->m_levelID.value()) : 0;

    ensureHudBuilt(pl);
    refreshHudNumbersAndStyle();

    log::info(
        "[FrameCounter] Analysis started: macro='{}' events={} jobs={} targetTick={} tps={:.0f} extCbf={} cbs={}",
        s_fc.sourceMacroName,
        evs.size(),
        s_fc.jobs.size(),
        s_fc.baselineTargetTick,
        s_fc.activeTps,
        s_fc.useExternalCbf ? 1 : 0,
        s_fc.useVanillaCbs ? 1 : 0
    );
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
    s_fc.pendingAnalyzeMacroName = macroName;
    startAnalysis();
}

void cancelAnalysis() {
    bool wasAnalyzing = s_fc.analyzing || s_fc.liveSyncAnalyzing;
    if (wasAnalyzing) {
        log::info(
            "[FrameCounter] Analysis canceled @ baselineFrame={} probed={}/{} liveSync={}",
            s_fc.baselineFrame,
            s_fc.probedCount,
            s_fc.jobs.size(),
            s_fc.liveSyncAnalyzing ? 1 : 0
        );
    }
    s_fc.analyzing = false;
    s_fc.liveSyncAnalyzing = false;
    s_fc.liveSyncResetting = false;
    s_fc.baselineStarted = false;
    s_fc.baselineSteppingNow = false;
    s_fc.baselineInSecondHalf = false;
    s_fc.shadowSimulating = false;
    s_fc.shadowDead = false;
    restoreTrialOrbActivations();
    s_fc.jobs.clear();
    finishCleanupPlayLayer(s_fc.boundPlayLayer, false);
    s_fc.boundPlayLayer = nullptr;
    if (wasAnalyzing) {
        refreshHudNumbersAndStyle();
    }
}

void clearAnalysis() {
    cancelAnalysis();
    clearWorldMarkers();
    stopActiveBellSfx();
    s_fc.entries.clear();
    s_fc.eventToEntryIdx.clear();
    s_fc.hasCachedData = false;
    s_fc.playbackActive = false;
    s_fc.pendingShowcaseReset = false;
    s_fc.cachedTotalRaw = 0.0f;
    s_fc.activePlaybackName.clear();
    s_fc.liveStats = FrameCounterStats{};
    s_fc.triggeredThisRun.clear();
    refreshHudNumbersAndStyle();
}

void invalidateCache() {
    if (s_fc.analyzing || s_fc.liveSyncAnalyzing) cancelAnalysis();
    clearWorldMarkers();
    stopActiveBellSfx();
    s_fc.entries.clear();
    s_fc.eventToEntryIdx.clear();
    s_fc.hasCachedData = false;
    s_fc.playbackActive = false;
    s_fc.pendingShowcaseReset = false;
    s_fc.cachedTotalRaw = 0.0f;
    s_fc.activePlaybackName.clear();
    s_fc.liveStats = FrameCounterStats{};
    s_fc.triggeredThisRun.clear();
    refreshHudNumbersAndStyle();
}

static void finalizeShowcaseAnalysis(
    PlayLayer* pl,
    bool reachedEnd,
    bool partialDeath,
    int deathTick,
    bool triggerShowcaseReset
) {
    auto const& evs = getRuntimeState().replayEvents;

    log::info(
        "[FrameCounter] Clean analysis finished: ticks={}, reachedEnd={}, dead={}, deathTick={}, jobs={}, probed={}, vzFail={}, dynObjs={}",
        s_fc.baselineFrame,
        reachedEnd ? 1 : 0,
        partialDeath ? 1 : 0,
        deathTick,
        s_fc.jobs.size(),
        s_fc.probedCount,
        s_fc.verifyZeroFailures,
        s_fc.dynamicObjects.size()
    );

    s_fc.analyzing = false;
    s_fc.liveSyncAnalyzing = false;
    s_fc.liveSyncResetting = false;
    s_fc.baselineStarted = false;
    s_fc.baselineSteppingNow = false;
    s_fc.baselineInSecondHalf = false;
    s_fc.shadowSimulating = false;
    s_fc.shadowDead = false;
    s_fc.jobs.clear();

    recomputeRawTotalsForEntries(s_fc.entries, s_fc.cachedTotalRaw);

    s_fc.hasCachedData = true;
    s_fc.playbackActive = true;
    s_fc.pendingShowcaseReset = !triggerShowcaseReset;
    s_fc.liveStats = FrameCounterStats{};
    s_fc.liveStats.totalShowcaseRaw = s_fc.cachedTotalRaw;
    s_fc.triggeredThisRun.assign(evs.size(), false);

    std::string baseName = sanitizeFilename(s_fc.sourceMacroName.empty() ? "showcase" : s_fc.sourceMacroName);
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

    finishCleanupPlayLayer(pl, triggerShowcaseReset);
    s_fc.boundPlayLayer = nullptr;
    refreshHudNumbersAndStyle();

    auto stats = getCachedMacroStats();
    if (partialDeath) {
        showQuickToast(
            fmt::format("Showcase '{}' partial ({} timings, Baseline died @ {}f)", outName, stats.analyzedCount, deathTick),
            ToastIcon::Warning,
            1.6f
        );
    } else {
        showQuickToast(
            fmt::format("Showcase '{}' ready ({} timings, {:.2f} raw)", outName, stats.analyzedCount, s_fc.cachedTotalRaw),
            ToastIcon::Success,
            1.35f
        );
    }
}

static void transitionToLiveSync(PlayLayer* pl, int earlyDeathTick) {
    if (!pl) return;

    int rewindFloor = std::max(0, earlyDeathTick - 160);
    size_t resumeIdx = 0;
    while (resumeIdx < s_fc.jobs.size() &&
           s_fc.jobs[resumeIdx].eventFrame < rewindFloor &&
           s_fc.jobs[resumeIdx].probed) {
        resumeIdx++;
    }

    size_t cutEventIdx = (resumeIdx < s_fc.jobs.size()) ? s_fc.jobs[resumeIdx].eventIndex : SIZE_MAX;
    std::vector<FrameWindowEntry> keptEntries;
    keptEntries.reserve(s_fc.entries.size());
    s_fc.eventToEntryIdx.clear();
    for (auto const& e : s_fc.entries) {
        if (e.eventIndex < cutEventIdx) {
            s_fc.eventToEntryIdx[e.eventIndex] = keptEntries.size();
            keptEntries.push_back(e);
        }
    }
    s_fc.entries = std::move(keptEntries);

    for (size_t j = resumeIdx; j < s_fc.jobs.size(); ++j) {
        s_fc.jobs[j].horizonResolved = false;
        s_fc.jobs[j].horizonFrame = -1;
        s_fc.jobs[j].probed = false;
    }

    s_fc.nextHorizonCheckIdx = resumeIdx;
    s_fc.nextProbeIdx = resumeIdx;
    s_fc.probedCount = static_cast<int>(resumeIdx);

    s_fc.analyzing = false;
    s_fc.baselineStarted = false;
    s_fc.baselineSteppingNow = false;
    s_fc.baselineInSecondHalf = false;
    s_fc.baselineDead = false;
    s_fc.baselineReachedEnd = false;
    s_fc.baselineDeathTick = -1;
    s_fc.baselineEventCursor = 0;
    s_fc.baselineStuckBatches = 0;
    s_fc.shadowSimulating = false;
    s_fc.shadowDead = false;

    destroyShadowPlayers();
    syncAnalysisMuteState(false);
    s_fc.dynTrackBaseline.clear();
    s_fc.dynamicObjects.clear();
    s_fc.dynamicObjectsSet.clear();
    for (auto& slot : s_fc.ring) {
        slot.valid = false;
        slot.frame = -1;
        slot.dynObjs.clear();
    }

    Config::get().setInt("replay.state", 2);
    Config::get().markDirty();

    s_fc.liveSyncAnalyzing = true;
    s_fc.liveSyncResetting = true;
    pl->removeAllCheckpoints();
    pl->m_isPracticeMode = false;
    pl->resetLevel();
    s_fc.liveSyncResetting = false;

    s_fc.baselineFrame = 0;
    captureTickSnapshot(pl, 0);

    ensureHudBuilt(pl);
    refreshHudNumbersAndStyle();

    log::info(
        "[FrameCounter] Fast Baseline stopped early @ {}f -> switching to Live-Sync Analysis (keeping {}/{} pre-diverged jobs)",
        earlyDeathTick,
        resumeIdx,
        s_fc.jobs.size()
    );
    showQuickToast("Live-Sync continuation active (playing run to finish analysis)", ToastIcon::Info, 1.8f);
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

    bool needLiveSyncFallback = false;
    int fallbackDeathTick = -1;

    {
        BaselineStepGuard guard(pl);

        if (!s_fc.baselineStarted) {
            pl->removeAllCheckpoints();
            pl->m_isPracticeMode = false;
            pl->resetLevel();
            pl->m_started = true;
            pl->m_resumeTimer = 0;
            pl->m_extraDelta = 0.0;
            if (pl->m_player1) pl->m_player1->m_isDead = false;
            if (pl->m_player2) pl->m_player2->m_isDead = false;
            s_fc.baselineFrame = 0;
            s_fc.baselineInSecondHalf = false;
            s_fc.baselineEventCursor = 0;
            captureTickSnapshot(pl, 0);
            s_fc.baselineStarted = true;
        }

        // Advance Baseline cleanly 1 physics tick per step,
        // probing any jobs that have reached their short horizon immediately after each tick!
        while (true) {
            if (s_fc.baselineDead &&
                s_fc.nextProbeIdx < s_fc.jobs.size() &&
                s_fc.baselineDeathTick < s_fc.baselineLastInputFrame) {
                needLiveSyncFallback = true;
                fallbackDeathTick = s_fc.baselineDeathTick;
                break;
            }

            // 1. Probe any ready jobs (whose horizonFrame has been reached, or forceExcluded)
            while (s_fc.nextProbeIdx < s_fc.jobs.size()) {
                auto& job = s_fc.jobs[s_fc.nextProbeIdx];
                if (job.forceExcluded) {
                    probeSingleJob(pl, job);
                    s_fc.nextProbeIdx++;
                    continue;
                }
                if (s_fc.baselineDead) {
                    // Baseline died near end of macro (no remaining inputs after death)
                    if (job.eventFrame >= s_fc.baselineDeathTick) {
                        s_fc.nextProbeIdx = s_fc.jobs.size();
                        break;
                    }
                    if (!job.horizonResolved) {
                        job.horizonResolved = true;
                        job.horizonFrame = std::min(job.eventFrame + kContinuousFixedHorizon, s_fc.baselineDeathTick - 1);
                    } else {
                        job.horizonFrame = std::min(job.horizonFrame, s_fc.baselineDeathTick - 1);
                    }
                    probeSingleJob(pl, job);
                    s_fc.nextProbeIdx++;
                    if (elapsedMs() >= kStepBudgetMs) {
                        refreshHudNumbersAndStyle();
                        return;
                    }
                    continue;
                }
                if (s_fc.baselineReachedEnd) {
                    if (!job.horizonResolved) {
                        job.horizonResolved = true;
                        job.horizonFrame = s_fc.baselineFrame;
                    } else {
                        job.horizonFrame = std::min(job.horizonFrame, s_fc.baselineFrame);
                    }
                    probeSingleJob(pl, job);
                    s_fc.nextProbeIdx++;
                    if (elapsedMs() >= kStepBudgetMs) {
                        refreshHudNumbersAndStyle();
                        return;
                    }
                    continue;
                }
                if (!job.horizonResolved || s_fc.baselineFrame < job.horizonFrame) {
                    break;
                }
                probeSingleJob(pl, job);
                s_fc.nextProbeIdx++;
                if (elapsedMs() >= kStepBudgetMs) {
                    refreshHudNumbersAndStyle();
                    return;
                }
            }

            // Done if all jobs probed and Baseline finished or died
            if (s_fc.nextProbeIdx >= s_fc.jobs.size() &&
                (s_fc.baselineDead || s_fc.baselineReachedEnd || s_fc.baselineFrame >= s_fc.baselineTargetTick)) {
                break;
            }
            if (s_fc.baselineDead || s_fc.baselineReachedEnd || s_fc.baselineFrame >= s_fc.baselineTargetTick) {
                if (s_fc.nextProbeIdx >= s_fc.jobs.size()) break;
                continue;
            }

            // 2. Step Baseline forward by 1 exact physics tick (GJBaseGameLayer::update already invokes postUpdate internally)
            int prevFrame = s_fc.baselineFrame;
            double tw = std::clamp(static_cast<double>(pl->m_gameState.m_timeWarp), 0.05, 1.0);
            float stepDt = static_cast<float>((1.0 / s_fc.activeTps) * tw);
            pl->m_started = true;
            pl->m_resumeTimer = 0;
            pl->update(stepDt);

            if (pl->m_player1->m_isDead ||
                (pl->m_gameState.m_isDualMode && pl->m_player2 && pl->m_player2->m_isDead)) {
                s_fc.baselineDead = true;
                if (s_fc.baselineDeathTick < 0) s_fc.baselineDeathTick = s_fc.baselineFrame;
                if (s_fc.nextProbeIdx < s_fc.jobs.size() &&
                    s_fc.baselineDeathTick < s_fc.baselineLastInputFrame) {
                    needLiveSyncFallback = true;
                    fallbackDeathTick = s_fc.baselineDeathTick;
                    break;
                }
            }
            if (pl->m_hasCompletedLevel) {
                s_fc.baselineReachedEnd = true;
            }
            if (s_fc.baselineFrame == prevFrame) {
                if (++s_fc.baselineStuckBatches >= 90) {
                    s_fc.baselineDead = true;
                    if (s_fc.baselineDeathTick < 0) s_fc.baselineDeathTick = s_fc.baselineFrame;
                    break;
                }
            } else {
                s_fc.baselineStuckBatches = 0;
            }

            if (elapsedMs() >= kStepBudgetMs) {
                refreshHudNumbersAndStyle();
                return;
            }
        }
    }

    if (needLiveSyncFallback ||
        (s_fc.baselineDead &&
         s_fc.nextProbeIdx < s_fc.jobs.size() &&
         s_fc.baselineDeathTick < s_fc.baselineLastInputFrame)) {
        transitionToLiveSync(pl, (fallbackDeathTick >= 0) ? fallbackDeathTick : s_fc.baselineDeathTick);
        return;
    }

    finalizeShowcaseAnalysis(pl, s_fc.baselineReachedEnd, s_fc.baselineDead, s_fc.baselineDeathTick, true);
}

// ============================================================================
// Baseline Physics Command Hooks (1:1 Same Clock as Live Playback)
// ============================================================================
bool isAnalyzing() {
    return s_fc.analyzing || s_fc.liveSyncAnalyzing;
}

bool isLiveSyncAnalyzing() {
    return s_fc.liveSyncAnalyzing;
}

bool isBaselineStepping() {
    return s_fc.baselineSteppingNow;
}

bool isShadowSimulating() {
    return s_fc.shadowSimulating;
}

bool isShadowSimPlayer(void* playerPtr) {
    if (!playerPtr) return false;
    return (playerPtr == static_cast<void*>(s_fc.shadowP1)) ||
           (playerPtr == static_cast<void*>(s_fc.shadowP2));
}

bool shouldAllowBaselineButton() {
    return s_fc.allowBaselineButton;
}

void onBaselinePreCommands(void* bglPtr, float dt, bool isHalfTick, bool isLastTick) {
    if (!s_fc.baselineSteppingNow || s_fc.shadowSimulating || !bglPtr || dt <= 0.0f) return;
    (void)isLastTick;

    auto* bgl = static_cast<GJBaseGameLayer*>(bglPtr);
    bool isFirstHalfOnly = (isHalfTick && !s_fc.baselineInSecondHalf);
    bool isSecondHalf = (isHalfTick && s_fc.baselineInSecondHalf);

    if (!isSecondHalf) {
        clearAnalysisCbfInputs();
    }
    if (s_fc.baselineDead || s_fc.baselineReachedEnd) return;

    int nextTick = s_fc.baselineFrame + 1;
    bool twoPlayer = (bgl->m_levelSettings && bgl->m_levelSettings->m_twoPlayerMode && bgl->m_gameState.m_isDualMode);
    bool pressedThisTick[2][4]{};

    while (s_fc.baselineEventCursor < s_fc.baselineSchedule.size() &&
           s_fc.baselineSchedule[s_fc.baselineEventCursor].frame <= nextTick) {
        auto const& ev = s_fc.baselineSchedule[s_fc.baselineEventCursor];
        if (isFirstHalfOnly && ev.frame == nextTick && ev.stepOffset >= 0.25) {
            break;
        }
        bool p2 = twoPlayer && ev.player2;
        int pIdx = p2 ? 1 : 0;
        int btn = std::clamp(ev.button, 1, 3);
        bool isCbf = (!isHalfTick && s_fc.useExternalCbf && ev.frame == nextTick && ev.stepOffset > 0.005);

        if (isCbf) {
            pushAnalysisCbfInput(ev.stepOffset, ev.down, btn, !p2);
        } else if (!isSecondHalf || ev.frame <= nextTick) {
            if (ev.frame == nextTick && !ev.down && pressedThisTick[pIdx][btn]) {
                break;
            }
            if (ev.down) pressedThisTick[pIdx][btn] = true;
            s_fc.allowBaselineButton = true;
            bgl->GJBaseGameLayer::handleButton(ev.down, btn, !p2);
            s_fc.allowBaselineButton = false;
        }
        s_fc.baselineEventCursor++;
    }
}

void onBaselinePostCommands(void* bglPtr, float dt, bool isHalfTick, bool isLastTick) {
    if (!s_fc.baselineSteppingNow || s_fc.shadowSimulating || !bglPtr || dt <= 0.0f) return;
    (void)isLastTick;

    if (isHalfTick && !s_fc.baselineInSecondHalf) {
        s_fc.baselineInSecondHalf = true;
        return;
    }
    s_fc.baselineInSecondHalf = false;

    auto* pl = PlayLayer::get();
    if (!pl || static_cast<GJBaseGameLayer*>(pl) != bglPtr || !pl->m_player1) return;

    s_fc.baselineFrame++;
    int t = s_fc.baselineFrame;
    captureTickSnapshot(pl, t);

    // Resolve short survival horizons once Baseline reaches each input's exact frame
    while (s_fc.nextHorizonCheckIdx < s_fc.jobs.size() &&
           s_fc.jobs[s_fc.nextHorizonCheckIdx].eventFrame <= t) {
        resolveJobHorizonAtInputFrame(pl, s_fc.jobs[s_fc.nextHorizonCheckIdx]);
        s_fc.nextHorizonCheckIdx++;
    }
}

void onBaselinePlayerDestroyed(void* playerPtr, void* objectPtr) {
    if (!s_fc.baselineSteppingNow || s_fc.shadowSimulating) return;
    if (!s_fc.baselineDead) {
        s_fc.baselineDead = true;
        s_fc.baselineDeathTick = s_fc.baselineFrame + 1;
        auto* p = static_cast<PlayerObject*>(playerPtr);
        auto* obj = static_cast<GameObject*>(objectPtr);
        auto* pl = PlayLayer::get();
        float g1 = (pl && pl->m_groundLayer) ? pl->m_groundLayer->getPositionY() : -9999.f;
        float g2 = (pl && pl->m_groundLayer2) ? pl->m_groundLayer2->getPositionY() : -9999.f;
        bool flyG = pl ? pl->m_gameState.m_flyGroundActive : false;
        log::warn(
            "[FrameCounter] Baseline died cleanly @ tick={} pos=({:.1f},{:.1f}) spd={:.2f} mode=0x{:x} g1={:.1f} g2={:.1f} flyG={} objID={} objPos=({:.1f},{:.1f})",
            s_fc.baselineDeathTick,
            p ? p->getPositionX() : 0.0f,
            p ? p->getPositionY() : 0.0f,
            p ? p->m_playerSpeed : 0.0f,
            encodeSinglePlayerMode(p),
            g1, g2, flyG ? 1 : 0,
            obj ? obj->m_objectID : -1,
            obj ? static_cast<float>(obj->m_positionX) : 0.0f,
            obj ? static_cast<float>(obj->m_positionY) : 0.0f
        );
    }
}

void onBaselineReachedEnd() {
    if (!s_fc.baselineSteppingNow || s_fc.shadowSimulating) return;
    s_fc.baselineReachedEnd = true;
}

void onShadowPlayerDestroyed(void* playerPtr, void* objectPtr) {
    if (!s_fc.shadowSimulating) return;
    if (auto* p = static_cast<PlayerObject*>(playerPtr)) {
        p->m_isDead = true;
        s_fc.shadowLastDeathX = p->getPositionX();
        s_fc.shadowLastDeathY = p->getPositionY();
    }
    if (auto* obj = static_cast<GameObject*>(objectPtr)) {
        if (reinterpret_cast<std::uintptr_t>(obj) >= 0x10000) {
            s_fc.shadowLastDeathObjId = obj->m_objectID;
        }
    }
    s_fc.shadowDead = true;
}

void onLiveAnalysisTick(void* bglPtr, int tick) {
    if (!s_fc.liveSyncAnalyzing || s_fc.liveSyncResetting || s_fc.shadowSimulating || s_fc.baselineSteppingNow || !bglPtr) {
        return;
    }
    auto* pl = PlayLayer::get();
    if (!pl || static_cast<GJBaseGameLayer*>(pl) != bglPtr || pl != s_fc.boundPlayLayer || !pl->m_player1) {
        return;
    }
    if (pl->m_player1->m_isDead ||
        (pl->m_gameState.m_isDualMode && pl->m_player2 && pl->m_player2->m_isDead)) {
        return;
    }
    if (tick <= s_fc.baselineFrame) {
        return;
    }

    s_fc.baselineFrame = tick;
    captureTickSnapshot(pl, tick);

    while (s_fc.nextHorizonCheckIdx < s_fc.jobs.size() &&
           s_fc.jobs[s_fc.nextHorizonCheckIdx].eventFrame <= tick) {
        resolveJobHorizonAtInputFrame(pl, s_fc.jobs[s_fc.nextHorizonCheckIdx]);
        s_fc.nextHorizonCheckIdx++;
    }

    using Clock = std::chrono::steady_clock;
    auto tStart = Clock::now();
    auto elapsedMs = [&]() {
        return std::chrono::duration<double, std::milli>(Clock::now() - tStart).count();
    };

    while (s_fc.nextProbeIdx < s_fc.jobs.size()) {
        auto& job = s_fc.jobs[s_fc.nextProbeIdx];
        if (job.forceExcluded) {
            probeSingleJob(pl, job);
            s_fc.nextProbeIdx++;
            continue;
        }
        if (!job.horizonResolved || tick < job.horizonFrame) {
            break;
        }
        bool urgent = (tick - job.snapFrame) >= (static_cast<int>(s_fc.ring.size()) - 32);
        if (!urgent && elapsedMs() >= 14.0) {
            break;
        }
        probeSingleJob(pl, job);
        s_fc.nextProbeIdx++;
    }

    if (s_fc.nextProbeIdx >= s_fc.jobs.size()) {
        finalizeShowcaseAnalysis(pl, true, false, -1, true);
        return;
    }

    if (pl->m_hasCompletedLevel) {
        onLiveAnalysisReachedEnd(pl);
        return;
    }

    refreshHudNumbersAndStyle();
}

void onLiveAnalysisReachedEnd(void* playLayerPtr) {
    if (!s_fc.liveSyncAnalyzing || s_fc.liveSyncResetting || s_fc.shadowSimulating) return;
    auto* pl = static_cast<PlayLayer*>(playLayerPtr);
    if (!pl || pl != s_fc.boundPlayLayer || !pl->m_player1) return;

    while (s_fc.nextHorizonCheckIdx < s_fc.jobs.size() &&
           s_fc.jobs[s_fc.nextHorizonCheckIdx].eventFrame <= s_fc.baselineFrame) {
        resolveJobHorizonAtInputFrame(pl, s_fc.jobs[s_fc.nextHorizonCheckIdx]);
        s_fc.nextHorizonCheckIdx++;
    }
    while (s_fc.nextProbeIdx < s_fc.jobs.size()) {
        auto& job = s_fc.jobs[s_fc.nextProbeIdx];
        if (!job.horizonResolved) {
            job.horizonResolved = true;
            job.horizonFrame = s_fc.baselineFrame;
        } else {
            job.horizonFrame = std::min(job.horizonFrame, s_fc.baselineFrame);
        }
        if (job.horizonFrame <= job.eventFrame) {
            job.forceExcluded = true;
        }
        probeSingleJob(pl, job);
        s_fc.nextProbeIdx++;
    }

    finalizeShowcaseAnalysis(pl, true, false, -1, true);
}

void onLiveAnalysisPlayerDestroyed(void* playLayerPtr, void* playerPtr, void* objectPtr, int tick) {
    (void)playerPtr;
    if (!s_fc.liveSyncAnalyzing || s_fc.liveSyncResetting || s_fc.shadowSimulating) return;
    auto* pl = static_cast<PlayLayer*>(playLayerPtr);
    if (!pl || pl != s_fc.boundPlayLayer) return;

    int deathTick = std::max(s_fc.baselineFrame + 1, tick);
    auto* obj = static_cast<GameObject*>(objectPtr);
    log::warn(
        "[FrameCounter] Live-Sync died @ tick={} objID={}",
        deathTick,
        (obj && reinterpret_cast<std::uintptr_t>(obj) >= 0x10000) ? obj->m_objectID : -1
    );

    s_fc.baselineDead = true;
    s_fc.baselineDeathTick = deathTick;

    while (s_fc.nextProbeIdx < s_fc.jobs.size()) {
        auto& job = s_fc.jobs[s_fc.nextProbeIdx];
        if (job.forceExcluded) {
            probeSingleJob(pl, job);
            s_fc.nextProbeIdx++;
            continue;
        }
        if (job.eventFrame >= deathTick) {
            break;
        }
        if (!job.horizonResolved) {
            job.horizonResolved = true;
            job.horizonFrame = std::min(job.eventFrame + kContinuousFixedHorizon, deathTick - 1);
        } else {
            job.horizonFrame = std::min(job.horizonFrame, deathTick - 1);
        }
        probeSingleJob(pl, job);
        s_fc.nextProbeIdx++;
    }

    bool allDone = (s_fc.nextProbeIdx >= s_fc.jobs.size()) || (deathTick > s_fc.baselineLastInputFrame);
    finalizeShowcaseAnalysis(pl, allDone, !allDone, deathTick, false);
    s_fc.pendingShowcaseReset = true;
}

void filterShadowCollisionObjects(void* bglPtr, void* playerPtr, void* srcVecPtr, int objectCount, void* outVecPtr) {
    filterShadowCollisionObjectsImpl(bglPtr, playerPtr, srcVecPtr, objectCount, outVecPtr);
}

// ============================================================================
// Showcase Library API
// ============================================================================
std::vector<PlaybackSummaryInfo> listPlaybacks() {
    std::vector<PlaybackSummaryInfo> out;
    for (auto const& ss : s_fc.sessionShowcases) {
        out.push_back(computeSummaryFromEntries(
            ss.name, ss.sourceMacro, static_cast<int>(ss.events.size()), ss.entries, false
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

            std::string name = fname.substr(0, fname.size() - std::strlen(kSuffix));
            std::string srcMacro;
            std::vector<ReplayInputEvent> evs;
            std::vector<FrameWindowEntry> entries;
            if (loadPlaybackFromDisk(name, srcMacro, evs, entries)) {
                diskOut.push_back(computeSummaryFromEntries(
                    name, srcMacro, static_cast<int>(evs.size()), entries, true
                ));
            }
        }
    } catch (...) {}

    std::sort(diskOut.begin(), diskOut.end(), [](PlaybackSummaryInfo const& a, PlaybackSummaryInfo const& b) {
        return a.name < b.name;
    });
    for (auto& d : diskOut) out.push_back(std::move(d));
    return out;
}

bool saveShowcaseByName(const std::string& sessionName, const std::string& targetName, bool notify) {
    try {
        std::string cleanTarget = sanitizeFilename(targetName);
        for (auto it = s_fc.sessionShowcases.begin(); it != s_fc.sessionShowcases.end(); ++it) {
            if (it->name == sessionName) {
                if (!savePlaybackToDisk(cleanTarget, it->sourceMacro, it->events, it->entries)) {
                    if (notify) showQuickToast("Failed to save showcase to disk", ToastIcon::Error, 1.0f);
                    return false;
                }
                if (s_fc.activePlaybackName == sessionName) s_fc.activePlaybackName = cleanTarget;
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
        std::string clean = sanitizeFilename(name);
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
    if (s_fc.analyzing) cancelAnalysis();
    clearWorldMarkers();
    stopActiveBellSfx();

    auto finalize = [&](std::string const& dispName, std::string const& srcMacro,
                        std::vector<ReplayInputEvent> events,
                        std::vector<FrameWindowEntry> entries) {
        auto& rt = getRuntimeState();
        rt.replayEvents = std::move(events);
        rt.replayPlaybackCursor = 0;
        rt.replayDirty = false;
        rt.continueAfterPlayback = false;

        s_fc.analyzing = false;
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
        s_fc.liveStats = FrameCounterStats{};
        s_fc.liveStats.totalShowcaseRaw = s_fc.cachedTotalRaw;
        s_fc.triggeredThisRun.assign(rt.replayEvents.size(), false);

        if (armPlay) {
            Config::get().setInt("replay.state", 2);
            Config::get().setString("replay.filename", s_fc.sourceMacroName);
            Config::get().markDirty();
            if (auto* pl = PlayLayer::get()) {
                if (!pl->m_isPaused && !isPauseLayerOpen()) {
                    pl->removeAllCheckpoints();
                    pl->m_isPracticeMode = false;
                    pl->resetLevel();
                } else {
                    s_fc.pendingShowcaseReset = true;
                }
            }
        }
        refreshHudNumbersAndStyle();
        if (notify) showQuickToast(fmt::format("Loaded showcase '{}'", dispName), ToastIcon::Success, 0.85f);
    };

    for (auto const& ss : s_fc.sessionShowcases) {
        if (ss.name == name) {
            finalize(ss.name, ss.sourceMacro, ss.events, ss.entries);
            return true;
        }
    }

    std::string srcMacro;
    std::vector<ReplayInputEvent> events;
    std::vector<FrameWindowEntry> entries;
    if (loadPlaybackFromDisk(name, srcMacro, events, entries)) {
        finalize(sanitizeFilename(name), srcMacro, std::move(events), std::move(entries));
        return true;
    }
    if (notify) showQuickToast(fmt::format("Showcase '{}' not found", name), ToastIcon::Error, 0.9f);
    return false;
}

bool renamePlayback(const std::string& oldName, const std::string& newName, bool notify) {
    std::string cleanNew = sanitizeFilename(newName);
    if (cleanNew.empty()) return false;

    for (auto& ss : s_fc.sessionShowcases) {
        if (ss.name == oldName) {
            ss.name = cleanNew;
            if (s_fc.activePlaybackName == oldName) s_fc.activePlaybackName = cleanNew;
            if (notify) showQuickToast(fmt::format("Renamed to '{}'", cleanNew), ToastIcon::Success, 0.8f);
            return true;
        }
    }

    std::error_code ec;
    auto oldPath = getPlaybacksDir() / (sanitizeFilename(oldName) + ".fwc.json");
    auto newPath = getPlaybacksDir() / (cleanNew + ".fwc.json");
    if (std::filesystem::exists(oldPath, ec)) {
        std::filesystem::rename(oldPath, newPath, ec);
        if (!ec) {
            if (s_fc.activePlaybackName == oldName) s_fc.activePlaybackName = cleanNew;
            if (notify) showQuickToast(fmt::format("Renamed to '{}'", cleanNew), ToastIcon::Success, 0.8f);
            return true;
        }
    }
    return false;
}

bool deletePlayback(const std::string& name, bool notify) {
    bool removed = false;
    auto it = std::remove_if(s_fc.sessionShowcases.begin(), s_fc.sessionShowcases.end(), [&](SessionShowcase const& ss) {
        return ss.name == name;
    });
    if (it != s_fc.sessionShowcases.end()) {
        s_fc.sessionShowcases.erase(it, s_fc.sessionShowcases.end());
        removed = true;
    }
    std::error_code ec;
    auto path = getPlaybacksDir() / (sanitizeFilename(name) + ".fwc.json");
    if (std::filesystem::remove(path, ec)) {
        removed = true;
    }
    if (removed && s_fc.activePlaybackName == name) {
        stopPlaybackCounter();
        s_fc.activePlaybackName.clear();
    }
    if (removed && notify) {
        showQuickToast(fmt::format("Deleted '{}'", name), ToastIcon::Info, 0.75f);
    }
    return removed;
}

void stopPlaybackCounter() {
    s_fc.playbackActive = false;
    s_fc.pendingShowcaseReset = false;
    clearWorldMarkers();
    stopActiveBellSfx();
    refreshHudNumbersAndStyle();
}

bool isPlaybackCounterActive() {
    return s_fc.playbackActive && s_fc.hasCachedData && !s_fc.analyzing && !s_fc.liveSyncAnalyzing;
}

std::string getActivePlaybackName() {
    return s_fc.activePlaybackName;
}

// ============================================================================
// PlayLayer Hooks & Visual Updates
// ============================================================================
void onPlayLayerInit(void* playLayerPtr) {
    auto* pl = static_cast<PlayLayer*>(playLayerPtr);
    cancelAnalysis();
    clearHudNodes();
    s_fc.isPaused = false;
    s_fc.pendingShowcaseReset = false;
    resetLiveRunState(0);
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

    if ((s_fc.analyzing && !s_fc.baselineSteppingNow) ||
        (s_fc.liveSyncAnalyzing && !s_fc.liveSyncResetting)) {
        cancelAnalysis();
    }

    s_fc.isPaused = false;
    s_fc.pendingShowcaseReset = false;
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
    if (!isPlaybackCounterActive() || s_fc.baselineSteppingNow || s_fc.shadowSimulating) return;
    auto it = s_fc.eventToEntryIdx.find(eventIndex);
    if (it == s_fc.eventToEntryIdx.end() || it->second >= s_fc.entries.size()) return;

    auto const& entry = s_fc.entries[it->second];
    if (eventIndex >= s_fc.triggeredThisRun.size()) {
        s_fc.triggeredThisRun.resize(eventIndex + 1, false);
    }
    if (s_fc.triggeredThisRun[eventIndex]) return;
    s_fc.triggeredThisRun[eventIndex] = true;

    if (!entry.down && !Config::get().getBool("frame_counter.include_releases", true)) {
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
    s_fc.liveStats.lastWindowMs = (wf / static_cast<float>(kDefaultTps)) * 1000.0f;
    s_fc.liveStats.lastWindowHz = std::max(1, static_cast<int>(std::lround(kDefaultTps / std::max(0.05, static_cast<double>(wf)))));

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

    if (s_fc.pendingShowcaseReset && !s_fc.analyzing && !s_fc.liveSyncAnalyzing && s_fc.playbackActive &&
        !pl->m_isPaused && !isPauseLayerOpen()) {
        s_fc.pendingShowcaseReset = false;
        pl->removeAllCheckpoints();
        pl->m_isPracticeMode = false;
        pl->resetLevel();
        return;
    }

    if (s_fc.liveSyncAnalyzing && pl != s_fc.boundPlayLayer) {
        cancelAnalysis();
    }
    stepAnalysis();
    ensureHudBuilt(pl);
    refreshHudNumbersAndStyle();

    if (!s_fc.worldMarkers.empty()) {
        bool goingLeft = (pl->m_player1 && pl->m_player1->m_isGoingLeft);
        float camAngle = -pl->m_gameState.m_cameraAngle;
        auto& markers = s_fc.worldMarkers;
        for (size_t i = 0; i < markers.size();) {
            auto node = markers[i].lock();
            if (!node || !node->getParent()) {
                markers.erase(markers.begin() + static_cast<ptrdiff_t>(i));
                continue;
            }
            node->setRotation(camAngle);
            if (!goingLeft) {
                auto wp = node->convertToWorldSpace({0.f, 0.f});
                if (wp.x < -140.0f) {
                    node->removeFromParent();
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

void previewBucketSfx(int bucketIdx) {
    playBucketSound(std::clamp(bucketIdx, 0, kBucketCount - 1));
}

void openSfxFolder() {
    auto dir = getUserSfxDir();
    geode::utils::file::openFolder(dir.string());
}

FrameCounterStatus getStatus() {
    FrameCounterStatus st;
    st.analyzing = s_fc.analyzing || s_fc.liveSyncAnalyzing;
    st.ready = s_fc.hasCachedData;
    st.hasCachedData = s_fc.hasCachedData;
    st.playbackActive = isPlaybackCounterActive();
    st.baselineDead = s_fc.baselineDead;
    st.baselineDeathTick = s_fc.baselineDeathTick;
    st.analyzedInputs = s_fc.probedCount;
    st.totalInputs = static_cast<int>(s_fc.jobs.size());
    st.currentTick = s_fc.baselineFrame;
    st.targetTicks = s_fc.baselineTargetTick;
    if (st.analyzing) {
        float tickP = (s_fc.baselineTargetTick > 0)
            ? std::clamp(static_cast<float>(s_fc.baselineFrame) / static_cast<float>(s_fc.baselineTargetTick), 0.0f, 1.0f)
            : 0.0f;
        float jobP = (!s_fc.jobs.empty())
            ? std::clamp(static_cast<float>(s_fc.probedCount) / static_cast<float>(s_fc.jobs.size()), 0.0f, 1.0f)
            : tickP;
        st.progress = 0.5f * tickP + 0.5f * jobP;
        st.statusText = fmt::format(
            "{} {}/{} ({}%)",
            s_fc.liveSyncAnalyzing ? "Live-Sync" : "Analyzing",
            st.analyzedInputs,
            st.totalInputs,
            static_cast<int>(std::round(st.progress * 100.0f))
        );
    } else if (s_fc.hasCachedData) {
        st.progress = 1.0f;
        if (s_fc.baselineDead) {
            st.statusText = fmt::format("Partial (died @ {}f)", s_fc.baselineDeathTick);
        } else if (!s_fc.activePlaybackName.empty()) {
            st.statusText = fmt::format("Showcase: {}", s_fc.activePlaybackName);
        } else {
            st.statusText = "Showcase Ready";
        }
    } else {
        st.statusText = "Select a macro and click Analyze";
    }
    st.activePlaybackName = s_fc.activePlaybackName;
    st.sourceMacroName = s_fc.sourceMacroName;
    return st;
}

FrameCounterStats getCachedMacroStats() {
    FrameCounterStats st;
    bool incRel = Config::get().getBool("frame_counter.include_releases", true);
    for (auto const& e : s_fc.entries) {
        if (!e.down && !incRel) continue;
        float wf = (e.windowFloat > 0.001f) ? e.windowFloat : static_cast<float>(e.window);
        if (e.excluded || !std::isfinite(wf) || wf <= 0.0f || wf > static_cast<float>(kMaxTrackedWindow) + 0.001f) continue;
        int bIdx = bucketIndexForWindow(wf);
        if (bIdx < 0 || bIdx >= kBucketCount) continue;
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
