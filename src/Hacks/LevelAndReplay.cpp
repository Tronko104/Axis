#include "Hacks.hpp"
#include "FrameCounter.hpp"
#include "LayoutModeData.hpp"
#include "../Core/Config.hpp"

#include <Geode/Geode.hpp>
#include <Geode/modify/CCDrawNode.hpp>
#include <Geode/modify/EndLevelLayer.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/GJGameLevel.hpp>
#include <Geode/modify/GJGroundLayer.hpp>
#include <Geode/modify/GameObject.hpp>
#include <Geode/modify/GameToolbox.hpp>
#include <Geode/modify/LevelEditorLayer.hpp>
#include <Geode/modify/LevelSettingsLayer.hpp>
#include <Geode/modify/OptionsLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/cocos/support/zip_support/ZipUtils.h>
#include <Geode/utils/file.hpp>
#include <Geode/utils/web.hpp>
#include <asp/fs/std.hpp>
#include <matjson.hpp>

#ifdef _WIN32
#include <windows.h>
#endif

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <deque>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

using namespace geode::prelude;
using axis::core::Config;

namespace axis::hacks {

static LevelRuntimeState s_runtime;
static std::vector<StartPosObject*> s_startPositions;
static int s_currentStartPosIndex = -1;
static bool s_pendingStartPosSwitch = false;
static int s_pendingStartPosIndex = -1;

// Show Hitboxes trail state
struct HitboxTrailSample {
    cocos2d::CCRect outer;
    cocos2d::CCRect inner;
    bool halfTick = false;
};
static std::deque<HitboxTrailSample> s_playerTrail1;
static std::deque<HitboxTrailSample> s_playerTrail2;
static bool s_skipDrawHook = false;
static bool s_bypassNoclipKill = false;
static bool s_slopeHitboxFix = false;

// Show Triggers queued object state
static GameObject* s_lastEditedTrigger = nullptr;
static int s_originalSectionIndex = -1;

// Replay practice checkpoint rollback frames
static std::unordered_map<CheckpointObject*, int> s_checkpointFrames;
static bool s_resetTickClock = false;
static bool s_syncTickClock = false;

// Smart StartPos portal cache for the active PlayLayer
static std::vector<GameObject*> s_gamemodePortals;
static std::vector<GameObject*> s_speedPortals;
static std::vector<GameObject*> s_sizePortals;
static std::vector<GameObject*> s_dualPortals;
static std::vector<GameObject*> s_mirrorPortals;

// GD 2.2 trigger object IDs for Show Triggers
static constexpr std::array<int, 131> kTriggerIds = {
    22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 55, 56,
    57, 58, 59, 105, 744, 899, 900, 901, 915, 1006, 1007,
    1049, 1268, 1346, 1347, 1520, 1585, 1595, 1611, 1612, 1613,
    1616, 1811, 1812, 1814, 1815, 1817, 1818, 1819, 1912, 1913,
    1914, 1915, 1916, 1917, 1931, 1932, 1934, 1935, 2015, 2016,
    2062, 2066, 2067, 2068, 2899, 2900, 2901, 2904, 2905, 2907,
    2909, 2910, 2911, 2912, 2913, 2914, 2915, 2916, 2917, 2919,
    2920, 2921, 2922, 2923, 2924, 2925, 2999, 3016, 3017, 3018,
    3019, 3020, 3021, 3022, 3023, 3024, 3029, 3030, 3031, 3033,
    3600, 3602, 3603, 3604, 3605, 3606, 3607, 3608, 3609, 3612,
    3613, 3614, 3615, 3617, 3618, 3619, 3620, 3640, 3641, 3642,
    3655, 3660, 3661, 3662, 3643, 3006, 3007, 3008, 3009, 3010,
    3011, 3012, 3013, 3014, 3015, 2903
};

static bool isTriggerObjectId(int id) {
    return std::find(kTriggerIds.begin(), kTriggerIds.end(), id) != kTriggerIds.end();
}

static bool isSafeModeEnforced() {
    return Config::get().isSafeModeActive();
}

static bool isSpeedPortalId(int id) {
    return id == 200 || id == 201 || id == 202 || id == 203 || id == 1334;
}

static bool isLayoutDecoration(GameObject* obj) {
    if (!obj) return false;
    int id = obj->m_objectID;
    // Never hide checkpoints (44), startpos (31), special/coin (38), teleport portals (747, 749), or speed portals
    if (id == 44 || id == 31 || id == 38 || id == 747 || id == 749 || isSpeedPortalId(id)) {
        return false;
    }
    if (obj->m_objectType == GameObjectType::Modifier) {
        return false;
    }
    if (typeinfo_cast<ParticleGameObject*>(obj)) {
        return true;
    }
    if (obj->m_objectType == GameObjectType::Decoration ||
        obj->m_isDecoration ||
        obj->m_isDecoration2 ||
        obj->m_isNoTouch ||
        kLayoutDecoIDs.contains(id)) {
        return true;
    }
    return false;
}

static void stripObjectColorForLayout(GameObject* obj) {
    if (!obj) return;
    obj->m_hasNoGlow = true;
    obj->m_activeMainColorID = -1;
    obj->m_activeDetailColorID = -1;
    obj->m_detailUsesHSV = false;
    obj->m_baseUsesHSV = false;
    obj->m_isDontEnter = true;
    obj->m_isDontFade = true;
    obj->m_ignoreEnter = true;
    obj->m_ignoreFade = true;
    obj->m_hasParticles = false;
    if (obj->m_baseColor) {
        obj->m_baseColor->m_colorID = 0;
        obj->m_baseColor->m_defaultColorID = 0;
        obj->m_baseColor->m_opacity = 1.0f;
        obj->m_baseColor->m_baseOpacity = 1.0f;
        obj->m_baseColor->m_usesHSV = false;
    }
    if (obj->m_detailColor) {
        obj->m_detailColor->m_colorID = 0;
        obj->m_detailColor->m_defaultColorID = 0;
        obj->m_detailColor->m_opacity = 1.0f;
        obj->m_detailColor->m_baseOpacity = 1.0f;
        obj->m_detailColor->m_usesHSV = false;
    }
}

static cocos2d::ccColor3B toCCColor3B(std::array<float, 4> const& col) {
    return {
        static_cast<GLubyte>(std::clamp(col[0], 0.0f, 1.0f) * 255.0f),
        static_cast<GLubyte>(std::clamp(col[1], 0.0f, 1.0f) * 255.0f),
        static_cast<GLubyte>(std::clamp(col[2], 0.0f, 1.0f) * 255.0f)
    };
}

LevelRuntimeState& getRuntimeState() {
    return s_runtime;
}

static double getSteadySeconds() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

void recordFrameTimestamp() {
    using namespace std::chrono;
    static bool s_initialized = false;
    static steady_clock::time_point s_lastUpdate{};
    static float s_fpsAccumDelta = 0.0f;
    static uint32_t s_frames = 0;

    auto now = steady_clock::now();
    if (!s_initialized) {
        s_initialized = true;
        s_lastUpdate = now;
        return;
    }

    auto duration = now - s_lastUpdate;
    s_lastUpdate = now;
    double micros = static_cast<double>(duration_cast<microseconds>(duration).count());
    if (micros <= 100.0) {
        return;
    }

    double instantFps = 1'000'000.0 / micros;
    s_fpsAccumDelta += static_cast<float>(1.0 / instantFps);
    s_frames++;
    if (s_fpsAccumDelta >= 0.1f) {
        s_runtime.measuredFPS = static_cast<float>(s_frames) / s_fpsAccumDelta;
        s_frames = 0;
        s_fpsAccumDelta = 0.0f;
    }
}

float getMeasuredFPS() {
    return s_runtime.measuredFPS;
}

void recordClickDown() {
    s_runtime.totalClicks++;
    s_runtime.isHoldingClick = true;
    double now = getSteadySeconds();
    s_runtime.clickFlashUntil = now + 0.065;
    s_runtime.clickTimestamps.push_back(now);
    int cur = getCurrentCPS();
    if (cur > s_runtime.maxCPS) {
        s_runtime.maxCPS = cur;
    }
}

void recordClickUp() {
    s_runtime.isHoldingClick = false;
}

bool isClickHighlightActive() {
    if (s_runtime.isHoldingClick) return true;
    return getSteadySeconds() < s_runtime.clickFlashUntil;
}

int getCurrentCPS() {
    double now = getSteadySeconds();
    auto& ts = s_runtime.clickTimestamps;
    while (!ts.empty() && (now - ts.front()) > 1.0) {
        ts.pop_front();
    }
    return static_cast<int>(ts.size());
}

void showQuickToast(const std::string& message, ToastIcon icon, float duration) {
    NotificationIcon nIcon = NotificationIcon::Info;
    switch (icon) {
        case ToastIcon::None:    nIcon = NotificationIcon::None; break;
        case ToastIcon::Loading: nIcon = NotificationIcon::Loading; break;
        case ToastIcon::Success: nIcon = NotificationIcon::Success; break;
        case ToastIcon::Warning: nIcon = NotificationIcon::Warning; break;
        case ToastIcon::Error:   nIcon = NotificationIcon::Error; break;
        case ToastIcon::Info:    nIcon = NotificationIcon::Info; break;
    }
    float clamped = std::clamp(duration, 0.35f, 0.90f);
    if (auto* toast = Notification::create(message, nIcon, clamped)) {
        toast->show();
    }
}

// ============================================================================
// Screenshot Helper (Real Windows DIB Bitmap Clipboard + Mobile File Save)
// ============================================================================
#ifdef _WIN32
static bool copyImagePixelsToClipboard(cocos2d::CCImage* img) {
    if (!img) return false;
    unsigned char const* rgba = img->getData();
    int w = img->getWidth();
    int h = img->getHeight();
    if (!rgba || w <= 0 || h <= 0) return false;

    size_t rowBytes = static_cast<size_t>(w) * 4;
    size_t pixelBytes = rowBytes * static_cast<size_t>(h);
    size_t totalBytes = sizeof(BITMAPINFOHEADER) + pixelBytes;

    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, totalBytes);
    if (!hMem) return false;

    auto* ptr = static_cast<unsigned char*>(GlobalLock(hMem));
    if (!ptr) {
        GlobalFree(hMem);
        return false;
    }

    BITMAPINFOHEADER bih{};
    bih.biSize = sizeof(BITMAPINFOHEADER);
    bih.biWidth = w;
    bih.biHeight = h; // positive = bottom-up DIB
    bih.biPlanes = 1;
    bih.biBitCount = 32;
    bih.biCompression = BI_RGB;
    bih.biSizeImage = static_cast<DWORD>(pixelBytes);
    std::memcpy(ptr, &bih, sizeof(BITMAPINFOHEADER));

    unsigned char* dst = ptr + sizeof(BITMAPINFOHEADER);
    for (int y = 0; y < h; ++y) {
        unsigned char const* srcRow = rgba + static_cast<size_t>(h - 1 - y) * rowBytes;
        unsigned char* dstRow = dst + static_cast<size_t>(y) * rowBytes;
        for (int x = 0; x < w; ++x) {
            dstRow[x * 4 + 0] = srcRow[x * 4 + 2]; // B
            dstRow[x * 4 + 1] = srcRow[x * 4 + 1]; // G
            dstRow[x * 4 + 2] = srcRow[x * 4 + 0]; // R
            dstRow[x * 4 + 3] = srcRow[x * 4 + 3]; // A
        }
    }
    GlobalUnlock(hMem);

    if (!OpenClipboard(nullptr)) {
        GlobalFree(hMem);
        return false;
    }
    EmptyClipboard();
    if (!SetClipboardData(CF_DIB, hMem)) {
        CloseClipboard();
        GlobalFree(hMem);
        return false;
    }
    CloseClipboard();
    return true;
}
#endif

void takeScreenshot() {
    auto* dir = CCDirector::sharedDirector();
    if (!dir || !dir->getRunningScene()) return;

    auto winSize = dir->getWinSize();
    auto* rt = CCRenderTexture::create(
        static_cast<int>(winSize.width),
        static_cast<int>(winSize.height),
        kCCTexture2DPixelFormat_RGBA8888
    );
    if (!rt) return;

    rt->begin();
    dir->getRunningScene()->visit();
    rt->end();

    int mode = Config::get().getInt("screenshot.mode", 0); // 0=Save & copy, 1=Copy, 2=Save
    auto screenshotsDir = std::filesystem::path(Mod::get()->getSaveDir().native()) / "screenshots";
    std::error_code ec;
    std::filesystem::create_directories(screenshotsDir, ec);

    auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::string filename = fmt::format("Axis_Screenshot_{}.png", static_cast<long long>(now));
    auto fullPath = screenshotsDir / filename;

    auto* img = rt->newCCImage();
    if (!img) return;

    bool savedFile = false;
    bool copiedBitmap = false;

#ifdef _WIN32
    if (mode == 0 || mode == 2) {
        savedFile = img->saveToFile(fullPath.string().c_str(), false);
    }
    if (mode == 0 || mode == 1) {
        copiedBitmap = copyImagePixelsToClipboard(img);
        if (!copiedBitmap && savedFile) {
            geode::utils::clipboard::write(fullPath.string());
        }
    }
#else
    // On mobile/non-Windows, save PNG for Copy mode as well so clipboard path points to an existing file
    if (mode == 0 || mode == 1 || mode == 2) {
        savedFile = img->saveToFile(fullPath.string().c_str(), false);
    }
    if ((mode == 0 || mode == 1) && savedFile) {
        geode::utils::clipboard::write(fullPath.string());
    }
#endif
    img->release();

    std::string msg = copiedBitmap
        ? fmt::format("Screenshot copied{}", savedFile ? fmt::format(" ({})", filename) : "")
        : fmt::format("Screenshot saved ({})", filename);
    showQuickToast(msg, ToastIcon::Success, 0.85f);
}

// ============================================================================
// Utility Actions
// ============================================================================
void uncompleteCurrentLevel() {
    auto* pl = PlayLayer::get();
    if (!pl || !pl->m_level) {
        showQuickToast("Open a level first to uncomplete it", ToastIcon::Warning, 0.8f);
        return;
    }
    auto* lvl = pl->m_level;
    lvl->m_normalPercent = 0;
    lvl->m_practicePercent = 0;
    lvl->m_newNormalPercent2 = 0;
    lvl->m_orbCompletion = 0;
    lvl->m_bestTime = 0;
    lvl->m_bestPoints = 0;
    showQuickToast("Level progress reset to 0%", ToastIcon::Success, 0.8f);
}

void restartCurrentLevel() {
    if (auto* pl = PlayLayer::get()) {
        pl->resetLevel();
    }
}

void togglePracticeMode() {
    if (auto* pl = PlayLayer::get()) {
        pl->togglePracticeMode(!pl->m_isPracticeMode);
    }
}

void openGameSettings() {
    if (auto* scene = CCDirector::sharedDirector()->getRunningScene()) {
        if (auto* opt = OptionsLayer::create()) {
            scene->addChild(opt, 1000);
            opt->showLayer(false);
        }
    }
}

void openResourcesFolder() {
    geode::utils::file::openFolder(geode::dirs::getGameDir() / "Resources");
}

void openAppDataFolder() {
    geode::utils::file::openFolder(geode::dirs::getSaveDir());
}

void toggleDevTools() {
    if (Loader::get()->getLoadedMod("geode.devtools")) {
        showQuickToast("Geode DevTools is loaded (press F11)", ToastIcon::Info, 0.8f);
    } else {
        showQuickToast("Geode DevTools mod not installed", ToastIcon::Warning, 0.8f);
    }
}

// ============================================================================
// StartPos Switcher Actions & In-Game HUD Node
// ============================================================================
static void applyStartPosImmediate(PlayLayer* pl, int index) {
    if (!pl || s_startPositions.empty()) return;

    int count = static_cast<int>(s_startPositions.size());
    if (index >= count) index = -1;
    else if (index < -1) index = count - 1;

    s_currentStartPosIndex = index;
    pl->removeAllCheckpoints();

    StartPosObject* sp = (index >= 0) ? s_startPositions[index] : nullptr;
    pl->setActiveStartPosObject(sp);
    pl->m_isTestMode = (index >= 0);

    if (pl->m_isPracticeMode) {
        pl->resetLevelFromStart();
    }

    pl->resetLevel();
    pl->startMusic();
    pl->updateTestModeLabel();
}

void switchStartPosToIndex(int index) {
    auto* pl = PlayLayer::get();
    if (!pl || s_startPositions.empty()) return;
    auto& cfg = Config::get();
    if (!cfg.getBool("level.startpos_switcher", false)) return;

    if (!cfg.getBool("level.startpos_switcher.allow_rated", false) && pl->m_level && pl->m_level->m_stars.value() > 0) {
        return;
    }
    if (cfg.getBool("level.startpos_switcher.disable_practice", true) && pl->m_isPracticeMode) {
        return;
    }

    int count = static_cast<int>(s_startPositions.size());
    if (index >= count) index = -1;
    else if (index < -1) index = count - 1;

    if (cfg.getBool("level.startpos_switcher.switch_after_death", false) &&
        !s_runtime.isDead && pl->m_started && pl->getCurrentPercent() > 1.0f) {
        s_pendingStartPosSwitch = true;
        s_pendingStartPosIndex = index;
        showQuickToast(fmt::format("Queued StartPos {}/{}", index + 1, count), ToastIcon::Info, 0.7f);
        return;
    }

    s_pendingStartPosSwitch = false;
    applyStartPosImmediate(pl, index);
}

void switchStartPosDelta(int delta) {
    if (s_startPositions.empty()) return;
    switchStartPosToIndex(s_currentStartPosIndex + delta);
}

class AxisStartPosSwitcherNode : public cocos2d::CCMenu {
public:
    static AxisStartPosSwitcherNode* create(PlayLayer* playLayer) {
        auto* ret = new AxisStartPosSwitcherNode();
        if (ret && ret->init(playLayer)) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    bool init(PlayLayer* playLayer) {
        if (!CCMenu::init()) return false;
        m_playLayer = playLayer;

        auto* leftSpr = CCSprite::createWithSpriteFrameName("GJ_arrow_02_001.png");
        auto* rightSpr = CCSprite::createWithSpriteFrameName("GJ_arrow_02_001.png");
        if (!leftSpr || !rightSpr) return false;
        rightSpr->setFlipX(true);

        m_prevBtn = CCMenuItemSpriteExtra::create(leftSpr, this, menu_selector(AxisStartPosSwitcherNode::onPrevious));
        m_nextBtn = CCMenuItemSpriteExtra::create(rightSpr, this, menu_selector(AxisStartPosSwitcherNode::onNext));
        m_prevBtn->setID("axis-startpos-prev");
        m_nextBtn->setID("axis-startpos-next");

        m_labelText = fmt::format("{}/{}", s_currentStartPosIndex + 1, s_startPositions.size());
        m_label = CCLabelBMFont::create(m_labelText.c_str(), "bigFont.fnt");
        m_label->setID("axis-startpos-label");

        m_prevBtn->setPosition({-65.0f, 0.0f});
        m_nextBtn->setPosition({65.0f, 0.0f});
        m_label->setPosition({0.0f, 0.0f});

        this->addChild(m_prevBtn);
        this->addChild(m_nextBtn);
        this->addChild(m_label);
        this->setAnchorPoint({0.0f, 0.0f});
        this->onTick(0.0f);
        this->schedule(schedule_selector(AxisStartPosSwitcherNode::onTick), 0.0f);
        return true;
    }

    void onPrevious(CCObject*) {
        switchStartPosDelta(-1);
        m_timeSinceAction = 0.0f;
    }

    void onNext(CCObject*) {
        switchStartPosDelta(1);
        m_timeSinceAction = 0.0f;
    }

    void setSwitcherActive(bool visible, bool buttonsVisible) {
        if (visible && m_wasHidden) {
            m_timeSinceAction = 0.0f;
        }
        m_wasHidden = !visible;

        this->setVisible(visible);
        this->setEnabled(visible && buttonsVisible);

        if (m_prevBtn) {
            if (!visible || !buttonsVisible) {
                m_prevBtn->unselected();
            }
            m_prevBtn->setVisible(visible && buttonsVisible);
            m_prevBtn->setEnabled(visible && buttonsVisible);
        }
        if (m_nextBtn) {
            if (!visible || !buttonsVisible) {
                m_nextBtn->unselected();
            }
            m_nextBtn->setVisible(visible && buttonsVisible);
            m_nextBtn->setEnabled(visible && buttonsVisible);
        }
        if (m_label) {
            m_label->setVisible(visible);
        }
    }

    void syncState(float dt) {
        auto& cfg = Config::get();
        bool enabled = cfg.getBool("level.startpos_switcher", false) && !s_startPositions.empty();
        bool hideUi = cfg.getBool("level.startpos_switcher.hide_ui", false);
        bool classicUi = cfg.getBool("level.startpos_switcher.classic_ui", true);

        if (!enabled || hideUi) {
            setSwitcherActive(false, false);
            return;
        }
        if (m_playLayer) {
            if (!cfg.getBool("level.startpos_switcher.allow_rated", false) &&
                m_playLayer->m_level && m_playLayer->m_level->m_stars.value() > 0) {
                setSwitcherActive(false, false);
                return;
            }
            if (cfg.getBool("level.startpos_switcher.disable_practice", true) && m_playLayer->m_isPracticeMode) {
                setSwitcherActive(false, false);
                return;
            }
        }

        setSwitcherActive(true, classicUi);

        float scale = std::clamp(cfg.getFloat("level.startpos_switcher.ui_scale", 1.0f), 0.25f, 3.0f) * 0.65f;
        this->setScale(scale);

        auto winSize = CCDirector::sharedDirector()->getWinSize();
        this->setPosition({winSize.width * 0.5f, 28.0f * std::max(0.5f, scale)});

        std::string text = fmt::format("{}/{}", s_currentStartPosIndex + 1, s_startPositions.size());
        if (text != m_labelText) {
            m_labelText = text;
            if (m_label) m_label->setString(m_labelText.c_str());
            m_timeSinceAction = 0.0f;
        }

        m_timeSinceAction += dt;
        float alpha = (m_timeSinceAction < 2.5f)
            ? 0.85f
            : std::max(0.25f, 0.85f - (m_timeSinceAction - 2.5f) * 0.9f);
        GLubyte op = static_cast<GLubyte>(alpha * 255.0f);
        if (m_label) m_label->setOpacity(op);
        if (m_prevBtn) m_prevBtn->setOpacity(op);
        if (m_nextBtn) m_nextBtn->setOpacity(op);
    }

    void onTick(float dt) {
        syncState(dt);
    }

private:
    PlayLayer* m_playLayer = nullptr;
    CCMenuItemSpriteExtra* m_prevBtn = nullptr;
    CCMenuItemSpriteExtra* m_nextBtn = nullptr;
    CCLabelBMFont* m_label = nullptr;
    std::string m_labelText;
    float m_timeSinceAction = 0.0f;
    bool m_wasHidden = false;
};

// ============================================================================
// Replay Actions (atomic write, full JSON/GDR load, filename sanitization)
// ============================================================================
static std::filesystem::path getReplaysDir() {
    auto dir = std::filesystem::path(Mod::get()->getSaveDir().native()) / "replays";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir;
}

static std::string sanitizeFilename(std::string name) {
    for (char& c : name) {
        if (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|') {
            c = '_';
        }
    }
    return name;
}

static bool writeTextAtomic(std::filesystem::path const& path, std::string const& data) {
    std::error_code ec;
    auto tmpPath = path;
    tmpPath += ".tmp";
    {
        std::ofstream ofs(tmpPath, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) return false;
        ofs.write(data.data(), static_cast<std::streamsize>(data.size()));
        ofs.flush();
        if (!ofs.good()) return false;
    }
    std::filesystem::rename(tmpPath, path, ec);
    if (ec) {
        ec.clear();
        std::filesystem::copy_file(tmpPath, path, std::filesystem::copy_options::overwrite_existing, ec);
        std::filesystem::remove(tmpPath, ec);
        return !ec;
    }
    return true;
}

std::vector<std::string> listReplays() {
    std::vector<std::string> out;
    std::error_code ec;
    for (auto const& entry : std::filesystem::directory_iterator(getReplaysDir(), ec)) {
        if (entry.is_regular_file()) {
            auto ext = entry.path().extension().string();
            if (ext == ".json" || ext == ".gdr") {
                out.push_back(entry.path().stem().string());
            }
        }
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

bool loadReplay(const std::string& filename, bool notify) {
    if (filename.empty()) return false;
    auto dir = getReplaysDir();
    std::string clean = sanitizeFilename(filename);

    std::filesystem::path path;
    std::error_code ec;
    if (std::filesystem::exists(dir / (clean + ".json"), ec)) {
        path = dir / (clean + ".json");
    } else if (std::filesystem::exists(dir / (clean + ".gdr"), ec)) {
        path = dir / (clean + ".gdr");
    } else if (std::filesystem::exists(dir / clean, ec)) {
        path = dir / clean;
    } else {
        return false;
    }

    std::ifstream ifs(path);
    if (!ifs.is_open()) return false;
    std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());

    auto parsed = matjson::parse(content);
    if (!parsed.isOk()) {
        if (notify) {
            showQuickToast(fmt::format("Failed to parse '{}'", filename), ToastIcon::Error, 0.85f);
        }
        return false;
    }
    auto const& root = parsed.unwrap();
    if (!root.contains("inputs") || !root["inputs"].isArray()) {
        return false;
    }

    std::vector<ReplayInputEvent> loaded;
    auto arrRes = root["inputs"].asArray();
    if (!arrRes.isOk()) return false;
    auto const& arr = arrRes.unwrap();
    loaded.reserve(arr.size());

    for (auto const& item : arr) {
        if (!item.isObject()) continue;
        ReplayInputEvent ev;
        if (item.contains("frame")) ev.frame = item["frame"].as<int>().unwrapOr(0);
        if (item.contains("button")) ev.button = item["button"].as<int>().unwrapOr(1);
        else if (item.contains("btn")) ev.button = item["btn"].as<int>().unwrapOr(1);
        if (item.contains("p2")) ev.player2 = item["p2"].asBool().unwrapOr(false);
        else if (item.contains("2p")) ev.player2 = item["2p"].asBool().unwrapOr(false);
        if (item.contains("down")) ev.down = item["down"].asBool().unwrapOr(true);
        if (item.contains("stepOffset")) ev.stepOffset = std::clamp(item["stepOffset"].asDouble().unwrapOr(0.0), 0.0, 0.9999);
        else if (item.contains("step_offset")) ev.stepOffset = std::clamp(item["step_offset"].asDouble().unwrapOr(0.0), 0.0, 0.9999);
        if (item.contains("x")) ev.x = static_cast<float>(item["x"].asDouble().unwrapOr(0.0));
        if (item.contains("y")) ev.y = static_cast<float>(item["y"].asDouble().unwrapOr(0.0));
        if (item.contains("rot")) ev.rotation = static_cast<float>(item["rot"].asDouble().unwrapOr(0.0));
        if (item.contains("yVel")) ev.yVel = item["yVel"].asDouble().unwrapOr(0.0);
        loaded.push_back(ev);
    }

    std::stable_sort(loaded.begin(), loaded.end(), [](ReplayInputEvent const& a, ReplayInputEvent const& b) {
        if (a.frame != b.frame) return a.frame < b.frame;
        return a.stepOffset < b.stepOffset;
    });

    s_runtime.replayEvents = std::move(loaded);
    s_runtime.replayPlaybackCursor = 0;
    if (Config::get().fast().replayState == 2) {
        if (auto* pl = PlayLayer::get(); pl && pl->m_started && !pl->m_hasCompletedLevel && s_runtime.totalFrames > 0) {
            while (s_runtime.replayPlaybackCursor < s_runtime.replayEvents.size() &&
                   s_runtime.replayEvents[s_runtime.replayPlaybackCursor].frame < s_runtime.totalFrames) {
                s_runtime.replayPlaybackCursor++;
            }
        }
    }
    s_runtime.replayDirty = false;
    s_runtime.continueAfterPlayback = false;
    frame_counter::invalidateCache();

    if (notify) {
        showQuickToast(
            fmt::format("Loaded '{}' ({} inputs)", clean, s_runtime.replayEvents.size()),
            ToastIcon::Success,
            0.75f
        );
    }
    return true;
}

void saveCurrentReplay(bool notify) {
    if (!notify && !s_runtime.replayDirty) return;

    std::string fname = Config::get().getString("replay.filename", "");
    if (fname.empty()) {
        if (auto* pl = PlayLayer::get(); pl && pl->m_level) {
            fname = pl->m_level->m_levelName;
        }
        if (fname.empty()) fname = "axis_replay";
        fname = sanitizeFilename(fname);
        Config::get().setString("replay.filename", fname);
    } else {
        fname = sanitizeFilename(fname);
    }

    auto const& fast = Config::get().fast();
    int activeTps = fast.physicsTpsEnabled ? std::max(60, fast.physicsTps) : 240;

    matjson::Value root = matjson::Value::object();
    root["format"] = "axis-replay-v2";
    root["fps"] = activeTps;

    std::vector<matjson::Value> arr;
    arr.reserve(s_runtime.replayEvents.size());
    for (auto const& ev : s_runtime.replayEvents) {
        matjson::Value item = matjson::Value::object();
        item["frame"] = ev.frame;
        item["button"] = ev.button;
        item["p2"] = ev.player2;
        item["down"] = ev.down;
        if (ev.stepOffset > 0.0001) {
            item["stepOffset"] = ev.stepOffset;
        }
        item["x"] = ev.x;
        item["y"] = ev.y;
        item["rot"] = ev.rotation;
        item["yVel"] = ev.yVel;
        arr.push_back(std::move(item));
    }
    root["inputs"] = std::move(arr);

    auto path = getReplaysDir() / (fname + ".json");
    if (writeTextAtomic(path, root.dump(2))) {
        s_runtime.replayDirty = false;
        if (notify) {
            showQuickToast(fmt::format("Saved '{}'", fname), ToastIcon::Success, 0.75f);
        }
    }
}

void clearCurrentReplay() {
    s_runtime.replayEvents.clear();
    s_runtime.replayPlaybackCursor = 0;
    s_runtime.replayDirty = false;
    s_runtime.continueAfterPlayback = false;
    s_checkpointFrames.clear();
    frame_counter::invalidateCache();
    showQuickToast("Cleared replay buffer", ToastIcon::Info, 0.65f);
}

void deleteCurrentReplay() {
    std::string fname = sanitizeFilename(Config::get().getString("replay.filename", ""));
    if (fname.empty()) return;
    std::error_code ec;
    bool removed = std::filesystem::remove(getReplaysDir() / (fname + ".json"), ec);
    removed = std::filesystem::remove(getReplaysDir() / (fname + ".gdr"), ec) || removed;
    if (removed) {
        showQuickToast(fmt::format("Deleted '{}'", fname), ToastIcon::Info, 0.70f);
    }
}

bool renameReplay(const std::string& oldName, const std::string& newName) {
    std::string cleanOld = sanitizeFilename(oldName);
    std::string cleanNew = sanitizeFilename(newName);
    if (cleanOld.empty() || cleanNew.empty() || cleanOld == cleanNew) return false;

    auto dir = getReplaysDir();
    std::error_code ec;
    bool renamedAny = false;
    for (const char* ext : {".json", ".gdr", ".exported.json"}) {
        auto src = dir / (cleanOld + ext);
        auto dst = dir / (cleanNew + ext);
        if (std::filesystem::exists(src, ec)) {
            if (std::filesystem::exists(dst, ec)) {
                showQuickToast(fmt::format("'{}' already exists", cleanNew), ToastIcon::Warning, 0.9f);
                return false;
            }
            std::filesystem::rename(src, dst, ec);
            if (!ec) {
                renamedAny = true;
            }
        }
    }
    if (renamedAny) {
        auto& cfg = Config::get();
        if (sanitizeFilename(cfg.getString("replay.filename", "")) == cleanOld) {
            cfg.setString("replay.filename", cleanNew);
            cfg.markDirty();
        }
        showQuickToast(fmt::format("Renamed '{}' -> '{}'", cleanOld, cleanNew), ToastIcon::Success, 0.85f);
    }
    return renamedAny;
}

void convertCurrentReplay(bool toJson) {
    saveCurrentReplay(false);
    std::string fname = sanitizeFilename(Config::get().getString("replay.filename", "axis_replay"));
    std::string ext = toJson ? ".exported.json" : ".gdr";
    auto outPath = getReplaysDir() / (fname + ext);

    auto const& fast = Config::get().fast();
    int activeTps = fast.physicsTpsEnabled ? std::max(60, fast.physicsTps) : 240;

    matjson::Value gdr = matjson::Value::object();
    gdr["author"] = "Axis";
    gdr["description"] = "Exported from Axis Mod Menu";
    gdr["framerate"] = activeTps;
    gdr["gameVersion"] = 22081;

    std::vector<matjson::Value> inputs;
    inputs.reserve(s_runtime.replayEvents.size());
    for (auto const& ev : s_runtime.replayEvents) {
        matjson::Value in = matjson::Value::object();
        in["frame"] = ev.frame;
        in["btn"] = ev.button;
        in["2p"] = ev.player2;
        in["down"] = ev.down;
        if (ev.stepOffset > 0.0001) {
            in["stepOffset"] = ev.stepOffset;
        }
        inputs.push_back(std::move(in));
    }
    gdr["inputs"] = std::move(inputs);

    if (writeTextAtomic(outPath, gdr.dump(2))) {
        showQuickToast(fmt::format("Exported {}{}", fname, ext), ToastIcon::Success, 0.80f);
    }
}

void continueSavedReplay() {
    if (s_runtime.replayEvents.empty()) {
        std::string fn = Config::get().getString("replay.filename", "");
        if (!fn.empty()) loadReplay(fn);
    }
    if (s_runtime.replayEvents.empty()) {
        showQuickToast("Load or record a macro first", ToastIcon::Warning, 0.80f);
        return;
    }

    auto* pl = PlayLayer::get();
    if (pl && pl->m_started && !pl->m_hasCompletedLevel && s_runtime.totalFrames > 0) {
        int curFrame = s_runtime.totalFrames;
        auto& evs = s_runtime.replayEvents;
        evs.erase(
            std::remove_if(evs.begin(), evs.end(), [curFrame](ReplayInputEvent const& e) {
                return e.frame > curFrame;
            }),
            evs.end()
        );
        s_runtime.replayPlaybackCursor = evs.size();
        s_runtime.continueAfterPlayback = false;
        s_runtime.replayDirty = true;
        Config::get().setInt("replay.state", 1);
        Config::get().markDirty();
        showQuickToast(fmt::format("Recording from frame {}", curFrame), ToastIcon::Success, 0.80f);
    } else {
        s_runtime.replayPlaybackCursor = 0;
        s_runtime.continueAfterPlayback = true;
        Config::get().setInt("replay.state", 2);
        Config::get().markDirty();
        showQuickToast("Continue armed: plays macro then records", ToastIcon::Info, 0.85f);
    }
}

void openReplaysFolder() {
    geode::utils::file::openFolder(getReplaysDir().string());
}

namespace {

static std::string toLowerAscii(std::string s) {
    for (char& ch : s) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return s;
}

static bool isGenericGeneratedStem(std::string const& stem) {
    std::string low = toLowerAscii(stem);
    if (low.empty()) return true;
    if (low.rfind("level_", 0) == 0 || low.rfind("autosave", 0) == 0 ||
        low.rfind("backup_", 0) == 0 || low.rfind("temp_", 0) == 0) {
        return true;
    }
    bool allDigitsOrUnderscore = true;
    for (unsigned char ch : low) {
        if (!std::isdigit(ch) && ch != '_' && ch != '-') {
            allDigitsOrUnderscore = false;
            break;
        }
    }
    return allDigitsOrUnderscore;
}

static std::string stripReplaySubExtensions(std::string stem) {
    for (;;) {
        std::string low = toLowerAscii(stem);
        bool stripped = false;
        for (std::string_view suf : {".gdr2", ".gdr", ".mhr", ".exported", ".slc"}) {
            if (low.size() > suf.size() &&
                low.compare(low.size() - suf.size(), suf.size(), suf) == 0) {
                stem.resize(stem.size() - suf.size());
                stripped = true;
                break;
            }
        }
        if (!stripped) break;
    }
    return stem;
}

static uint64_t hashMacroEvents(std::vector<ReplayInputEvent> const& evs) {
    uint64_t h = 14695981039346656037ULL;
    auto mix = [&](uint64_t v) {
        h ^= v;
        h *= 1099511628211ULL;
    };
    mix(evs.size());
    for (auto const& e : evs) {
        mix(static_cast<uint64_t>(e.frame));
        mix(static_cast<uint64_t>(e.button));
        mix(e.down ? 1ULL : 2ULL);
        mix(e.player2 ? 3ULL : 4ULL);
        mix(static_cast<uint64_t>(std::llround(e.stepOffset * 10000.0)));
    }
    return h;
}

static int scaleFrameTo240(int rawFrame, double srcFps) {
    if (srcFps <= 1.0 || std::abs(srcFps - 240.0) < 0.01) {
        return rawFrame;
    }
    int scaled = static_cast<int>(std::lround(static_cast<double>(rawFrame) * (240.0 / srcFps)));
    return (rawFrame > 0) ? std::max(1, scaled) : std::max(0, scaled);
}

struct ParsedExternalMacro {
    std::vector<ReplayInputEvent> events;
    std::string botTag;
    std::string levelName;
    std::string macroName;
};

template <typename T>
static bool readLE(uint8_t const* data, size_t size, size_t& pos, T& out) {
    if (pos + sizeof(T) > size) return false;
    std::memcpy(&out, data + pos, sizeof(T));
    pos += sizeof(T);
    return true;
}

static bool readCString(uint8_t const* data, size_t size, size_t& pos, std::string& out) {
    size_t start = pos;
    while (pos < size && data[pos] != 0) {
        if (pos - start > 4096) return false;
        pos++;
    }
    if (pos >= size) return false;
    out.assign(reinterpret_cast<char const*>(data + start), pos - start);
    pos++; // skip '\0'
    return true;
}

static bool readULEB128(uint8_t const* data, size_t size, size_t& pos, uint64_t& out) {
    out = 0;
    int shift = 0;
    for (int i = 0; i < 10; ++i) {
        if (pos >= size) return false;
        uint8_t b = data[pos++];
        out |= static_cast<uint64_t>(b & 0x7Fu) << shift;
        if ((b & 0x80u) == 0) return true;
        shift += 7;
    }
    return false;
}

// Minimal MessagePack reader for GDR1 binary / MessagePack macros
struct MsgPackReader {
    uint8_t const* data = nullptr;
    size_t size = 0;
    size_t pos = 0;
    int depth = 0;

    template <typename T>
    bool readBE(T& out) {
        if (pos + sizeof(T) > size) return false;
        uint8_t buf[sizeof(T)]{};
        for (size_t i = 0; i < sizeof(T); ++i) {
            buf[sizeof(T) - 1 - i] = data[pos + i];
        }
        std::memcpy(&out, buf, sizeof(T));
        pos += sizeof(T);
        return true;
    }

    bool parseValue(matjson::Value& out) {
        if (depth > 32 || pos >= size) return false;
        uint8_t tag = data[pos++];

        if (tag <= 0x7f) {
            out = static_cast<int64_t>(tag);
            return true;
        }
        if (tag >= 0xe0) {
            out = static_cast<int64_t>(static_cast<int8_t>(tag));
            return true;
        }
        if ((tag & 0xe0) == 0xa0) {
            size_t len = tag & 0x1f;
            if (pos + len > size) return false;
            out = std::string(reinterpret_cast<char const*>(data + pos), len);
            pos += len;
            return true;
        }
        if ((tag & 0xf0) == 0x90) {
            return parseArray(tag & 0x0f, out);
        }
        if ((tag & 0xf0) == 0x80) {
            return parseMap(tag & 0x0f, out);
        }

        switch (tag) {
            case 0xc0: out = nullptr; return true;
            case 0xc2: out = false; return true;
            case 0xc3: out = true; return true;
            case 0xc4: { uint8_t l = 0; if (!readBE(l) || pos + l > size) return false; pos += l; out = nullptr; return true; }
            case 0xc5: { uint16_t l = 0; if (!readBE(l) || pos + l > size) return false; pos += l; out = nullptr; return true; }
            case 0xc6: { uint32_t l = 0; if (!readBE(l) || pos + l > size) return false; pos += l; out = nullptr; return true; }
            case 0xca: { float v = 0; if (!readBE(v)) return false; out = static_cast<double>(v); return true; }
            case 0xcb: { double v = 0; if (!readBE(v)) return false; out = v; return true; }
            case 0xcc: { uint8_t v = 0; if (!readBE(v)) return false; out = static_cast<int64_t>(v); return true; }
            case 0xcd: { uint16_t v = 0; if (!readBE(v)) return false; out = static_cast<int64_t>(v); return true; }
            case 0xce: { uint32_t v = 0; if (!readBE(v)) return false; out = static_cast<int64_t>(v); return true; }
            case 0xcf: { uint64_t v = 0; if (!readBE(v)) return false; out = static_cast<int64_t>(v); return true; }
            case 0xd0: { int8_t v = 0; if (!readBE(v)) return false; out = static_cast<int64_t>(v); return true; }
            case 0xd1: { int16_t v = 0; if (!readBE(v)) return false; out = static_cast<int64_t>(v); return true; }
            case 0xd2: { int32_t v = 0; if (!readBE(v)) return false; out = static_cast<int64_t>(v); return true; }
            case 0xd3: { int64_t v = 0; if (!readBE(v)) return false; out = v; return true; }
            case 0xd9: {
                uint8_t l = 0;
                if (!readBE(l) || pos + l > size) return false;
                out = std::string(reinterpret_cast<char const*>(data + pos), l);
                pos += l;
                return true;
            }
            case 0xda: {
                uint16_t l = 0;
                if (!readBE(l) || pos + l > size) return false;
                out = std::string(reinterpret_cast<char const*>(data + pos), l);
                pos += l;
                return true;
            }
            case 0xdb: {
                uint32_t l = 0;
                if (!readBE(l) || pos + l > size) return false;
                out = std::string(reinterpret_cast<char const*>(data + pos), l);
                pos += l;
                return true;
            }
            case 0xdc: { uint16_t n = 0; if (!readBE(n)) return false; return parseArray(n, out); }
            case 0xdd: { uint32_t n = 0; if (!readBE(n)) return false; return parseArray(n, out); }
            case 0xde: { uint16_t n = 0; if (!readBE(n)) return false; return parseMap(n, out); }
            case 0xdf: { uint32_t n = 0; if (!readBE(n)) return false; return parseMap(n, out); }
            default: return false;
        }
    }

    bool parseArray(size_t count, matjson::Value& out) {
        if (count > 2000000) return false;
        depth++;
        std::vector<matjson::Value> arr;
        arr.reserve(std::min<size_t>(count, 4096));
        for (size_t i = 0; i < count; ++i) {
            matjson::Value elem;
            if (!parseValue(elem)) { depth--; return false; }
            arr.push_back(std::move(elem));
        }
        depth--;
        out = std::move(arr);
        return true;
    }

    bool parseMap(size_t count, matjson::Value& out) {
        if (count > 500000) return false;
        depth++;
        matjson::Value obj = matjson::Value::object();
        for (size_t i = 0; i < count; ++i) {
            matjson::Value k, v;
            if (!parseValue(k) || !parseValue(v)) { depth--; return false; }
            std::string keyStr = k.isString() ? k.asString().unwrapOr("") : k.dump();
            if (!keyStr.empty()) {
                obj[keyStr] = std::move(v);
            }
        }
        depth--;
        out = std::move(obj);
        return true;
    }
};

static bool tryExtractFromJsonValue(
    matjson::Value const& root,
    ParsedExternalMacro& out
) {
    if (!root.isObject()) return false;

    double srcFps = 240.0;
    if (root.contains("framerate")) srcFps = root["framerate"].asDouble().unwrapOr(240.0);
    else if (root.contains("fps")) srcFps = root["fps"].asDouble().unwrapOr(240.0);
    else if (root.contains("FPS")) srcFps = root["FPS"].asDouble().unwrapOr(240.0);
    else if (root.contains("meta") && root["meta"].isObject() && root["meta"].contains("fps")) {
        srcFps = root["meta"]["fps"].asDouble().unwrapOr(240.0);
    }
    if (!std::isfinite(srcFps) || srcFps <= 1.0) srcFps = 240.0;

    // Extract human-readable level/macro/bot metadata when present
    auto pickStr = [](matjson::Value const& obj, const char* key) -> std::string {
        if (!obj.isObject() || !obj.contains(key)) return {};
        return obj[key].asString().unwrapOr("");
    };
    if (root.contains("levelInfo") && root["levelInfo"].isObject()) {
        out.levelName = pickStr(root["levelInfo"], "name");
    } else if (root.contains("level") && root["level"].isObject()) {
        out.levelName = pickStr(root["level"], "name");
    } else if (root.contains("levelName")) {
        out.levelName = pickStr(root, "levelName");
    } else if (root.contains("level_name")) {
        out.levelName = pickStr(root, "level_name");
    }

    if (root.contains("macroName")) out.macroName = pickStr(root, "macroName");
    else if (root.contains("name")) out.macroName = pickStr(root, "name");
    else if (root.contains("title")) out.macroName = pickStr(root, "title");

    std::string metaBot;
    if (root.contains("botInfo") && root["botInfo"].isObject()) metaBot = pickStr(root["botInfo"], "name");
    else if (root.contains("bot") && root["bot"].isObject()) metaBot = pickStr(root["bot"], "name");
    else if (root.contains("author")) metaBot = pickStr(root, "author");

    auto readBoolFlex = [](matjson::Value const& obj, const char* key, bool defVal, bool* found = nullptr) -> bool {
        if (!obj.contains(key)) {
            if (found) *found = false;
            return defVal;
        }
        auto const& v = obj[key];
        if (v.isBool()) {
            if (found) *found = true;
            return v.asBool().unwrapOr(defVal);
        }
        if (v.isNumber()) {
            if (found) *found = true;
            return v.as<int>().unwrapOr(defVal ? 1 : 0) != 0;
        }
        if (found) *found = false;
        return defVal;
    };

    // 1) GDR / Axis / xdBot / GDH ("inputs"), Tristi ("actions"), or MHR ("events")
    const char* arrKey = nullptr;
    std::string fallbackTag;
    if (root.contains("inputs") && root["inputs"].isArray()) {
        arrKey = "inputs";
        fallbackTag = "GDR";
    } else if (root.contains("actions") && root["actions"].isArray()) {
        arrKey = "actions";
        fallbackTag = "Tristi";
    } else if (root.contains("events") && root["events"].isArray()) {
        arrKey = "events";
        fallbackTag = "MHR";
    }

    if (arrKey) {
        auto const& arr = root[arrKey].asArray().unwrap();
        out.events.clear();
        out.events.reserve(arr.size());
        size_t explicitStateCount = 0;

        for (auto const& item : arr) {
            if (!item.isObject()) continue;
            ReplayInputEvent ev;

            int rawFrame = 0;
            bool hasFrame = false;
            if (item.contains("frame") && item["frame"].isNumber()) { rawFrame = item["frame"].as<int>().unwrapOr(0); hasFrame = true; }
            else if (item.contains("f") && item["f"].isNumber()) { rawFrame = item["f"].as<int>().unwrapOr(0); hasFrame = true; }
            if (!hasFrame || rawFrame < 0) continue;
            ev.frame = scaleFrameTo240(rawFrame, srcFps);

            bool hasDown = false;
            if (item.contains("down")) ev.down = readBoolFlex(item, "down", true, &hasDown);
            else if (item.contains("hold")) ev.down = readBoolFlex(item, "hold", true, &hasDown);
            else if (item.contains("push")) ev.down = readBoolFlex(item, "push", true, &hasDown);
            if (!hasDown) continue; // Strict filter: real replay inputs always encode press/release
            explicitStateCount++;

            if (item.contains("button")) ev.button = item["button"].as<int>().unwrapOr(1);
            else if (item.contains("btn")) ev.button = item["btn"].as<int>().unwrapOr(1);
            else if (item.contains("a")) ev.button = item["a"].as<int>().unwrapOr(1);
            ev.button = std::clamp(ev.button, 1, 3);

            if (item.contains("p2")) ev.player2 = readBoolFlex(item, "p2", false);
            else if (item.contains("2p")) ev.player2 = readBoolFlex(item, "2p", false);
            else if (item.contains("player2")) ev.player2 = readBoolFlex(item, "player2", false);

            if (item.contains("stepOffset")) ev.stepOffset = item["stepOffset"].asDouble().unwrapOr(0.0);
            else if (item.contains("step_offset")) ev.stepOffset = item["step_offset"].asDouble().unwrapOr(0.0);
            else if (item.contains("subFrame")) ev.stepOffset = item["subFrame"].asDouble().unwrapOr(0.0);
            else if (item.contains("subframe")) ev.stepOffset = item["subframe"].asDouble().unwrapOr(0.0);
            if (!std::isfinite(ev.stepOffset)) ev.stepOffset = 0.0;
            ev.stepOffset = std::clamp(ev.stepOffset, 0.0, 0.9999);

            if (item.contains("x")) ev.x = static_cast<float>(item["x"].asDouble().unwrapOr(0.0));
            if (item.contains("y")) ev.y = static_cast<float>(item["y"].asDouble().unwrapOr(0.0));
            out.events.push_back(ev);
        }

        if (explicitStateCount < 2) return false;
        out.botTag = !metaBot.empty() ? metaBot : fallbackTag;
        return !out.events.empty();
    }

    // 2) Echo Replay JSON ("Echo Replay")
    if (root.contains("Echo Replay") && root["Echo Replay"].isArray()) {
        out.botTag = "Echo";
        auto const& arr = root["Echo Replay"].asArray().unwrap();
        out.events.clear();
        out.events.reserve(arr.size());
        for (auto const& item : arr) {
            if (!item.isObject() || !item.contains("Frame")) continue;
            bool hasHold = false;
            ReplayInputEvent ev;
            ev.frame = scaleFrameTo240(item["Frame"].as<int>().unwrapOr(0), srcFps);
            ev.down = readBoolFlex(item, "Hold", true, &hasHold);
            if (!hasHold) continue;
            ev.player2 = readBoolFlex(item, "Player 2", false);
            ev.button = item.contains("Button") ? std::clamp(item["Button"].as<int>().unwrapOr(1), 1, 3) : 1;
            out.events.push_back(ev);
        }
        return out.events.size() >= 2;
    }

    // 3) TASBot JSON ("macro")
    if (root.contains("macro") && root["macro"].isArray()) {
        out.botTag = "TASBot";
        auto const& arr = root["macro"].asArray().unwrap();
        out.events.clear();
        out.events.reserve(arr.size() * 2);
        for (auto const& item : arr) {
            if (!item.isObject() || !item.contains("frame")) continue;
            int f = scaleFrameTo240(item["frame"].as<int>().unwrapOr(0), srcFps);
            auto parseSide = [&](const char* key, bool p2) {
                if (!item.contains(key) || !item[key].isObject()) return;
                auto const& side = item[key];
                int click = side.contains("click") ? side["click"].as<int>().unwrapOr(0) : 0;
                if (click == 1 || click == 2) {
                    ReplayInputEvent ev;
                    ev.frame = f;
                    ev.button = 1;
                    ev.player2 = p2;
                    ev.down = (click == 1);
                    out.events.push_back(ev);
                }
            };
            parseSide("player_1", false);
            parseSide("player_2", true);
        }
        return out.events.size() >= 2;
    }

    return false;
}

static bool tryParseSilicateBinary(uint8_t const* data, size_t size, ParsedExternalMacro& out) {
    if (size < 16 || std::memcmp(data, "SLCRPLY", 7) != 0) return false;
    size_t pos = 7;
    uint8_t version = 0;
    if (!readLE(data, size, pos, version) || version < 3) return false;
    double tps = 240.0;
    uint32_t count = 0;
    if (!readLE(data, size, pos, tps) || !readLE(data, size, pos, count)) return false;
    if (!std::isfinite(tps) || tps < 30.0 || tps > 5000.0) tps = 240.0;
    if (count > 2000000) return false;

    out.events.clear();
    out.events.reserve(std::min<uint32_t>(count, 4096));
    for (uint32_t i = 0; i < count; ++i) {
        int64_t frame = 0;
        uint8_t flags = 0;
        if (!readLE(data, size, pos, frame) || !readLE(data, size, pos, flags)) break;
        if ((flags & 0x08u) != 0) {
            double newTps = 240.0;
            if (!readLE(data, size, pos, newTps)) break;
            if (std::isfinite(newTps) && newTps >= 30.0) tps = newTps;
            continue;
        }
        double offset = 0.0;
        if (!readLE(data, size, pos, offset)) offset = 0.0;
        ReplayInputEvent ev;
        ev.frame = scaleFrameTo240(static_cast<int>(frame), tps);
        ev.down = (flags & 0x01u) != 0;
        ev.player2 = (flags & 0x02u) != 0;
        ev.button = std::clamp(1 + static_cast<int>((flags >> 4) & 0x03u), 1, 3);
        ev.stepOffset = std::isfinite(offset) ? std::clamp(offset, 0.0, 0.9999) : 0.0;
        out.events.push_back(ev);
    }
    out.botTag = "Silicate";
    return out.events.size() >= 2;
}

static bool tryParseGdrBinary(uint8_t const* data, size_t size, ParsedExternalMacro& out) {
    if (size < 12 || std::memcmp(data, "GDR", 3) != 0) return false;

    // A) Legacy fixed-struct GDR binary ("GDR\0" + uint16 version)
    if (data[3] == 0) {
        size_t pos = 4;
        uint16_t fmtVer = 0;
        if (readLE(data, size, pos, fmtVer) && (fmtVer == 1 || fmtVer == 2)) {
            std::string author, desc;
            float duration = 0.0f, framerate = 240.0f;
            uint32_t numInputs = 0;
            if (readCString(data, size, pos, author) &&
                readCString(data, size, pos, desc) &&
                readLE(data, size, pos, duration) &&
                pos + 8 <= size) {
                pos += 8;
                if (readLE(data, size, pos, framerate) && readLE(data, size, pos, numInputs)) {
                    double srcFps = (std::isfinite(framerate) && framerate > 1.0f) ? framerate : 240.0;
                    if (numInputs > 0 && numInputs <= 2000000 && pos + numInputs * 7 <= size) {
                        out.events.clear();
                        out.events.reserve(numInputs);
                        for (uint32_t i = 0; i < numInputs; ++i) {
                            uint32_t f = 0;
                            uint8_t btn = 1, p2 = 0, down = 0;
                            if (!readLE(data, size, pos, f) || !readLE(data, size, pos, btn) ||
                                !readLE(data, size, pos, p2) || !readLE(data, size, pos, down)) {
                                break;
                            }
                            ReplayInputEvent ev;
                            ev.frame = scaleFrameTo240(static_cast<int>(f), srcFps);
                            ev.button = std::clamp<int>(btn, 1, 3);
                            ev.player2 = (p2 != 0);
                            ev.down = (down != 0);
                            out.events.push_back(ev);
                        }
                        out.botTag = !author.empty() ? author : "GDR";
                        if (out.events.size() >= 2) return true;
                    }
                }
            }
        }
    }

    // B) Modern GDR2 varint format ("GDR" + LEB128 varints)
    size_t pos = 3;
    uint64_t version = 0, duration = 0, gameVer = 0, fpsVar = 240, seed = 0, coins = 0;
    uint64_t botVer = 0, levelId = 0, extSize = 0, deathCount = 0;
    std::string inputTag, author, desc, botName, levelName;
    uint8_t ldm = 0, platformer = 0;

    if (!readULEB128(data, size, pos, version) || version > 16) return false;
    if (!readCString(data, size, pos, inputTag)) return false;
    if (!readCString(data, size, pos, author)) return false;
    if (!readCString(data, size, pos, desc)) return false;
    if (!readULEB128(data, size, pos, duration)) return false;
    if (!readULEB128(data, size, pos, gameVer)) return false;
    if (!readULEB128(data, size, pos, fpsVar)) return false;
    if (!readULEB128(data, size, pos, seed)) return false;
    if (!readULEB128(data, size, pos, coins)) return false;
    if (!readLE(data, size, pos, ldm) || !readLE(data, size, pos, platformer)) return false;
    if (!readCString(data, size, pos, botName)) return false;
    if (!readULEB128(data, size, pos, botVer)) return false;
    if (!readULEB128(data, size, pos, levelId)) return false;
    if (!readCString(data, size, pos, levelName)) return false;
    if (!readULEB128(data, size, pos, extSize) || pos + extSize > size) return false;
    pos += static_cast<size_t>(extSize);

    if (!readULEB128(data, size, pos, deathCount) || deathCount > 500000) return false;
    for (uint64_t d = 0; d < deathCount; ++d) {
        uint64_t df = 0;
        if (!readULEB128(data, size, pos, df)) return false;
    }

    uint64_t inputCount = 0, p1Count = 0;
    if (!readULEB128(data, size, pos, inputCount) || inputCount < 2 || inputCount > 2000000) return false;
    if (!readULEB128(data, size, pos, p1Count) || p1Count > inputCount) return false;

    double srcFps = (fpsVar > 1 && fpsVar <= 5000) ? static_cast<double>(fpsVar) : 240.0;
    size_t inputsStartPos = pos;

    // Helper to decode packed inputs using spec bit-order or LSB-first packing
    auto decodeGdr2Inputs = [&](bool lsbPacking, bool readPerInputExt) -> std::pair<bool, int> {
        size_t p = inputsStartPos;
        out.events.clear();
        out.events.reserve(std::min<uint64_t>(inputCount, 4096));
        uint64_t prevFrameP1 = 0;
        uint64_t prevFrameP2 = 0;

        for (uint64_t i = 0; i < inputCount; ++i) {
            bool isP2 = (i >= p1Count);
            uint64_t delta = 0;
            bool down = false;
            uint8_t btn = 1;

            if (!lsbPacking) {
                // GDReplayFormat README byte-0 layout: [cont:1 | down:1 | (btn:2?) | lowDelta]
                if (p >= size) return {false, -1};
                uint8_t b0 = data[p++];
                down = (b0 & 0x40u) != 0;
                int shift = 6;
                if (platformer) {
                    btn = static_cast<uint8_t>((b0 >> 4) & 0x03u);
                    if (btn < 1 || btn > 3) btn = 1;
                    delta = (b0 & 0x0Fu);
                    shift = 4;
                } else {
                    delta = (b0 & 0x3Fu);
                }
                if ((b0 & 0x80u) != 0) {
                    for (int k = 0; k < 9; ++k) {
                        if (p >= size) return {false, -1};
                        uint8_t bx = data[p++];
                        delta |= static_cast<uint64_t>(bx & 0x7Fu) << shift;
                        if ((bx & 0x80u) == 0) break;
                        shift += 7;
                    }
                }
            } else {
                uint64_t packed = 0;
                if (!readULEB128(data, size, p, packed)) return {false, -1};
                down = (packed & 1ULL) != 0;
                if (platformer) {
                    btn = static_cast<uint8_t>((packed >> 1) & 0x03u);
                    if (btn < 1 || btn > 3) btn = 1;
                    delta = (packed >> 3);
                } else {
                    delta = (packed >> 1);
                }
            }

            if (readPerInputExt) {
                uint64_t inExt = 0;
                if (!readULEB128(data, size, p, inExt) || p + inExt > size) return {false, -1};
                p += static_cast<size_t>(inExt);
            }

            uint64_t& acc = isP2 ? prevFrameP2 : prevFrameP1;
            acc += delta;

            ReplayInputEvent ev;
            ev.frame = scaleFrameTo240(static_cast<int>(std::min<uint64_t>(acc, 100000000ULL)), srcFps);
            ev.button = btn;
            ev.player2 = isP2;
            ev.down = down;
            out.events.push_back(ev);
        }

        if (p != size) return {false, -1};
        int score = 0;
        for (size_t i = 1; i < out.events.size(); ++i) {
            if (out.events[i].player2 == out.events[i - 1].player2 &&
                out.events[i].button == out.events[i - 1].button) {
                score += (out.events[i].down != out.events[i - 1].down) ? 1 : -1;
            }
        }
        return {true, score};
    };

    bool hasExt = !inputTag.empty();
    int bestScore = -1000000;
    bool bestLsb = false;
    bool bestExt = hasExt;
    bool foundAny = false;

    for (bool tryExt : {hasExt, !hasExt}) {
        for (bool tryLsb : {false, true}) {
            auto [ok, sc] = decodeGdr2Inputs(tryLsb, tryExt);
            if (ok && (!foundAny || sc > bestScore)) {
                foundAny = true;
                bestScore = sc;
                bestLsb = tryLsb;
                bestExt = tryExt;
            }
        }
        if (foundAny) break;
    }
    if (!foundAny) return false;

    decodeGdr2Inputs(bestLsb, bestExt);
    out.botTag = !botName.empty() ? botName : (!author.empty() ? author : "GDR2");
    out.levelName = levelName;
    return out.events.size() >= 2;
}

static bool tryParsePathfinderBinary(uint8_t const* data, size_t size, ParsedExternalMacro& out) {
    if (size < 18) return false;
    size_t pos = 0;
    int32_t tps = 240;
    uint32_t n = 0;
    if (!readLE(data, size, pos, tps) || !readLE(data, size, pos, n)) return false;
    if (tps < 60 || tps > 2400 || n < 2 || n > 1000000) return false;
    if (pos + static_cast<size_t>(n) * 5 != size) return false;

    out.events.clear();
    out.events.reserve(n);
    for (uint32_t i = 0; i < n; ++i) {
        int32_t f = 0;
        uint8_t hold = 0;
        if (!readLE(data, size, pos, f) || !readLE(data, size, pos, hold)) break;
        ReplayInputEvent ev;
        ev.frame = scaleFrameTo240(f, static_cast<double>(tps));
        ev.down = (hold != 0);
        ev.button = 1;
        out.events.push_back(ev);
    }
    out.botTag = "Pathfinder";
    return out.events.size() >= 2;
}

static bool tryParseTristiFwm(std::string const& content, ParsedExternalMacro& out) {
    std::istringstream in(content);
    std::string header;
    if (!std::getline(in, header)) return false;
    if (!header.empty() && header.back() == '\r') header.pop_back();
    if (header != "FW1") return false;

    size_t totalFrames = 0, actionCount = 0;
    if (!(in >> totalFrames >> actionCount) || actionCount < 2 || actionCount > 2000000) return false;
    out.events.clear();
    out.events.reserve(actionCount);
    for (size_t i = 0; i < actionCount; ++i) {
        int frame = 0, pushInt = 0, btn = 1, p2Int = 0;
        if (!(in >> frame >> pushInt >> btn >> p2Int)) return false;
        ReplayInputEvent ev;
        ev.frame = std::max(0, frame);
        ev.down = (pushInt != 0);
        ev.button = std::clamp(btn, 1, 3);
        ev.player2 = (p2Int != 0);
        out.events.push_back(ev);
    }
    out.botTag = "Razy/Tristi";
    return out.events.size() >= 2;
}

static bool isMacroFolderPath(std::filesystem::path const& filePath) {
    std::string p = toLowerAscii(filePath.parent_path().string());
    return p.find("macro") != std::string::npos ||
           p.find("replay") != std::string::npos ||
           p.find("xdbot") != std::string::npos ||
           p.find("xdnako") != std::string::npos ||
           p.find("ybot") != std::string::npos ||
           p.find("tasbot") != std::string::npos ||
           p.find("silicate") != std::string::npos ||
           p.find("echobot") != std::string::npos ||
           p.find("tcbot") != std::string::npos ||
           p.find("gdh") != std::string::npos;
}

static bool tryParseCmlBinary(uint8_t const* data, size_t size, ParsedExternalMacro& out) {
    if (size < 6) return false;

    bool encodedStrings = false;
    if (data[0] == 0xd7 && data[1] == 0x8a && data[2] == 0x3e && data[3] == 0x91) {
        encodedStrings = true;
    } else if (data[0] == 'C' && data[1] == 'M' && data[2] == 'L' && data[3] == '\0') {
        encodedStrings = false;
    } else {
        return false;
    }

    auto stringKey = [](size_t index) -> uint8_t {
        uint64_t i = static_cast<uint64_t>(index);
        return static_cast<uint8_t>((i * 0x3du + 0xa7u + ((i >> 1) * 0x11u)) & 0xffu);
    };

    struct CmlByteReader {
        uint8_t const* d;
        size_t sz;
        size_t pos;
        bool enc;

        bool readU8(uint8_t& v) {
            if (pos >= sz) return false;
            v = d[pos++];
            return true;
        }
        bool readBool(bool& v) {
            uint8_t b = 0;
            if (!readU8(b)) return false;
            v = (b != 0);
            return true;
        }
        bool readF32(float& v) {
            if (pos + 4 > sz) return false;
            uint32_t raw = static_cast<uint32_t>(d[pos]) |
                           (static_cast<uint32_t>(d[pos + 1]) << 8) |
                           (static_cast<uint32_t>(d[pos + 2]) << 16) |
                           (static_cast<uint32_t>(d[pos + 3]) << 24);
            pos += 4;
            std::memcpy(&v, &raw, sizeof(float));
            return true;
        }
        bool readVarU64(uint64_t& v) {
            v = 0;
            uint32_t shift = 0;
            while (true) {
                if (shift > 63) return false;
                uint8_t b = 0;
                if (!readU8(b)) return false;
                v |= static_cast<uint64_t>(b & 0x7fu) << shift;
                if ((b & 0x80u) == 0) return true;
                shift += 7;
            }
        }
        bool readVarI64(int64_t& v) {
            uint64_t u = 0;
            if (!readVarU64(u)) return false;
            v = static_cast<int64_t>(u >> 1) ^ (-static_cast<int64_t>(u & 1ULL));
            return true;
        }
        bool readString(std::string& s) {
            uint64_t len64 = 0;
            if (!readVarU64(len64) || len64 > 1048576ULL) return false;
            size_t len = static_cast<size_t>(len64);
            if (pos + len > sz) return false;
            s.resize(len);
            for (size_t i = 0; i < len; ++i) {
                uint8_t b = d[pos + i];
                if (enc) b ^= static_cast<uint8_t>((static_cast<uint64_t>(i) * 0x3du + 0xa7u + ((static_cast<uint64_t>(i) >> 1) * 0x11u)) & 0xffu);
                s[i] = static_cast<char>(b);
            }
            pos += len;
            return true;
        }
    };

    struct CmlBitReader {
        uint8_t const* d;
        size_t sz;
        size_t pos = 0;
        uint8_t buf = 0;
        uint32_t bitsLeft = 0;
        bool enc = false;

        bool readBit(bool& outBit) {
            if (bitsLeft == 0) {
                if (pos >= sz) return false;
                buf = d[pos++];
                bitsLeft = 8;
            }
            bitsLeft--;
            outBit = ((buf >> bitsLeft) & 1u) != 0;
            return true;
        }
        bool readBits(uint32_t count, uint64_t& outVal) {
            outVal = 0;
            for (uint32_t i = 0; i < count; ++i) {
                bool bit = false;
                if (!readBit(bit)) return false;
                outVal = (outVal << 1) | (bit ? 1ULL : 0ULL);
            }
            return true;
        }
        bool readByte(uint8_t& v) {
            uint64_t x = 0;
            if (!readBits(8, x)) return false;
            v = static_cast<uint8_t>(x);
            return true;
        }
        bool readF32(float& v) {
            uint64_t x = 0;
            if (!readBits(32, x)) return false;
            uint32_t raw = static_cast<uint32_t>(x);
            std::memcpy(&v, &raw, sizeof(float));
            return true;
        }
        bool readVarU64(uint64_t& v) {
            v = 0;
            uint32_t shift = 0;
            while (true) {
                if (shift > 63) return false;
                bool cont = false;
                uint64_t chunk = 0;
                if (!readBit(cont) || !readBits(7, chunk)) return false;
                v |= chunk << shift;
                if (!cont) return true;
                shift += 7;
            }
        }
        bool readVarI64(int64_t& v) {
            uint64_t u = 0;
            if (!readVarU64(u)) return false;
            v = static_cast<int64_t>(u >> 1) ^ (-static_cast<int64_t>(u & 1ULL));
            return true;
        }
        bool readString(std::string& s) {
            uint64_t len64 = 0;
            if (!readVarU64(len64) || len64 > 1048576ULL) return false;
            size_t len = static_cast<size_t>(len64);
            s.resize(len);
            for (size_t i = 0; i < len; ++i) {
                uint8_t b = 0;
                if (!readByte(b)) return false;
                if (enc) b ^= static_cast<uint8_t>((static_cast<uint64_t>(i) * 0x3du + 0xa7u + ((static_cast<uint64_t>(i) >> 1) * 0x11u)) & 0xffu);
                s[i] = static_cast<char>(b);
            }
            return true;
        }
    };

    CmlByteReader topReader{data, size, 4, encodedStrings};
    uint64_t version = 0;
    if (!topReader.readVarU64(version)) return false;
    if (!((version >= 1 && version <= 3) || (version >= 5 && version <= 7))) return false;

    std::vector<uint8_t> decompressed;
    uint8_t const* payloadPtr = data + topReader.pos;
    size_t payloadSize = size - topReader.pos;

    if (version >= 5 && version <= 7) {
        uint64_t decompressedSize = 0;
        if (!topReader.readVarU64(decompressedSize)) return false;
        if (decompressedSize == 0 || decompressedSize > 128ULL * 1024ULL * 1024ULL) return false;
        if (topReader.pos >= size) return false;

        unsigned int hint = static_cast<unsigned int>(std::clamp<uint64_t>(decompressedSize + 256ULL, 4096ULL, 64ULL * 1024ULL * 1024ULL));
        unsigned char* inflated = nullptr;
        int outLen = cocos2d::ZipUtils::ccInflateMemoryWithHint(
            const_cast<unsigned char*>(reinterpret_cast<unsigned char const*>(data + topReader.pos)),
            static_cast<unsigned int>(size - topReader.pos),
            &inflated,
            hint
        );
        if (outLen <= 0 || !inflated) {
            delete[] inflated;
            return false;
        }
        decompressed.assign(inflated, inflated + outLen);
        if (static_cast<unsigned int>(outLen) <= hint) {
            delete[] inflated;
        } else {
            std::free(inflated);
        }
        payloadPtr = decompressed.data();
        payloadSize = decompressed.size();
    }

    std::string author, description, botName, botVersion, macroName;
    float f1 = 0.0f, f2 = 0.0f, f3 = 0.0f, fps = 240.0f;
    int64_t unkA = 0, unkB = 0, lastFrame = 0;
    bool unkFlag = false;
    uint64_t seed = 0, inputCount = 0;

    if (version == 7) {
        constexpr int64_t kCmlSubtickScale = 1000000LL;
        CmlBitReader br{payloadPtr, payloadSize, 0, 0, 0, encodedStrings};
        if (!br.readString(author) || !br.readString(description) ||
            !br.readF32(f1) || !br.readF32(f2) || !br.readF32(f3) || !br.readF32(fps) ||
            !br.readVarI64(unkA) || !br.readVarI64(unkB) || !br.readBit(unkFlag) ||
            !br.readVarI64(lastFrame) || !br.readString(botName) || !br.readString(botVersion) ||
            !br.readVarU64(seed) || !br.readString(macroName) ||
            !br.readVarU64(inputCount)) {
            return false;
        }
        if (inputCount == 0 || inputCount > 2000000ULL) return false;
        double srcFps = (std::isfinite(fps) && fps > 1.0f && fps <= 5000.0f) ? static_cast<double>(fps) : 240.0;

        out.events.clear();
        out.events.reserve(std::min<size_t>(static_cast<size_t>(inputCount), 8192));
        int64_t subtick = 0;
        for (uint64_t i = 0; i < inputCount; ++i) {
            bool isExactFrame = false;
            int64_t delta = 0;
            if (!br.readBit(isExactFrame)) return false;
            if (isExactFrame) {
                delta = kCmlSubtickScale;
            } else if (!br.readVarI64(delta)) {
                return false;
            }
            subtick = static_cast<int64_t>(static_cast<uint64_t>(subtick) + static_cast<uint64_t>(delta));
            int64_t clamped = std::max<int64_t>(0, subtick);
            int64_t rawF = clamped / kCmlSubtickScale;
            int64_t rem = clamped % kCmlSubtickScale;
            if (rawF > 100000000LL) return false;

            uint8_t flags = 0;
            if (!br.readByte(flags)) return false;
            int btnIdx = static_cast<int>((flags >> 2) & 0x0fu);

            ReplayInputEvent ev;
            double scaledTotal = (static_cast<double>(rawF) + static_cast<double>(rem) / 1000000.0) * (240.0 / srcFps);
            int scaledFrame = static_cast<int>(std::floor(scaledTotal + 1e-9));
            ev.frame = std::max(0, scaledFrame);
            ev.stepOffset = std::clamp(scaledTotal - static_cast<double>(scaledFrame), 0.0, 0.9999);
            ev.button = (btnIdx == 2 || btnIdx == 3) ? btnIdx : 1;
            ev.player2 = (flags & 0x02u) != 0;
            ev.down = (flags & 0x01u) != 0;
            out.events.push_back(ev);
        }
    } else {
        CmlByteReader br{payloadPtr, payloadSize, 0, encodedStrings};
        if (!br.readString(author) || !br.readString(description) ||
            !br.readF32(f1) || !br.readF32(f2) || !br.readF32(f3) || !br.readF32(fps) ||
            !br.readVarI64(unkA) || !br.readVarI64(unkB) || !br.readBool(unkFlag) ||
            !br.readVarI64(lastFrame) || !br.readString(botName) || !br.readString(botVersion) ||
            !br.readVarU64(seed) || !br.readString(macroName) ||
            !br.readVarU64(inputCount)) {
            return false;
        }
        if (inputCount == 0 || inputCount > 2000000ULL) return false;
        double srcFps = (std::isfinite(fps) && fps > 1.0f && fps <= 5000.0f) ? static_cast<double>(fps) : 240.0;

        out.events.clear();
        out.events.reserve(std::min<size_t>(static_cast<size_t>(inputCount), 8192));
        int64_t frame = 0;
        for (uint64_t i = 0; i < inputCount; ++i) {
            int64_t delta = 0;
            uint8_t flags = 0;
            if (!br.readVarI64(delta) || !br.readU8(flags)) return false;
            frame += delta;
            if (frame < 0) return false;
            int btnIdx = static_cast<int>((flags >> 2) & 0x0fu);

            int64_t rawF = 0;
            int64_t rem = 0;
            if (version >= 5 && version <= 6) {
                rawF = frame / 1000000LL;
                rem = frame % 1000000LL;
            } else {
                rawF = frame;
            }
            if (rawF > 100000000LL) return false;

            ReplayInputEvent ev;
            double scaledTotal = (static_cast<double>(rawF) + static_cast<double>(rem) / 1000000.0) * (240.0 / srcFps);
            int scaledFrame = static_cast<int>(std::floor(scaledTotal + 1e-9));
            ev.frame = std::max(0, scaledFrame);
            ev.stepOffset = std::clamp(scaledTotal - static_cast<double>(scaledFrame), 0.0, 0.9999);
            ev.button = (btnIdx == 2 || btnIdx == 3) ? btnIdx : 1;
            ev.player2 = (flags & 0x02u) != 0;
            ev.down = (flags & 0x01u) != 0;
            out.events.push_back(ev);
        }
    }

    (void)stringKey;
    out.macroName = macroName;
    out.botTag = !botName.empty() ? botName : (!author.empty() ? author : "xdBot");
    return !out.events.empty();
}

static bool tryParsePlainTextMacro(
    std::string const& content,
    bool inMacroFolder,
    ParsedExternalMacro& out
) {
    std::istringstream iss(content);
    std::string line;
    double fps = 240.0;
    bool hasFpsHeader = false;
    std::vector<ReplayInputEvent> parsed;
    int lineIdx = 0;
    int prevFrame = -1;

    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        if (line[0] == '#' || line[0] == '/') continue;

        if (lineIdx == 0) {
            std::string low = toLowerAscii(line);
            if (low.find("fps") != std::string::npos) {
                std::string digits;
                for (char ch : line) {
                    if (std::isdigit(static_cast<unsigned char>(ch)) || ch == '.') digits.push_back(ch);
                }
                if (!digits.empty()) {
                    try {
                        fps = std::stod(digits);
                        hasFpsHeader = true;
                    } catch (...) {}
                }
                lineIdx++;
                continue;
            }
            bool onlyNum = true;
            for (char ch : line) {
                if (!std::isdigit(static_cast<unsigned char>(ch)) && ch != '.') { onlyNum = false; break; }
            }
            if (onlyNum) {
                try {
                    double v = std::stod(line);
                    if (v >= 30.0 && v <= 5000.0) {
                        fps = v;
                        hasFpsHeader = true;
                    }
                } catch (...) {}
                lineIdx++;
                continue;
            }
        }
        lineIdx++;

        std::istringstream ls(line);
        int f = 0, downInt = 0, p2Int = 0, btn = 1;
        if (!(ls >> f >> downInt)) {
            return false;
        }
        if (f < 0 || f < prevFrame || (downInt != 0 && downInt != 1)) return false;
        prevFrame = f;

        if (ls >> p2Int) {
            if (p2Int != 0 && p2Int != 1) return false;
            if (ls >> btn) {
                if (btn < 1 || btn > 3) btn = 1;
            }
        }
        ReplayInputEvent ev;
        ev.frame = scaleFrameTo240(f, fps);
        ev.down = (downInt != 0);
        ev.player2 = (p2Int != 0);
        ev.button = btn;
        parsed.push_back(ev);
    }

    // Outside known macro/bot folders, require an explicit FPS header + at least 6 inputs
    // so non-macro stats/cache .txt files (e.g. level_<id>_v3.txt) never false-positive.
    if (!inMacroFolder && (!hasFpsHeader || parsed.size() < 6)) return false;
    if (parsed.size() < 2) return false;
    out.events = std::move(parsed);
    out.botTag = "Text";
    return true;
}

static bool tryParseAnyBotMacroFile(
    std::filesystem::path const& filePath,
    ParsedExternalMacro& out
) {
    out = ParsedExternalMacro{};
    std::error_code ec;
    auto fsize = std::filesystem::file_size(filePath, ec);
    if (ec || fsize < 8 || fsize > 24 * 1024 * 1024) return false;

    std::ifstream ifs(filePath, std::ios::binary);
    if (!ifs.is_open()) return false;
    std::string content(static_cast<size_t>(fsize), '\0');
    if (!ifs.read(content.data(), static_cast<std::streamsize>(fsize))) return false;

    auto const* bytes = reinterpret_cast<uint8_t const*>(content.data());
    size_t len = content.size();
    std::string ext = toLowerAscii(filePath.extension().string());

    auto sortEvents = [&]() {
        std::stable_sort(out.events.begin(), out.events.end(), [](ReplayInputEvent const& a, ReplayInputEvent const& b) {
            if (a.frame != b.frame) return a.frame < b.frame;
            return a.stepOffset < b.stepOffset;
        });
    };

    // 1) Binary magic headers (Silicate, GDR1/2, xdBot CML v1-v7, Tristi, Pathfinder)
    if (len >= 6 &&
        ((bytes[0] == 0xd7 && bytes[1] == 0x8a && bytes[2] == 0x3e && bytes[3] == 0x91) ||
         std::memcmp(bytes, "CML\0", 4) == 0)) {
        if (tryParseCmlBinary(bytes, len, out)) { sortEvents(); return true; }
    }
    if (len >= 8 && std::memcmp(bytes, "SLCRPLY", 7) == 0) {
        if (tryParseSilicateBinary(bytes, len, out)) { sortEvents(); return true; }
    }
    if (len >= 12 && std::memcmp(bytes, "GDR", 3) == 0) {
        if (tryParseGdrBinary(bytes, len, out)) { sortEvents(); return true; }
    }
    if (len >= 4 && std::memcmp(bytes, "FW1", 3) == 0 && (bytes[3] == '\n' || bytes[3] == '\r')) {
        if (tryParseTristiFwm(content, out)) { sortEvents(); return true; }
    }
    if (ext == ".pf" && tryParsePathfinderBinary(bytes, len, out)) {
        sortEvents();
        return true;
    }

    // 2) Trim leading UTF-8 BOM / whitespace for JSON vs MessagePack vs text
    size_t startPos = 0;
    if (len >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB && bytes[2] == 0xBF) {
        startPos = 3;
    }
    while (startPos < len && std::isspace(static_cast<unsigned char>(content[startPos]))) {
        startPos++;
    }
    if (startPos >= len) return false;

    uint8_t firstByte = bytes[startPos];
    if (firstByte == '{') {
        auto parsed = matjson::parse(std::string_view(content).substr(startPos));
        if (parsed.isOk() && tryExtractFromJsonValue(parsed.unwrap(), out)) {
            sortEvents();
            return true;
        }
        return false;
    }

    // 3) MessagePack GDR1 (.gdr)
    if ((firstByte >= 0x80 && firstByte <= 0x8f) || firstByte == 0xde || firstByte == 0xdf) {
        MsgPackReader reader{bytes, len, 0, 0};
        matjson::Value decoded;
        if (reader.parseValue(decoded) && tryExtractFromJsonValue(decoded, out)) {
            sortEvents();
            return true;
        }
    }

    // 4) Plain-text macro formats (.ybot / .txt / .re / .macro)
    if (ext == ".ybot" || ext == ".txt" || ext == ".re" || ext == ".macro") {
        if (tryParsePlainTextMacro(content, isMacroFolderPath(filePath), out)) {
            sortEvents();
            return true;
        }
    }

    return false;
}

static bool isExcludedNonMacroFile(std::filesystem::path const& p) {
    std::string fname = toLowerAscii(p.filename().string());
    if (fname == "mod.json" || fname == "config.json" || fname == "settings.json" ||
        fname == "en-gb.json" || fname == "achievements.json" || fname == "manifest.json" ||
        fname == "package.json" || fname == "geode.json") {
        return true;
    }
    if (fname.size() > 9 && fname.compare(fname.size() - 9, 9, ".fwc.json") == 0) {
        return true;
    }
    return false;
}

static bool isExcludedScanDir(std::string const& dname) {
    return dname == "resources" || dname == "logs" || dname == "crashlogs" ||
           dname == "temp" || dname == "index" || dname == "unzipped" ||
           dname == "playbacks" || dname == "thumbnails" || dname == "cache" ||
           dname == ".git" ||
           dname == "alphalaneous.level-storage-api" ||
           dname == "elohmrow.death_tracker" ||
           dname == "hjfod.gdshare" ||
           dname == "cvolton.betterinfo" ||
           dname == "fbmod.fb-counter" ||
           dname == "firee.goldenbest" ||
           dname == "dankmeme.globed2" ||
           dname == "cdc.level_thumbnails";
}

static bool isMacroCandidateExtension(std::filesystem::path const& p) {
    std::string ext = toLowerAscii(p.extension().string());
    return ext == ".cml" || ext == ".gdr" || ext == ".gdr2" || ext == ".json" ||
           ext == ".mhr" || ext == ".slc" || ext == ".pf" || ext == ".fwm" ||
           ext == ".xd" || ext == ".echo" || ext == ".ybot" || ext == ".macro" ||
           ext == ".re" || ext == ".txt";
}

static std::string resolveOriginalDisplayName(
    std::filesystem::path const& filePath,
    ParsedExternalMacro const& parsed
) {
    std::string rawStem = stripReplaySubExtensions(filePath.stem().string());
    if (!parsed.macroName.empty() && !isGenericGeneratedStem(parsed.macroName)) {
        return sanitizeFilename(parsed.macroName);
    }
    if (isGenericGeneratedStem(rawStem) && !parsed.levelName.empty()) {
        std::string lvl = sanitizeFilename(parsed.levelName);
        if (!lvl.empty()) return lvl;
    }
    std::string clean = sanitizeFilename(rawStem);
    if (!clean.empty()) return clean;
    if (!parsed.levelName.empty()) return sanitizeFilename(parsed.levelName);
    return "macro";
}

} // namespace

std::vector<DetectedMacroEntry> detectAllGameMacros() {
    auto replaysDir = getReplaysDir();
    std::error_code ec;
    std::string replaysCanon = std::filesystem::weakly_canonical(replaysDir, ec).string();

    // Index existing Axis replays by hash so we can show Already-Imported status cleanly
    std::unordered_set<uint64_t> existingHashes;
    for (auto const& ent : std::filesystem::directory_iterator(replaysDir, ec)) {
        if (ec) break;
        if (!ent.is_regular_file(ec)) continue;
        ParsedExternalMacro ex;
        if (tryParseAnyBotMacroFile(ent.path(), ex)) {
            existingHashes.insert(hashMacroEvents(ex.events));
        }
    }

    // Gather all Geometry Dash + Geode roots (Win64 + Android) and deduplicate
    std::vector<std::filesystem::path> rawRoots = {
        std::filesystem::path(geode::dirs::getGameDir().native()),
        std::filesystem::path(geode::dirs::getGeodeDir().native()),
        std::filesystem::path(geode::dirs::getSaveDir().native()),
        std::filesystem::path(geode::dirs::getModsSaveDir().native())
    };
    std::vector<std::filesystem::path> scanRoots;
    std::unordered_set<std::string> seenRoots;
    for (auto const& r : rawRoots) {
        if (r.empty()) continue;
        std::error_code rec;
        if (!std::filesystem::exists(r, rec) || !std::filesystem::is_directory(r, rec)) continue;
        std::string canon = std::filesystem::weakly_canonical(r, rec).string();
        if (canon.empty()) canon = r.string();
        bool covered = false;
        for (auto const& existing : seenRoots) {
            if (canon == existing ||
                (canon.size() > existing.size() &&
                 canon.compare(0, existing.size(), existing) == 0 &&
                 (canon[existing.size()] == '/' || canon[existing.size()] == '\\'))) {
                covered = true;
                break;
            }
        }
        if (!covered && seenRoots.insert(canon).second) {
            scanRoots.push_back(r);
        }
    }

    std::vector<DetectedMacroEntry> found;
    std::unordered_set<std::string> seenFileCanons;

    for (auto const& root : scanRoots) {
        std::error_code itEc;
        std::filesystem::recursive_directory_iterator it(
            root,
            std::filesystem::directory_options::skip_permission_denied,
            itEc
        );
        std::filesystem::recursive_directory_iterator end;

        while (!itEc && it != end) {
            auto const& entry = *it;
            std::error_code stEc;
            if (entry.is_directory(stEc)) {
                std::string dname = toLowerAscii(entry.path().filename().string());
                std::string dcanon = std::filesystem::weakly_canonical(entry.path(), stEc).string();
                if (isExcludedScanDir(dname) ||
                    (!replaysCanon.empty() && dcanon == replaysCanon)) {
                    it.disable_recursion_pending();
                }
            } else if (entry.is_regular_file(stEc)) {
                auto const& p = entry.path();
                if (!isExcludedNonMacroFile(p) && isMacroCandidateExtension(p)) {
                    std::string fcanon = std::filesystem::weakly_canonical(p, stEc).string();
                    if (fcanon.empty()) fcanon = p.string();
                    if (seenFileCanons.insert(fcanon).second) {
                        ParsedExternalMacro parsed;
                        if (tryParseAnyBotMacroFile(p, parsed)) {
                            uint64_t h = hashMacroEvents(parsed.events);
                            std::string pathLow = toLowerAscii(p.string());
                            std::string stemRaw = p.stem().string();
                            bool isAuto = (pathLow.find("autosave") != std::string::npos ||
                                           isGenericGeneratedStem(stemRaw));

                            DetectedMacroEntry d;
                            d.displayName = resolveOriginalDisplayName(p, parsed);
                            d.fileName = p.filename().string();
                            d.botTag = parsed.botTag;
                            d.levelName = parsed.levelName;
                            d.filePath = p.string();
                            d.inputCount = static_cast<int>(parsed.events.size());
                            d.alreadyImported = (existingHashes.count(h) != 0);
                            d.isAutosave = isAuto;
                            found.push_back(std::move(d));
                        }
                    }
                }
            }
            it.increment(itEc);
        }
    }

    // Sort user-named macros first, then alphabetically by original name
    std::sort(found.begin(), found.end(), [](DetectedMacroEntry const& a, DetectedMacroEntry const& b) {
        if (a.isAutosave != b.isAutosave) return !a.isAutosave;
        std::string al = toLowerAscii(a.displayName);
        std::string bl = toLowerAscii(b.displayName);
        if (al != bl) return al < bl;
        return a.inputCount > b.inputCount;
    });

    return found;
}

bool importDetectedMacro(
    const DetectedMacroEntry& entry,
    const std::string& customName,
    bool loadNow,
    bool notify
) {
    ParsedExternalMacro parsed;
    std::filesystem::path srcPath(entry.filePath);
    if (!tryParseAnyBotMacroFile(srcPath, parsed) || parsed.events.empty()) {
        if (notify) {
            showQuickToast(fmt::format("Failed to parse '{}'", entry.fileName), ToastIcon::Error, 1.0f);
        }
        return false;
    }

    std::string chosen = customName.empty() ? entry.displayName : customName;
    if (chosen.empty()) chosen = stripReplaySubExtensions(srcPath.stem().string());
    std::string cleanBase = sanitizeFilename(chosen);
    if (cleanBase.empty()) cleanBase = "imported_macro";

    auto replaysDir = getReplaysDir();
    std::error_code ec;
    std::unordered_set<std::string> existingNames;
    for (auto const& ent : std::filesystem::directory_iterator(replaysDir, ec)) {
        if (ec) break;
        if (ent.is_regular_file(ec)) {
            existingNames.insert(toLowerAscii(ent.path().stem().string()));
        }
    }

    std::string finalName = cleanBase;
    int suffix = 2;
    while (existingNames.count(toLowerAscii(finalName))) {
        finalName = fmt::format("{} ({})", cleanBase, suffix++);
    }

    matjson::Value out = matjson::Value::object();
    out["format"] = "axis-replay-v2";
    out["fps"] = 240;
    out["importedFrom"] = parsed.botTag;
    if (!parsed.levelName.empty()) out["levelName"] = parsed.levelName;

    std::vector<matjson::Value> arr;
    arr.reserve(parsed.events.size());
    for (auto const& ev : parsed.events) {
        matjson::Value item = matjson::Value::object();
        item["frame"] = ev.frame;
        item["button"] = ev.button;
        item["p2"] = ev.player2;
        item["down"] = ev.down;
        if (ev.stepOffset > 0.0001) item["stepOffset"] = ev.stepOffset;
        arr.push_back(std::move(item));
    }
    out["inputs"] = std::move(arr);

    if (!writeTextAtomic(replaysDir / (finalName + ".json"), out.dump(2))) {
        if (notify) {
            showQuickToast(fmt::format("Could not save '{}'", finalName), ToastIcon::Error, 1.0f);
        }
        return false;
    }

    log::info("[ReplayImport] Imported '{}' ({}, {} inputs) from {}",
              finalName, parsed.botTag, parsed.events.size(), entry.filePath);

    if (loadNow) {
        Config::get().setString("replay.filename", finalName);
        Config::get().markDirty();
        loadReplay(finalName, false);
    }

    if (notify) {
        showQuickToast(
            fmt::format("Imported '{}' ({} inputs)", finalName, parsed.events.size()),
            ToastIcon::Success,
            1.0f
        );
    }
    return true;
}

int scanAllGameMacros(bool notify) {
    auto found = detectAllGameMacros();
    int importedCount = 0;
    int alreadyPresent = 0;
    for (auto const& d : found) {
        if (d.alreadyImported) {
            alreadyPresent++;
            continue;
        }
        if (importDetectedMacro(d, "", importedCount == 0 && s_runtime.replayEvents.empty(), false)) {
            importedCount++;
        }
    }
    if (notify) {
        if (importedCount > 0) {
            showQuickToast(fmt::format("Imported {} macro(s)", importedCount), ToastIcon::Success, 1.0f);
        } else if (alreadyPresent > 0) {
            showQuickToast(fmt::format("All {} macro(s) already in library", alreadyPresent), ToastIcon::Info, 1.0f);
        } else {
            showQuickToast("No external bot macros found", ToastIcon::Warning, 1.0f);
        }
    }
    return importedCount;
}

bool isExternalCbfModActive() {
    if (auto* cbfMod = Loader::get()->getLoadedMod("syzzi.click_between_frames")) {
        bool softOff = cbfMod->hasSetting("soft-toggle") && cbfMod->getSettingValue<bool>("soft-toggle");
        return !softOff;
    }
    return Config::get().getBool("level.cbf", false);
}

bool isVanillaCbsActive() {
    auto* gm = GameManager::sharedState();
    return gm && gm->getGameVariable("0177");
}

bool isCbfActive() {
    return isExternalCbfModActive() || isVanillaCbsActive();
}

// ============================================================================
// Show Hitboxes Renderer (QOLMod-inspired deterministic section & OBB drawing)
// ============================================================================
enum class HitboxCategory {
    Solid,
    Hazard,
    Passable,
    Special
};

static GameObject* s_lastDeathObject = nullptr;

static bool isHitboxSpecialObject(GameObject* obj) {
    if (!obj) return false;
    if (obj->m_objectType == GameObjectType::Modifier) {
        return isSpeedPortalId(obj->m_objectID);
    }
    switch (obj->m_objectType) {
        case GameObjectType::UserCoin:
        case GameObjectType::SecretCoin:
        case GameObjectType::Collectible:
        case GameObjectType::CubePortal:
        case GameObjectType::ShipPortal:
        case GameObjectType::BallPortal:
        case GameObjectType::UfoPortal:
        case GameObjectType::WavePortal:
        case GameObjectType::RobotPortal:
        case GameObjectType::SpiderPortal:
        case GameObjectType::SwingPortal:
        case GameObjectType::RegularSizePortal:
        case GameObjectType::MiniSizePortal:
        case GameObjectType::NormalGravityPortal:
        case GameObjectType::InverseGravityPortal:
        case GameObjectType::GravityTogglePortal:
        case GameObjectType::NormalMirrorPortal:
        case GameObjectType::InverseMirrorPortal:
        case GameObjectType::DualPortal:
        case GameObjectType::SoloPortal:
        case GameObjectType::TeleportPortal:
        case GameObjectType::YellowJumpPad:
        case GameObjectType::PinkJumpPad:
        case GameObjectType::RedJumpPad:
        case GameObjectType::GravityPad:
        case GameObjectType::SpiderPad:
        case GameObjectType::YellowJumpRing:
        case GameObjectType::PinkJumpRing:
        case GameObjectType::RedJumpRing:
        case GameObjectType::GreenRing:
        case GameObjectType::DropRing:
        case GameObjectType::GravityRing:
        case GameObjectType::CustomRing:
        case GameObjectType::DashRing:
        case GameObjectType::GravityDashRing:
        case GameObjectType::SpiderOrb:
        case GameObjectType::TeleportOrb:
            return true;
        default:
            return false;
    }
}

static bool classifyObjectHitbox(GameObject* obj, HitboxCategory& outCat) {
    if (!obj) return false;
    if (obj->m_isDecoration || obj->m_isDecoration2) return false;
    if (obj->m_objectType == GameObjectType::EnterEffectObject) return false;
    if (obj->m_isGroupDisabled || obj->m_isGroupDisabledTemp) return false;

    if (obj->m_objectType == GameObjectType::Hazard ||
        obj->m_objectType == GameObjectType::AnimatedHazard) {
        outCat = HitboxCategory::Hazard;
        return true;
    }
    if (obj->m_objectType == GameObjectType::Breakable || obj->m_isPassable) {
        outCat = HitboxCategory::Passable;
        return true;
    }
    if (obj->m_objectType == GameObjectType::Solid ||
        obj->m_objectType == GameObjectType::Slope) {
        outCat = HitboxCategory::Solid;
        return true;
    }
    if (isHitboxSpecialObject(obj)) {
        outCat = HitboxCategory::Special;
        return true;
    }
    return false;
}

static cocos2d::CCRect getSafeObjectRect(GameObject* obj) {
    if (!obj) return cocos2d::CCRectZero;
    if (obj->m_isObjectRectDirty) {
        bool saveDirty = obj->m_isObjectRectDirty;
        bool saveCalc = obj->m_boxOffsetCalculated;
        auto rect = obj->getObjectRect();
        obj->m_isObjectRectDirty = saveDirty;
        obj->m_boxOffsetCalculated = saveCalc;
        return rect;
    }
    return obj->m_objectRect;
}

static void drawHitboxRectRaw(
    cocos2d::CCDrawNode* node,
    cocos2d::CCRect const& rect,
    cocos2d::ccColor4F const& fillColor,
    float borderWidth,
    cocos2d::ccColor4F const& borderColor
) {
    if (!node) return;
    std::array<cocos2d::CCPoint, 4> verts = {
        cocos2d::CCPoint{rect.getMinX(), rect.getMinY()},
        cocos2d::CCPoint{rect.getMaxX(), rect.getMinY()},
        cocos2d::CCPoint{rect.getMaxX(), rect.getMaxY()},
        cocos2d::CCPoint{rect.getMinX(), rect.getMaxY()}
    };
    struct SkipGuard {
        bool prev;
        SkipGuard() : prev(s_skipDrawHook) { s_skipDrawHook = true; }
        ~SkipGuard() { s_skipDrawHook = prev; }
    } guard;
    node->drawPolygon(verts.data(), 4, fillColor, borderWidth, borderColor, cocos2d::BorderAlignment::Inside);
}

static void drawHitboxQuadRaw(
    cocos2d::CCDrawNode* node,
    std::array<cocos2d::CCPoint, 4> const& corners,
    cocos2d::ccColor4F const& fillColor,
    float borderWidth,
    cocos2d::ccColor4F const& borderColor
) {
    if (!node) return;
    struct SkipGuard {
        bool prev;
        SkipGuard() : prev(s_skipDrawHook) { s_skipDrawHook = true; }
        ~SkipGuard() { s_skipDrawHook = prev; }
    } guard;
    node->drawPolygon(
        const_cast<cocos2d::CCPoint*>(corners.data()),
        4,
        fillColor,
        borderWidth,
        borderColor,
        cocos2d::BorderAlignment::Inside
    );
}

static void drawObjectHitboxShape(
    cocos2d::CCDrawNode* node,
    GameObject* obj,
    cocos2d::ccColor4F const& fillColor,
    float stroke,
    cocos2d::ccColor4F const& borderColor,
    cocos2d::ccColor4F const& hazardBorderCol,
    bool axisAlignedOnly
) {
    if (!node || !obj) return;

    struct SkipGuard {
        bool prev;
        SkipGuard() : prev(s_skipDrawHook) { s_skipDrawHook = true; }
        ~SkipGuard() { s_skipDrawHook = prev; }
    } guard;

    if (obj->m_objectRadius > 0.0f) {
        float scale = std::max(std::abs(obj->m_scaleX), std::abs(obj->m_scaleY));
        float r = obj->m_objectRadius * scale;
        if (r > 0.01f) {
            node->drawCircle(
                cocos2d::CCPoint{static_cast<float>(obj->m_positionX), static_cast<float>(obj->m_positionY)},
                r,
                fillColor,
                stroke,
                borderColor,
                64
            );
        }
        return;
    }

    auto rect = getSafeObjectRect(obj);
    if (rect.size.width <= 0.0f && rect.size.height <= 0.0f) return;

    if (obj->m_objectType == GameObjectType::Slope) {
        cocos2d::CCPoint verts[3] = {
            {rect.getMaxX(), rect.getMinY()},
            {rect.getMinX(), rect.getMaxY()},
            {rect.getMinX(), rect.getMinY()}
        };
        cocos2d::CCPoint hyp0 = verts[0];
        cocos2d::CCPoint hyp1 = verts[1];

        switch (obj->m_slopeDirection) {
            case 0:
            case 7:
                verts[1] = cocos2d::CCPoint{rect.getMaxX(), rect.getMaxY()};
                hyp0 = verts[1];
                hyp1 = verts[2];
                break;
            case 3:
            case 6:
                verts[0] = cocos2d::CCPoint{rect.getMaxX(), rect.getMaxY()};
                hyp0 = verts[2];
                hyp1 = verts[0];
                break;
            case 1:
            case 5:
                verts[2] = cocos2d::CCPoint{rect.getMinX(), rect.getMaxY()};
                verts[1] = cocos2d::CCPoint{rect.getMaxX(), rect.getMaxY()};
                verts[0] = cocos2d::CCPoint{rect.getMaxX(), rect.getMinY()};
                hyp0 = verts[0];
                hyp1 = verts[2];
                break;
            default:
                break;
        }

        node->drawPolygon(verts, 3, fillColor, stroke, borderColor, cocos2d::BorderAlignment::Inside);
        if (obj->m_slopeIsHazard) {
            node->drawSegment(hyp0, hyp1, std::max(0.20f, stroke * 0.85f), hazardBorderCol);
        }
        return;
    }

    if (!axisAlignedOnly && obj->m_orientedBox &&
        reinterpret_cast<std::uintptr_t>(obj->m_orientedBox) >= 0x10000) {
        drawHitboxQuadRaw(node, obj->m_orientedBox->m_corners, fillColor, stroke, borderColor);
        return;
    }

    drawHitboxRectRaw(node, rect, fillColor, stroke, borderColor);
}

static bool isRectNearViewport(GJBaseGameLayer* bgl, cocos2d::CCRect const& rect) {
    if (!bgl) return true;
    if (bgl->m_isEditor && bgl->m_playbackMode != PlaybackMode::Playing) {
        return true;
    }
    auto winSize = cocos2d::CCDirector::sharedDirector()->getWinSize();
    float zoom = std::max(0.05f, bgl->m_gameState.m_cameraZoom);
    float span = std::max(winSize.width, winSize.height) / zoom;
    float pad = span * 0.45f;
    auto const& cam = bgl->m_gameState.m_cameraPosition;
    if (rect.getMinX() > cam.x + span + pad) return false;
    if (rect.getMaxX() < cam.x - pad) return false;
    if (rect.getMinY() > cam.y + span + pad) return false;
    if (rect.getMaxY() < cam.y - pad) return false;
    return true;
}

static void renderAxisHitboxesAndTrail(
    GJBaseGameLayer* bgl,
    cocos2d::CCDrawNode*& hitboxNode,
    bool showHitboxes,
    bool drawTrail,
    bool deathHitboxesActive,
    axis::core::FastConfig const& fast,
    bool includePlayer
) {
    if (!bgl) return;
    bool hasTrail = drawTrail && (!s_playerTrail1.empty() || !s_playerTrail2.empty());
    if (!showHitboxes && !hasTrail) {
        if (hitboxNode) {
            hitboxNode->clear();
            hitboxNode->setVisible(false);
        }
        return;
    }

    if (hitboxNode && !hitboxNode->getParent()) {
        hitboxNode = nullptr;
    }
    if (!hitboxNode && bgl->m_debugDrawNode && bgl->m_debugDrawNode->getParent()) {
        if (auto* node = cocos2d::CCDrawNode::create()) {
            node->setBlendFunc({GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA});
            node->m_bUseArea = false;
            node->setID("axis-hitbox-node");
            bgl->m_debugDrawNode->getParent()->addChild(node, bgl->m_debugDrawNode->getZOrder() + 1);
            hitboxNode = node;
        }
    }
    if (!hitboxNode) return;

    hitboxNode->clear();
    hitboxNode->setVisible(true);
    hitboxNode->m_bUseArea = false;

    float opMult = std::clamp(fast.showHitboxesOpacity, 0.0f, 100.0f) / 100.0f;
    float stroke = std::max(0.15f, fast.showHitboxesStroke * 0.25f);
    float fillA = fast.showHitboxesFill ? std::clamp(0.22f * opMult, 0.0f, 1.0f) : 0.0f;

    cocos2d::ccColor4F hazardCol = {
        fast.showHitboxesHazardsColor[0],
        fast.showHitboxesHazardsColor[1],
        fast.showHitboxesHazardsColor[2],
        std::clamp(fast.showHitboxesHazardsColor[3] * opMult, 0.0f, 1.0f)
    };

    // 1. Hitbox Trail (drawn underneath live objects & player hitboxes, viewport-culled)
    if (hasTrail) {
        float trailOp = std::clamp(fast.showHitboxesTrailOpacity, 0.0f, 100.0f) / 100.0f;
        bool hiHalf = fast.showHitboxesTrailHighlightHalf;
        auto drawDeque = [&](std::deque<HitboxTrailSample> const& q) {
            for (auto const& s : q) {
                if (!isRectNearViewport(bgl, s.outer)) continue;
                cocos2d::ccColor4F outerCol = (hiHalf && s.halfTick)
                    ? cocos2d::ccColor4F{1.0f, 0.85f, 0.0f, trailOp}
                    : cocos2d::ccColor4F{1.0f, 0.15f, 0.15f, trailOp};
                cocos2d::ccColor4F innerCol = {0.15f, 1.0f, 0.25f, trailOp};
                drawHitboxRectRaw(hitboxNode, s.outer, {outerCol.r, outerCol.g, outerCol.b, fillA * trailOp}, stroke, outerCol);
                drawHitboxRectRaw(hitboxNode, s.inner, {innerCol.r, innerCol.g, innerCol.b, fillA * trailOp}, stroke, innerCol);
            }
        };
        drawDeque(s_playerTrail1);
        drawDeque(s_playerTrail2);
    }

    if (!showHitboxes) return;

    // 2. Level objects across active sections (deduplicated so shared multi-section objects don't overdraw)
    static std::unordered_set<GameObject*> s_seenObjects;
    s_seenObjects.clear();

    if (!bgl->m_sections.empty()) {
        int totalSections = static_cast<int>(bgl->m_sections.size());
        int minSecX = std::max(0, bgl->m_leftSectionIndex);
        int maxSecX = std::min(totalSections - 1, bgl->m_rightSectionIndex);

        for (int i = minSecX; i <= maxSecX; ++i) {
            auto* colSections = bgl->m_sections[i];
            auto* colSizes = (i < static_cast<int>(bgl->m_sectionSizes.size())) ? bgl->m_sectionSizes[i] : nullptr;
            if (!colSections || !colSizes) continue;

            int yCount = static_cast<int>(std::min(colSections->size(), colSizes->size()));
            int minSecY = std::max(0, bgl->m_bottomSectionIndex);
            int maxSecY = std::min(yCount - 1, bgl->m_topSectionIndex);

            for (int j = minSecY; j <= maxSecY; ++j) {
                auto* section = (*colSections)[j];
                if (!section) continue;
                int objCount = std::min((*colSizes)[j], static_cast<int>(section->size()));

                for (int k = 0; k < objCount; ++k) {
                    auto* obj = (*section)[k];
                    if (!obj || obj == bgl->m_player1CollisionBlock ||
                        obj == bgl->m_player2CollisionBlock || obj == bgl->m_anticheatSpike) {
                        continue;
                    }
                    if (!s_seenObjects.insert(obj).second) continue;

                    if (fast.showHitboxesHideUsed && obj->m_isActivated) continue;
                    if (fast.showHitboxesSelectedOnly && bgl->m_isEditor && !obj->m_isSelected) continue;

                    HitboxCategory cat{};
                    if (!classifyObjectHitbox(obj, cat)) continue;

                    bool vis = false;
                    std::array<float, 4> colArr{};
                    switch (cat) {
                        case HitboxCategory::Solid:
                            vis = fast.showHitboxesSolids;
                            colArr = fast.showHitboxesSolidsColor;
                            break;
                        case HitboxCategory::Hazard:
                            vis = fast.showHitboxesHazards;
                            colArr = fast.showHitboxesHazardsColor;
                            break;
                        case HitboxCategory::Passable:
                            vis = fast.showHitboxesPassable;
                            colArr = fast.showHitboxesPassableColor;
                            break;
                        case HitboxCategory::Special:
                            vis = fast.showHitboxesSpecials;
                            colArr = fast.showHitboxesSpecialsColor;
                            break;
                    }
                    if (!vis) continue;

                    cocos2d::ccColor4F borderCol = {
                        colArr[0], colArr[1], colArr[2],
                        std::clamp(colArr[3] * opMult, 0.0f, 1.0f)
                    };
                    cocos2d::ccColor4F fillCol = {borderCol.r, borderCol.g, borderCol.b, fillA};
                    drawObjectHitboxShape(
                        hitboxNode, obj, fillCol, stroke, borderCol, hazardCol, fast.showHitboxesAxisAligned
                    );
                }
            }
        }
    }

    // 3. Death Object Highlight
    if (deathHitboxesActive && s_lastDeathObject &&
        Config::get().getBool("level.show_hitboxes_on_death.death_obj", true)) {
        cocos2d::ccColor4F deathBorder = {1.0f, 0.85f, 0.0f, opMult};
        cocos2d::ccColor4F deathFill = {1.0f, 0.85f, 0.0f, 0.32f * opMult};
        drawObjectHitboxShape(
            hitboxNode, s_lastDeathObject, deathFill, stroke * 1.4f, deathBorder, deathBorder, fast.showHitboxesAxisAligned
        );
    }

    // 4. Player Hitboxes (drawn last so player boxes remain crisp on top)
    if (includePlayer) {
        auto drawPlayerBoxes = [&](PlayerObject* p) {
            if (!p) return;
            if (fast.showHitboxesPlayerRot && !fast.showHitboxesAxisAligned && p->m_orientedBox &&
                reinterpret_cast<std::uintptr_t>(p->m_orientedBox) >= 0x10000) {
                cocos2d::ccColor4F rotBorder = {0.68f, 0.0f, 0.0f, opMult};
                drawHitboxQuadRaw(
                    hitboxNode,
                    p->m_orientedBox->m_corners,
                    {rotBorder.r, rotBorder.g, rotBorder.b, fillA},
                    stroke,
                    rotBorder
                );
            }
            if (fast.showHitboxesPlayer) {
                cocos2d::ccColor4F pBorder = {1.0f, 0.0f, 0.0f, opMult};
                drawHitboxRectRaw(
                    hitboxNode,
                    p->getObjectRect(),
                    {pBorder.r, pBorder.g, pBorder.b, fillA},
                    stroke,
                    pBorder
                );
            }
            if (fast.showHitboxesPlayerCol) {
                float innerS = (p->m_vehicleSize >= 1.0f) ? 0.25f : 0.4f;
                cocos2d::ccColor4F innerBorder = {0.0f, 1.0f, 0.2f, opMult};
                drawHitboxRectRaw(
                    hitboxNode,
                    p->getObjectRect(innerS, innerS),
                    {innerBorder.r, innerBorder.g, innerBorder.b, fillA},
                    stroke,
                    innerBorder
                );
            }
        };
        drawPlayerBoxes(bgl->m_player1);
        if (bgl->m_gameState.m_isDualMode) {
            drawPlayerBoxes(bgl->m_player2);
        }
    }
}

// ============================================================================
// Show Trajectory (QOLMod-inspired, bug-fixed & CBF-compatible)
// ============================================================================
static bool s_trajectorySimulating = false;
static bool s_trajectoryDead = false;
static PlayerObject* s_simPlayerPtr1 = nullptr;
static PlayerObject* s_simPlayerPtr2 = nullptr;
static std::unordered_set<GameObject*> s_simTouchedObjects;

static bool isTrajectorySimPlayer(PlayerObject* p) {
    return p && (p == s_simPlayerPtr1 || p == s_simPlayerPtr2);
}

bool isTrajectorySimulating() {
    return s_trajectorySimulating;
}

static void applyTrajectorySpecialCollision(GJBaseGameLayer* bgl, PlayerObject* player, GameObject* obj) {
    if (!bgl || !player || !obj ||
        reinterpret_cast<std::uintptr_t>(player) < 0x10000 ||
        reinterpret_cast<std::uintptr_t>(obj) < 0x10000 ||
        obj->m_isGroupDisabled || obj->m_isGroupDisabledTemp) {
        return;
    }

    if (!player->getObjectRect().intersectsRect(obj->getObjectRect())) {
        return;
    }

    if (obj->m_objectID == 1829) { // S-block
        player->stopDashing();
        return;
    }

    // Speed portals (not all are distinct GameObjectType enums)
    switch (obj->m_objectID) {
        case 200:  player->m_playerSpeed = 0.7f; return;
        case 201:  player->m_playerSpeed = 0.9f; return;
        case 202:  player->m_playerSpeed = 1.1f; return;
        case 203:  player->m_playerSpeed = 1.3f; return;
        case 1334: player->m_playerSpeed = 1.6f; return;
        default: break;
    }

    // Trigger portals and pads once per overlap so trajectory does not double-activate
    if (!s_simTouchedObjects.insert(obj).second) {
        return;
    }

    switch (obj->m_objectType) {
        case GameObjectType::CubePortal:
            player->toggleFlyMode(false, false);
            player->toggleRollMode(false, false);
            player->toggleBirdMode(false, false);
            player->toggleDartMode(false, false);
            player->toggleRobotMode(false, false);
            player->toggleSpiderMode(false, false);
            player->toggleSwingMode(false, false);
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
        default:
            break;
    }
}

void filterTrajectoryCollisionObjects(void* bglPtr, void* playerPtr, void* srcVecPtr, int objectCount, void* outVecPtr) {
    auto* bgl = static_cast<GJBaseGameLayer*>(bglPtr);
    auto* player = static_cast<PlayerObject*>(playerPtr);
    auto* src = static_cast<std::vector<GameObject*>*>(srcVecPtr);
    auto* out = static_cast<std::vector<GameObject*>*>(outVecPtr);
    if (!bgl || !player || !src || !out) return;

    int count = std::clamp(objectCount, 0, static_cast<int>(src->size()));
    out->reserve(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) {
        auto* obj = (*src)[i];
        if (!obj || reinterpret_cast<std::uintptr_t>(obj) < 0x10000) continue;
        if (obj->m_objectType == GameObjectType::Solid ||
            obj->m_objectType == GameObjectType::Hazard ||
            obj->m_objectType == GameObjectType::AnimatedHazard ||
            obj->m_objectType == GameObjectType::Slope) {
            out->push_back(obj);
        } else {
            applyTrajectorySpecialCollision(bgl, player, obj);
        }
    }
}

static void hideSimPlayerEffects(PlayerObject* p) {
    if (!p) return;
    p->setVisible(false);
    if (p->m_regularTrail) p->m_regularTrail->setVisible(false);
    if (p->m_waveTrail) p->m_waveTrail->setVisible(false);
    if (p->m_dashFireSprite) p->m_dashFireSprite->setVisible(false);
    auto hideParticle = [](cocos2d::CCParticleSystemQuad* ps) {
        if (ps) {
            ps->setVisible(false);
            ps->stopSystem();
        }
    };
    hideParticle(p->m_playerGroundParticles);
    hideParticle(p->m_trailingParticles);
    hideParticle(p->m_shipClickParticles);
    hideParticle(p->m_vehicleGroundParticles);
    hideParticle(p->m_ufoClickParticles);
    hideParticle(p->m_robotBurstParticles);
    hideParticle(p->m_dashParticles);
    hideParticle(p->m_swingBurstParticles1);
    hideParticle(p->m_swingBurstParticles2);
}

static void copyTrajectoryPlayerState(PlayerObject* dst, PlayerObject* src) {
    if (!dst || !src) return;
    dst->copyAttributes(src);

    dst->setPosition(src->getPosition());
    dst->setRotation(src->getRotation());
    dst->setRotationX(src->getRotationX());
    dst->setRotationY(src->getRotationY());
    dst->setScaleX(src->getScaleX());
    dst->setScaleY(src->getScaleY());

    dst->m_position = src->m_position;
    dst->m_yVelocity = src->m_yVelocity;
    dst->m_yVelocityBeforeSlope = src->m_yVelocityBeforeSlope;
    dst->m_yStart = src->m_yStart;
    dst->m_gravity = src->m_gravity;
    dst->m_gravityMod = src->m_gravityMod;
    dst->m_playerSpeed = src->m_playerSpeed;
    dst->m_speedMultiplier = src->m_speedMultiplier;
    dst->m_vehicleSize = src->m_vehicleSize;

    dst->m_isShip = src->m_isShip;
    dst->m_isBird = src->m_isBird;
    dst->m_isBall = src->m_isBall;
    dst->m_isDart = src->m_isDart;
    dst->m_isRobot = src->m_isRobot;
    dst->m_isSpider = src->m_isSpider;
    dst->m_isSwing = src->m_isSwing;
    dst->m_isUpsideDown = src->m_isUpsideDown;

    dst->m_isOnGround = src->m_isOnGround;
    dst->m_isOnGround2 = src->m_isOnGround2;
    dst->m_isOnGround3 = src->m_isOnGround3;
    dst->m_isOnGround4 = src->m_isOnGround4;

    dst->m_isOnSlope = src->m_isOnSlope;
    dst->m_wasOnSlope = src->m_wasOnSlope;
    dst->m_currentSlope = src->m_currentSlope;
    dst->m_currentSlope2 = src->m_currentSlope2;
    dst->m_currentPotentialSlope = src->m_currentPotentialSlope;
    dst->m_slopeAngle = src->m_slopeAngle;
    dst->m_slopeAngleRadians = src->m_slopeAngleRadians;
    dst->m_slopeVelocity = src->m_slopeVelocity;
    dst->m_currentSlopeYVelocity = src->m_currentSlopeYVelocity;

    dst->m_isDashing = src->m_isDashing;
    dst->m_dashX = src->m_dashX;
    dst->m_dashY = src->m_dashY;
    dst->m_dashAngle = src->m_dashAngle;
    dst->m_dashStartTime = src->m_dashStartTime;
    dst->m_dashRing = src->m_dashRing;

    dst->m_isGoingLeft = src->m_isGoingLeft;
    dst->m_isSideways = src->m_isSideways;
    dst->m_isPlatformer = src->m_isPlatformer;
    dst->m_platformerXVelocity = src->m_platformerXVelocity;
    dst->m_holdingLeft = src->m_holdingLeft;
    dst->m_holdingRight = src->m_holdingRight;
    dst->m_holdingButtons = src->m_holdingButtons;
    dst->m_jumpBuffered = src->m_jumpBuffered;
    dst->m_wasJumpBuffered = src->m_wasJumpBuffered;
    dst->m_wasRobotJump = src->m_wasRobotJump;
    dst->m_stateNoAutoJump = src->m_stateNoAutoJump;
    dst->m_rotationSpeed = src->m_rotationSpeed;
    dst->m_rotateSpeed = src->m_rotateSpeed;
    dst->m_isRotating = src->m_isRotating;

    dst->m_isDead = false;
    dst->m_maybeIsColliding = false;
    dst->m_isObjectRectDirty = true;
}

static void simulateTrajectoryBranch(
    GJBaseGameLayer* bgl,
    PlayerObject* realPlayer,
    PlayerObject* simPlayer,
    cocos2d::CCDrawNode* drawNode,
    bool held,
    float stepDt,
    int iterations,
    float thickness,
    cocos2d::ccColor4F const& lineCol,
    bool drawEndHitbox
) {
    if (!bgl || !realPlayer || !simPlayer || !drawNode || realPlayer->m_isDead) return;

    s_simTouchedObjects.clear();
    s_trajectoryDead = false;

    copyTrajectoryPlayerState(simPlayer, realPlayer);

    if (bgl->m_isEditor && bgl->m_playbackMode != PlaybackMode::Playing && bgl->m_levelSettings) {
        int sm = bgl->m_levelSettings->m_startMode;
        simPlayer->m_isShip = (sm == 1);
        simPlayer->m_isBall = (sm == 2);
        simPlayer->m_isBird = (sm == 3);
        simPlayer->m_isDart = (sm == 4);
        simPlayer->m_isRobot = (sm == 5);
        simPlayer->m_isSpider = (sm == 6);
        simPlayer->m_isSwing = (sm == 7);
    }

    // Preserve exact hold/dash/robot state when branch matches current live input (critical for CBF!)
    auto btnIt = realPlayer->m_holdingButtons.find(static_cast<int>(PlayerButton::Jump));
    bool currentlyHeld = (btnIt != realPlayer->m_holdingButtons.end() && btnIt->second);
    if (held && !currentlyHeld) {
        simPlayer->pushButton(PlayerButton::Jump);
    } else if (!held && currentlyHeld) {
        simPlayer->releaseButton(PlayerButton::Jump);
    }

    hideSimPlayerEffects(simPlayer);

    cocos2d::CCPoint prevPos = simPlayer->getPosition();
    for (int i = 0; i < iterations; ++i) {
        if (simPlayer->m_collisionLogTop) simPlayer->m_collisionLogTop->removeAllObjects();
        if (simPlayer->m_collisionLogBottom) simPlayer->m_collisionLogBottom->removeAllObjects();
        if (simPlayer->m_collisionLogLeft) simPlayer->m_collisionLogLeft->removeAllObjects();
        if (simPlayer->m_collisionLogRight) simPlayer->m_collisionLogRight->removeAllObjects();
        simPlayer->m_lastCollisionLeft = -1;
        simPlayer->m_lastCollisionRight = -1;
        simPlayer->m_lastCollisionBottom = -1;
        simPlayer->m_lastCollisionTop = -1;

        simPlayer->update(stepDt);
        bgl->checkCollisions(simPlayer, stepDt, false);
        simPlayer->updateRotation(stepDt);
        hideSimPlayerEffects(simPlayer);

        cocos2d::CCPoint nextPos = simPlayer->getPosition();
        {
            struct SkipGuard {
                bool prev;
                SkipGuard() : prev(s_skipDrawHook) { s_skipDrawHook = true; }
                ~SkipGuard() { s_skipDrawHook = prev; }
            } guard;
            drawNode->drawSegment(prevPos, nextPos, thickness, lineCol);
        }
        prevPos = nextPos;

        if (s_trajectoryDead || simPlayer->m_isDead) {
            if (drawEndHitbox) {
                float innerS = (simPlayer->m_vehicleSize >= 1.0f) ? 0.25f : 0.4f;
                drawHitboxRectRaw(drawNode, simPlayer->getObjectRect(), {lineCol.r, lineCol.g, lineCol.b, 0.18f}, std::max(0.35f, thickness * 0.5f), lineCol);
                drawHitboxRectRaw(drawNode, simPlayer->getObjectRect(innerS, innerS), {0.15f, 1.0f, 0.25f, 0.18f}, std::max(0.35f, thickness * 0.5f), {0.15f, 1.0f, 0.25f, 0.95f});
            }
            break;
        }
    }

    if (drawEndHitbox && !s_trajectoryDead && !simPlayer->m_isDead) {
        float innerS = (simPlayer->m_vehicleSize >= 1.0f) ? 0.25f : 0.4f;
        drawHitboxRectRaw(drawNode, simPlayer->getObjectRect(), {lineCol.r, lineCol.g, lineCol.b, 0.10f}, std::max(0.30f, thickness * 0.45f), {lineCol.r, lineCol.g, lineCol.b, 0.70f});
        drawHitboxRectRaw(drawNode, simPlayer->getObjectRect(innerS, innerS), {0.15f, 1.0f, 0.25f, 0.10f}, std::max(0.30f, thickness * 0.45f), {0.15f, 1.0f, 0.25f, 0.70f});
    }
}

static void renderTrajectoryVisuals(
    GJBaseGameLayer* bgl,
    cocos2d::CCDrawNode*& trajNode,
    PlayerObject*& simP1,
    PlayerObject*& simP2,
    bool active
) {
    if (!bgl || !active) {
        if (trajNode) {
            trajNode->clear();
            trajNode->setVisible(false);
        }
        return;
    }

    auto const& fast = Config::get().fast();
    if (!fast.showTrajectory || (!fast.showTrajectoryP1 && !fast.showTrajectoryP2)) {
        if (trajNode) {
            trajNode->clear();
            trajNode->setVisible(false);
        }
        return;
    }

    if (trajNode && !trajNode->getParent()) {
        trajNode = nullptr;
    }
    if (!trajNode && bgl->m_debugDrawNode && bgl->m_debugDrawNode->getParent()) {
        if (auto* node = cocos2d::CCDrawNode::create()) {
            node->setBlendFunc({GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA});
            node->m_bUseArea = false;
            node->setID("axis-trajectory-draw-node");
            bgl->m_debugDrawNode->getParent()->addChild(node, 1403);
            trajNode = node;
        }
    }
    if (!trajNode) return;

    auto ensureSimPlayer = [&](PlayerObject*& slot) {
        if (slot && !slot->getParent()) {
            slot = nullptr;
        }
        if (!slot && bgl->m_objectLayer) {
            slot = PlayerObject::create(1, 1, bgl, bgl->m_objectLayer, !bgl->m_isEditor);
            if (slot) {
                slot->setID("axis-trajectory-sim-player");
                hideSimPlayerEffects(slot);
                bgl->m_objectLayer->addChild(slot);
            }
        }
    };
    if (fast.showTrajectoryP1) ensureSimPlayer(simP1);
    if (fast.showTrajectoryP2 && bgl->m_gameState.m_isDualMode) ensureSimPlayer(simP2);

    trajNode->clear();
    trajNode->setVisible(true);

    double tps = fast.physicsTpsEnabled ? static_cast<double>(std::max(60, fast.physicsTps)) : 240.0;
    float timeWarp = std::min(std::max(bgl->m_gameState.m_timeWarp, 0.05f), 1.0f);
    float stepDt = static_cast<float>((60.0 / tps) * timeWarp);

    int iterations = std::clamp(fast.showTrajectoryIterations, 10, 1200);
    float thickness = std::max(0.35f, fast.showTrajectoryThickness * 0.65f);
    cocos2d::ccColor4F holdCol = {
        std::clamp(fast.showTrajectoryHoldColor[0], 0.0f, 1.0f),
        std::clamp(fast.showTrajectoryHoldColor[1], 0.0f, 1.0f),
        std::clamp(fast.showTrajectoryHoldColor[2], 0.0f, 1.0f),
        0.95f
    };
    cocos2d::ccColor4F relCol = {
        std::clamp(fast.showTrajectoryReleaseColor[0], 0.0f, 1.0f),
        std::clamp(fast.showTrajectoryReleaseColor[1], 0.0f, 1.0f),
        std::clamp(fast.showTrajectoryReleaseColor[2], 0.0f, 1.0f),
        0.85f
    };

    s_simPlayerPtr1 = simP1;
    s_simPlayerPtr2 = simP2;
    s_trajectorySimulating = true;

    auto runPair = [&](PlayerObject* realP, PlayerObject* simP) {
        if (!realP || !simP || realP->m_isDead) return;
        auto it = realP->m_holdingButtons.find(static_cast<int>(PlayerButton::Jump));
        bool currentlyHeld = (it != realP->m_holdingButtons.end() && it->second);
        // Draw inactive branch first, active branch second so current path renders crisp on top
        simulateTrajectoryBranch(
            bgl, realP, simP, trajNode, !currentlyHeld, stepDt, iterations,
            thickness * 0.85f, currentlyHeld ? relCol : holdCol, fast.showTrajectoryHitbox
        );
        simulateTrajectoryBranch(
            bgl, realP, simP, trajNode, currentlyHeld, stepDt, iterations,
            thickness * 1.15f, currentlyHeld ? holdCol : relCol, fast.showTrajectoryHitbox
        );
    };

    if (fast.showTrajectoryP1) {
        runPair(bgl->m_player1, simP1);
    }
    if (fast.showTrajectoryP2 && bgl->m_gameState.m_isDualMode && bgl->m_player2) {
        runPair(bgl->m_player2, simP2);
    }

    s_trajectorySimulating = false;
    s_trajectoryDead = false;
    s_simTouchedObjects.clear();
}

class $modify(AxisDrawNodeHook, cocos2d::CCDrawNode) {
    bool drawPolygon(
        cocos2d::CCPoint* verts,
        unsigned int count,
        cocos2d::ccColor4F const& fillColor,
        float borderWidth,
        cocos2d::ccColor4F const& borderColor,
        cocos2d::BorderAlignment alignment
    ) {
        auto fill = fillColor;
        auto border = borderColor;
        float width = std::abs(borderWidth);

        // Solid Wave Trail
        if (!s_skipDrawHook && Config::get().fast().solidWaveTrail) {
            if (auto* hs = typeinfo_cast<HardStreak*>(this)) {
                auto c = hs->getColor();
                float a = static_cast<float>(hs->getOpacity()) / 255.0f;
                fill = {c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, a};
                hs->setBlendFunc({GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA});
            }
        }

        return CCDrawNode::drawPolygon(verts, count, fill, width, border, alignment);
    }
};

// ============================================================================
// GJGameLevel: Safe Mode savePercentage guard
// ============================================================================
class $modify(AxisSafeModeLevelHook, GJGameLevel) {
    void savePercentage(int percent, bool isPracticeMode, int clicks, int attempts, bool isChkValid) {
        if (frame_counter::isBaselineStepping() || frame_counter::isShadowSimulating() || isSafeModeEnforced()) {
            return;
        }
        GJGameLevel::savePercentage(percent, isPracticeMode, clicks, attempts, isChkValid);
    }
};

// ============================================================================
// PlayerObject Hooks (Level & Cosmetic & Safe Mode & CBF Replay Splitting)
// ============================================================================
struct CbfStepInput {
    double alpha = 0.0;
    bool down = false;
    int button = 1;
    bool isPlayer1 = true;
    size_t eventIndex = 0;
};
static std::vector<CbfStepInput> s_cbfStepInputs;
static bool s_cbfMidStep = false;
static bool s_cbfP1Split = false;
static bool s_cbfP2Split = false;
static bool s_cbfP2Handled = false;
static float s_cbfRotDelta = 0.0f;
static cocos2d::CCPoint s_cbfP1Pos{};
static cocos2d::CCPoint s_cbfP2Pos{};

static bool cbfCanAct(PlayerObject* p) {
    if (!p) return false;
    return p->m_isOnGround || (p->m_touchingRings && p->m_touchingRings->count() > 0) ||
           p->m_isDashing || p->m_isDart || p->m_isBird || p->m_isShip || p->m_isSwing;
}

static void cbfAdvancePlayer(PlayLayer* pl, PlayerObject* p, float d, float stepDelta) {
    if (!pl || !p || d <= 1e-6f) return;
    bool wasOnGround = p->m_isOnGround;
    cocos2d::CCPoint prevPos = p->getPosition();
    p->update(d);
    pl->checkCollisions(p, stepDelta > 0.0f ? stepDelta : d, true);
    if (wasOnGround && !p->m_isOnGround && p->m_yVelocity <= 0.0 && !p->m_isDead &&
        !p->m_isShip && !p->m_isBird && !p->m_isDart && !p->m_isSwing &&
        std::abs(p->getPositionY() - prevPos.y) < 0.35f) {
        p->m_isOnGround = true;
    }
    p->updateRotation(d);
    if (p->m_collisionLogTop) p->m_collisionLogTop->removeAllObjects();
    if (p->m_collisionLogBottom) p->m_collisionLogBottom->removeAllObjects();
    if (p->m_collisionLogLeft) p->m_collisionLogLeft->removeAllObjects();
    if (p->m_collisionLogRight) p->m_collisionLogRight->removeAllObjects();
    p->m_lastCollisionLeft = -1;
    p->m_lastCollisionRight = -1;
    p->m_lastCollisionBottom = -1;
    p->m_lastCollisionTop = -1;
}

void clearAnalysisCbfInputs() {
    s_cbfStepInputs.clear();
}

void pushAnalysisCbfInput(double alpha, bool down, int button, bool isPlayer1) {
    s_cbfStepInputs.push_back({alpha, down, button, isPlayer1, 0});
}

class $modify(AxisPlayerObjectHook, PlayerObject) {
    bool collidedWithObjectInternal(float dt, GameObject* object, cocos2d::CCRect rect, bool skipCheck) {
        if (!s_trajectorySimulating && !frame_counter::isShadowSimulating() && !frame_counter::isBaselineStepping() &&
            object && GJBaseGameLayer::get()) {
            if (object->m_objectType == GameObjectType::Hazard ||
                object->m_objectType == GameObjectType::AnimatedHazard ||
                object->m_objectType == GameObjectType::Solid ||
                object->m_objectType == GameObjectType::Slope) {
                s_lastDeathObject = object;
            }
        }
        return PlayerObject::collidedWithObjectInternal(dt, object, rect, skipCheck);
    }

    void playDeathEffect() {
        if (isTrajectorySimulating() || frame_counter::isShadowSimulating() || frame_counter::isBaselineStepping() ||
            Config::get().getBool("cosmetic.no_death_effect", false)) {
            return;
        }
        PlayerObject::playDeathEffect();
    }

    void playSpawnEffect() {
        if (isTrajectorySimulating() || frame_counter::isShadowSimulating() || frame_counter::isBaselineStepping() ||
            Config::get().getBool("cosmetic.no_respawn_flash", false)) {
            return;
        }
        PlayerObject::playSpawnEffect();
    }

    void playSpiderDashEffect(CCPoint from, CCPoint to) {
        if (isTrajectorySimulating() || frame_counter::isShadowSimulating() || frame_counter::isBaselineStepping() ||
            Config::get().getBool("cosmetic.no_spider_dash", false)) {
            return;
        }
        PlayerObject::playSpiderDashEffect(from, to);
    }

    void toggleGhostEffect(GhostType type) {
        if (isTrajectorySimulating() || frame_counter::isShadowSimulating() || frame_counter::isBaselineStepping()) {
            return;
        }
        if (Config::get().getBool("cosmetic.no_ghost_trail", false)) {
            type = GhostType::Disabled;
        }
        PlayerObject::toggleGhostEffect(type);
    }

    void incrementJumps() {
        if (isTrajectorySimulating() || frame_counter::isShadowSimulating() || frame_counter::isBaselineStepping() ||
            isSafeModeEnforced()) {
            return;
        }
        PlayerObject::incrementJumps();
    }

    void activateStreak() {
        if (isTrajectorySimulating() || frame_counter::isShadowSimulating() || frame_counter::isBaselineStepping()) {
            return;
        }
        PlayerObject::activateStreak();
    }

    void spawnCircle() {
        if (isTrajectorySimulating() || frame_counter::isShadowSimulating() || frame_counter::isBaselineStepping()) {
            return;
        }
        PlayerObject::spawnCircle();
    }

    void spawnDualCircle() {
        if (isTrajectorySimulating() || frame_counter::isShadowSimulating() || frame_counter::isBaselineStepping()) {
            return;
        }
        PlayerObject::spawnDualCircle();
    }

    void playBumpEffect(int objectType, GameObject* object) {
        if (isTrajectorySimulating() || frame_counter::isShadowSimulating() || frame_counter::isBaselineStepping()) {
            return;
        }
        PlayerObject::playBumpEffect(objectType, object);
    }

    void playerDestroyed(bool noEffects) {
        if (frame_counter::isShadowSimulating() && frame_counter::isShadowSimPlayer(this)) {
            frame_counter::onShadowPlayerDestroyed(this, nullptr);
            return;
        }
        if (frame_counter::isBaselineStepping()) {
            frame_counter::onBaselinePlayerDestroyed(this, nullptr);
            this->m_isDead = true;
            return;
        }
        if (s_trajectorySimulating && isTrajectorySimPlayer(this)) {
            this->m_isDead = true;
            s_trajectoryDead = true;
            return;
        }
        if (auto* pl = PlayLayer::get()) {
            if (this == pl->m_player1 || this == pl->m_player2) {
                s_runtime.isDead = true;
            }
        }
        PlayerObject::playerDestroyed(noEffects);
    }

    void stopDashing() {
        PlayerObject::stopDashing();
        if (s_trajectorySimulating && isTrajectorySimPlayer(this) && m_dashFireSprite) {
            m_dashFireSprite->setVisible(false);
        }
    }

    void update(float dt) {
        if (frame_counter::isShadowSimulating()) {
            PlayerObject::update(dt);
            return;
        }
        bool baselineStep = frame_counter::isBaselineStepping();
        auto const& fast = Config::get().fast();

        if (!baselineStep) {
            if (fast.jumpHack) {
                this->m_isOnGround = true;
            }
            if (fast.forceIce) {
                this->m_isOnIce = !fast.forceIceDisable;
            }
            if (fast.forcePlatformer && !m_isPlatformer) {
                this->togglePlatformerMode(true);
            }
        }

        if (s_trajectorySimulating) {
            PlayerObject::update(dt);
            if (isTrajectorySimPlayer(this)) {
                hideSimPlayerEffects(this);
            }
            return;
        }

        auto* pl = PlayLayer::get();
        if (!s_cbfMidStep && pl && this == pl->m_player2 && s_cbfP2Handled) {
            s_cbfP2Handled = false;
        } else if (!s_cbfMidStep && pl && (fast.replayState == 2 || baselineStep) && !s_cbfStepInputs.empty() &&
            this == pl->m_player1) {
            PlayerObject* p2 = pl->m_player2;
            s_cbfP1Split = true;
            s_cbfP2Split = pl->m_gameState.m_isDualMode && (p2 != nullptr);
            s_cbfP1Pos = this->getPosition();
            if (p2) s_cbfP2Pos = p2->getPosition();

            s_cbfMidStep = true;
            double prev = 0.0;
            for (auto const& s : s_cbfStepInputs) {
                float d = dt * static_cast<float>(std::max(0.0, s.alpha - prev));
                if (s_cbfP1Split && d > 0.0f) cbfAdvancePlayer(pl, this, d, dt);
                if (s_cbfP2Split && p2 && d > 0.0f) cbfAdvancePlayer(pl, p2, d, dt);
                s_runtime.isReplayingInput = true;
                if (!baselineStep && s.button == 1) {
                    if (s.down) recordClickDown();
                    else recordClickUp();
                }
                pl->handleButton(s.down, s.button, s.isPlayer1);
                if (!baselineStep) {
                    frame_counter::onPlaybackInput(s.eventIndex, s.isPlayer1);
                }
                s_runtime.isReplayingInput = false;
                prev = s.alpha;
            }
            s_cbfRotDelta = dt * static_cast<float>(std::max(0.0, 1.0 - prev));
            PlayerObject::update(s_cbfP1Split ? s_cbfRotDelta : dt);
            if (p2 && pl->m_gameState.m_isDualMode) {
                p2->update(s_cbfP2Split ? s_cbfRotDelta : dt);
                s_cbfP2Handled = true;
            }
            s_cbfMidStep = false;
            s_cbfStepInputs.clear();
        } else {
            PlayerObject::update(dt);
        }

        if (baselineStep) {
            return;
        }

        if (fast.hidePlayer) {
            this->setVisible(false);
        }

        if (m_regularTrail) {
            if (fast.noTrail || (fast.noTrailBehindWave && m_isDart)) {
                m_regularTrail->setVisible(false);
            } else if (fast.trailAlwaysOn) {
                m_regularTrail->setVisible(true);
                m_regularTrail->setOpacity(255);
            }
        }

        if (fast.noDashFire && m_dashFireSprite) {
            m_dashFireSprite->setVisible(false);
        }
        if (fast.noRobotFire && m_robotBurstParticles) {
            m_robotBurstParticles->setVisible(false);
        }
        if (fast.noSwingFire) {
            if (m_swingBurstParticles1) m_swingBurstParticles1->setVisible(false);
            if (m_swingBurstParticles2) m_swingBurstParticles2->setVisible(false);
        }
    }

    void updateRotation(float t) {
        if (isTrajectorySimulating() || frame_counter::isShadowSimulating()) {
            PlayerObject::updateRotation(t);
            return;
        }
        auto* pl = PlayLayer::get();
        if (!s_cbfMidStep && pl && this == pl->m_player1 && s_cbfP1Split) {
            PlayerObject::updateRotation(s_cbfRotDelta);
            this->m_lastPosition = s_cbfP1Pos;
            s_cbfP1Split = false;
        } else if (!s_cbfMidStep && pl && this == pl->m_player2 && s_cbfP2Split) {
            PlayerObject::updateRotation(s_cbfRotDelta);
            this->m_lastPosition = s_cbfP2Pos;
            s_cbfP2Split = false;
        } else {
            PlayerObject::updateRotation(t);
        }
    }

    bool pushButton(PlayerButton btn) {
        if (!isTrajectorySimulating() && !frame_counter::isShadowSimulating() && !frame_counter::isBaselineStepping() &&
            Config::get().getBool("level.shipcopter", false) && m_isShip) {
            this->flipGravity(!m_isUpsideDown, true);
        }
        return PlayerObject::pushButton(btn);
    }
};

// ============================================================================
// GJBaseGameLayer Hooks (Input, Replay, Auto Clicker, Frame Stepper,
// Noclip tick processing, Hitbox Trail, Stop Triggers on Death, Show Triggers)
// ============================================================================
class $modify(AxisBaseGameLayerHook, GJBaseGameLayer) {
    struct QueuedBtnMeta {
        int button = 1;
        bool down = false;
        bool player2 = false;
        double stepOffset = 0.0;
    };

    struct Fields {
        bool m_inSecondHalfTick = false;
        int m_lastInjectedTick = 0;
        int m_lastFrameSeen = 0;
        bool m_hasRecordedBtn[2][4]{};
        bool m_lastRecordedDown[2][4]{};
        std::deque<QueuedBtnMeta> m_captureQueued;
    };

    void syncTickClockState() {
        if (s_resetTickClock) {
            s_resetTickClock = false;
            s_syncTickClock = false;
            m_fields->m_inSecondHalfTick = false;
            m_fields->m_lastInjectedTick = 0;
            m_fields->m_lastFrameSeen = 0;
            std::memset(m_fields->m_hasRecordedBtn, 0, sizeof(m_fields->m_hasRecordedBtn));
            std::memset(m_fields->m_lastRecordedDown, 0, sizeof(m_fields->m_lastRecordedDown));
        } else if (s_syncTickClock) {
            s_syncTickClock = false;
            m_fields->m_inSecondHalfTick = false;
            m_fields->m_lastInjectedTick = s_runtime.totalFrames;
            m_fields->m_lastFrameSeen = s_runtime.totalFrames;
            std::memset(m_fields->m_hasRecordedBtn, 0, sizeof(m_fields->m_hasRecordedBtn));
            std::memset(m_fields->m_lastRecordedDown, 0, sizeof(m_fields->m_lastRecordedDown));
        }
    }

    void checkContinueTransition() {
        auto& cfg = Config::get();
        if (cfg.fast().replayState == 2 &&
            s_runtime.continueAfterPlayback &&
            !s_runtime.replayEvents.empty() &&
            s_runtime.replayPlaybackCursor >= s_runtime.replayEvents.size()) {
            s_runtime.continueAfterPlayback = false;
            s_runtime.replayDirty = true;
            cfg.setInt("replay.state", 1);
            cfg.markDirty();
            showQuickToast("Continuing macro recording...", ToastIcon::Info, 0.80f);
        }
    }

    void recordEventTransition(bool down, int button, bool isPlayer1, double stepOffset) {
        int targetFrame = s_runtime.totalFrames + 1;
        if (targetFrame < m_fields->m_lastFrameSeen) {
            std::memset(m_fields->m_hasRecordedBtn, 0, sizeof(m_fields->m_hasRecordedBtn));
            std::memset(m_fields->m_lastRecordedDown, 0, sizeof(m_fields->m_lastRecordedDown));
        }
        m_fields->m_lastFrameSeen = targetFrame;

        int pIdx = isPlayer1 ? 0 : 1;
        if (button >= 1 && button <= 3) {
            if (!m_fields->m_hasRecordedBtn[pIdx][button] && !down) {
                return;
            }
            if (m_fields->m_hasRecordedBtn[pIdx][button] && m_fields->m_lastRecordedDown[pIdx][button] == down) {
                return;
            }
            m_fields->m_hasRecordedBtn[pIdx][button] = true;
            m_fields->m_lastRecordedDown[pIdx][button] = down;
        }

        PlayerObject* p = isPlayer1 ? m_player1 : m_player2;
        ReplayInputEvent ev;
        ev.frame = targetFrame;
        ev.button = button;
        ev.player2 = !isPlayer1;
        ev.down = down;
        ev.stepOffset = std::clamp(stepOffset, 0.0, 0.9999);
        if (p) {
            ev.x = p->getPositionX();
            ev.y = p->getPositionY();
            ev.rotation = p->getRotation();
            ev.yVel = p->m_yVelocity;
        }
        s_runtime.replayEvents.push_back(ev);
        s_runtime.replayDirty = true;
    }

    void processQueuedButtons(float dt, bool clearInputQueue) {
        if (frame_counter::isBaselineStepping() || frame_counter::isShadowSimulating()) {
            m_fields->m_captureQueued.clear();
            m_queuedButtons.clear();
            GJBaseGameLayer::processQueuedButtons(dt, clearInputQueue);
            return;
        }
        auto const& fast = Config::get().fast();
        auto* pl = PlayLayer::get();
        bool livePlay = pl && !pl->m_isPaused && !pl->m_hasCompletedLevel && pl->m_started && !s_runtime.isDead;

        m_fields->m_captureQueued.clear();
        if (livePlay) {
            syncTickClockState();
            checkContinueTransition();
        }

        int replayState = Config::get().fast().replayState;
        bool isRecordingNow = livePlay && (replayState == 1);
        bool isPlayingNow = livePlay && (replayState == 2) && !s_runtime.replayEvents.empty();

        // Capture live queued inputs for CPS (all live modes unless blocked by Ignore Inputs) and recording
        if (livePlay && !(isPlayingNow && fast.replayBlockInputs)) {
            bool extCbfOn = isRecordingNow && isExternalCbfModActive();
            bool vanillaCbsOn = isRecordingNow && !extCbfOn && isVanillaCbsActive();
            double denom = std::max(static_cast<double>(dt), 1e-6);
            for (auto const& cmd : m_queuedButtons) {
                if (!clearInputQueue && cmd.m_timestamp >= m_timestamp + dt) {
                    break;
                }
                int btn = static_cast<int>(cmd.m_button);
                double off = 0.0;
                if (extCbfOn) {
                    off = std::clamp((cmd.m_timestamp - m_timestamp) / denom, 0.0, 0.9999);
                } else if (vanillaCbsOn && m_fields->m_inSecondHalfTick) {
                    off = 0.5;
                }
                m_fields->m_captureQueued.push_back({btn, cmd.m_isPush, cmd.m_isPlayer2, off});
            }
        }

        // Playback: strip live user commands if Ignore Inputs is enabled
        if (isPlayingNow && fast.replayBlockInputs) {
            m_queuedButtons.clear();
        }

        GJBaseGameLayer::processQueuedButtons(dt, clearInputQueue);

        // Mobile ARM fallback: if GD inlined handleButton inside processQueuedButtons,
        // m_captureQueued entries weren't consumed by handleButton hook -> track CPS (and record if Rec) here!
        if (livePlay && !m_fields->m_captureQueued.empty()) {
            for (auto const& meta : m_fields->m_captureQueued) {
                if (meta.button == 1) {
                    if (meta.down) recordClickDown();
                    else recordClickUp();
                }
                if (isRecordingNow) {
                    recordEventTransition(meta.down, meta.button, !meta.player2, meta.stepOffset);
                }
            }
        }

        m_fields->m_captureQueued.clear();
    }

    void handleButton(bool down, int button, bool isPlayer1) {
        if (s_trajectorySimulating || frame_counter::isShadowSimulating()) {
            GJBaseGameLayer::handleButton(down, button, isPlayer1);
            return;
        }
        if (frame_counter::isBaselineStepping()) {
            if (s_cbfMidStep || frame_counter::shouldAllowBaselineButton()) {
                GJBaseGameLayer::handleButton(down, button, isPlayer1);
            }
            return;
        }
        auto const& fast = Config::get().fast();

        // Block live user inputs during Replay playback (before CPS tracking and before GD handles click!)
        if (fast.replayState == 2 && !s_runtime.replayEvents.empty() &&
            fast.replayBlockInputs && !s_runtime.isReplayingInput) {
            return;
        }

        double off = 0.0;
        if (!s_runtime.isReplayingInput && !m_fields->m_captureQueued.empty()) {
            bool p2 = !isPlayer1;
            auto it = std::find_if(m_fields->m_captureQueued.begin(), m_fields->m_captureQueued.end(),
                [button, down, p2](QueuedBtnMeta const& m) {
                    return m.button == button && m.down == down && m.player2 == p2;
                });
            if (it != m_fields->m_captureQueued.end()) {
                off = it->stepOffset;
                m_fields->m_captureQueued.erase(it);
            }
        } else if (!s_runtime.isReplayingInput &&
                   !isExternalCbfModActive() && isVanillaCbsActive() &&
                   m_fields->m_inSecondHalfTick) {
            off = 0.5;
        }

        if (button == 1 && !s_runtime.isReplayingInput) {
            if (down) recordClickDown();
            else recordClickUp();
        }

        if (fast.replayState == 1 && !s_runtime.isReplayingInput) { // Record
            recordEventTransition(down, button, isPlayer1, off);
        }

        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }

    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        if (frame_counter::isBaselineStepping()) {
            frame_counter::onBaselinePreCommands(this, dt, isHalfTick, isLastTick);
            GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
            frame_counter::onBaselinePostCommands(this, dt, isHalfTick, isLastTick);
            return;
        }
        (void)isLastTick;
        auto const& fast = Config::get().fast();
        auto* pl = PlayLayer::get();
        auto* ed = (!pl) ? LevelEditorLayer::get() : nullptr;

        bool livePlay = pl && !pl->m_isPaused && !pl->m_hasCompletedLevel && pl->m_started && !s_runtime.isDead && (dt > 0.0f);
        bool isFirstHalfOnly = false;
        bool isSecondHalf = false;
        if (livePlay) {
            syncTickClockState();
            int currentTick = s_runtime.totalFrames + 1;
            isFirstHalfOnly = (isHalfTick && !m_fields->m_inSecondHalfTick);
            isSecondHalf = (isHalfTick && m_fields->m_inSecondHalfTick);
            bool isNewTick = !m_fields->m_inSecondHalfTick && (currentTick != m_fields->m_lastInjectedTick);

            if (isNewTick) {
                m_fields->m_lastInjectedTick = currentTick;
                s_cbfStepInputs.clear();
                checkContinueTransition();

                // Auto Clicker (Hold / Release / Offset / Mode)
                if (fast.autoClicker) {
                    auto& cfg = Config::get();
                    int holdFrames = std::max(1, cfg.getInt("level.auto_clicker.hold", 1));
                    int relFrames = std::max(1, cfg.getInt("level.auto_clicker.release", 5));
                    int offsetFrames = std::max(0, cfg.getInt("level.auto_clicker.offset", 0));
                    int cycle = holdFrames + relFrames;
                    if (currentTick >= offsetFrames) {
                        int posInCycle = (currentTick - offsetFrames) % cycle;
                        int mode = cfg.getInt("level.auto_clicker.mode", 0); // 0=Both, 1=P1, 2=P2
                        if (posInCycle == 0) {
                            if (mode == 0 || mode == 1) this->handleButton(true, 1, true);
                            if (mode == 0 || mode == 2) this->handleButton(true, 1, false);
                        } else if (posInCycle == holdFrames) {
                            if (mode == 0 || mode == 1) this->handleButton(false, 1, true);
                            if (mode == 0 || mode == 2) this->handleButton(false, 1, false);
                        }
                    }
                }
            }

            // Deterministic Replay Playback synchronized 1:1 with the 240Hz processCommands tick clock
            if (fast.replayState == 2 && !s_runtime.replayEvents.empty()) {
                bool extCbfOn = isExternalCbfModActive();
                struct ReplayGuard {
                    ReplayGuard() { s_runtime.isReplayingInput = true; }
                    ~ReplayGuard() { s_runtime.isReplayingInput = false; }
                } guard;

                bool pressedThisTick[2][4]{};
                while (s_runtime.replayPlaybackCursor < s_runtime.replayEvents.size()) {
                    auto const& ev = s_runtime.replayEvents[s_runtime.replayPlaybackCursor];
                    if (ev.frame > currentTick) break;
                    // On first half of a vanilla CBS split tick, defer >= 0.25 sub-frame events to second half
                    if (isFirstHalfOnly && ev.frame == currentTick && ev.stepOffset >= 0.25) {
                        break;
                    }

                    bool p2 = ev.player2;
                    if (!m_levelSettings || !m_levelSettings->m_twoPlayerMode || !m_gameState.m_isDualMode) {
                        p2 = false;
                    }
                    int pIdx = p2 ? 1 : 0;
                    int btn = std::clamp(ev.button, 1, 3);

                    if (!isHalfTick &&
                        extCbfOn &&
                        ev.frame == currentTick &&
                        ev.stepOffset > 0.005 &&
                        ev.button >= 1 && ev.button <= 3) {
                        s_cbfStepInputs.push_back({ev.stepOffset, ev.down, ev.button, !p2, s_runtime.replayPlaybackCursor});
                    } else if (!isSecondHalf || ev.frame <= currentTick) {
                        // Never press and immediately release in the same processCommands step before PlayerObject::update()
                        if (ev.frame == currentTick && !ev.down && pressedThisTick[pIdx][btn]) {
                            break;
                        }
                        if (ev.down) {
                            pressedThisTick[pIdx][btn] = true;
                        }
                        if (ev.button == 1) {
                            if (ev.down) recordClickDown();
                            else recordClickUp();
                        }
                        GJBaseGameLayer::handleButton(ev.down, ev.button, !p2);
                        frame_counter::onPlaybackInput(s_runtime.replayPlaybackCursor, !p2);
                    }
                    s_runtime.replayPlaybackCursor++;
                }
                checkContinueTransition();
            }
        }

        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);

        if (livePlay) {
            if (isFirstHalfOnly) {
                m_fields->m_inSecondHalfTick = true;
            } else {
                m_fields->m_inSecondHalfTick = false;
                s_runtime.totalFrames++;
                if (frame_counter::isLiveSyncAnalyzing()) {
                    frame_counter::onLiveAnalysisTick(this, s_runtime.totalFrames);
                }
            }
        }

        bool editorPlaying = ed && ed->m_playbackMode == PlaybackMode::Playing;
        if (!pl && !editorPlaying) return;

        // Noclip per-tick collision accounting (PlayLayer + LevelEditorLayer playtest)
        if ((pl && !pl->m_hasCompletedLevel && !pl->m_levelEndAnimationStarted) || editorPlaying) {
            if (s_runtime.wouldDieThisTick) {
                s_runtime.noclipFrames++;
                s_runtime.noclipCollidingNow = true;
                if (!s_runtime.wasCollidingLastTick) {
                    s_runtime.noclipDeaths++;
                }
            } else {
                s_runtime.noclipCollidingNow = false;
            }
            s_runtime.wasCollidingLastTick = s_runtime.wouldDieThisTick;
            s_runtime.wouldDieThisTick = false;

            if (pl) {
                int progressFrames = static_cast<int>(m_gameState.m_currentProgress);
                int denom = std::max(progressFrames, s_runtime.totalFrames);
                if (denom > 0) {
                    float acc = 100.0f * (1.0f - static_cast<float>(s_runtime.noclipFrames) / static_cast<float>(denom));
                    s_runtime.noclipAccuracy = std::clamp(acc, 0.0f, 100.0f);
                }

                // Noclip Limits enforcement
                if (fast.noclip && Config::get().getBool("level.noclip_limits", false) && !s_runtime.isDead) {
                    auto& cfg = Config::get();
                    bool exceedDeaths = cfg.getBool("level.noclip_limits.deaths_on", false) &&
                        s_runtime.noclipDeaths >= cfg.getInt("level.noclip_limits.deaths_limit", 3);
                    bool exceedAcc = cfg.getBool("level.noclip_limits.acc_on", true) &&
                        denom > 10 &&
                        s_runtime.noclipAccuracy < cfg.getFloat("level.noclip_limits.acc_limit", 99.0f);
                    if ((exceedDeaths || exceedAcc) && m_player1) {
                        struct BypassKillGuard {
                            BypassKillGuard() { s_bypassNoclipKill = true; }
                            ~BypassKillGuard() { s_bypassNoclipKill = false; }
                        } guard;
                        pl->destroyPlayer(m_player1, nullptr);
                    }
                }
            }
        }

        // Hitbox Trail recording (PlayLayer + LevelEditorLayer playtest)
        bool alivePlayLayer = pl && !s_runtime.isDead && !pl->m_hasCompletedLevel && (!m_player1 || !m_player1->m_isDead);
        bool aliveEditor = editorPlaying && !s_runtime.editorDead && (!m_player1 || !m_player1->m_isDead);
        bool recordTrail = fast.showHitboxesTrail || (fast.showHitboxesOnDeath && fast.showHitboxesOnDeathTrail);
        if (recordTrail && (alivePlayLayer || aliveEditor) && m_player1) {
            int maxDraw = std::clamp(fast.showHitboxesTrailMaxDraw, 10, 2400);
            bool uncapped = (ed != nullptr) && fast.showHitboxesTrailUncappedEditor;
            float innerScale1 = (m_player1->m_vehicleSize >= 1.0f) ? 0.25f : 0.4f;
            s_playerTrail1.push_back({
                m_player1->getObjectRect(),
                m_player1->getObjectRect(innerScale1, innerScale1),
                isHalfTick
            });
            if (!uncapped) {
                while (static_cast<int>(s_playerTrail1.size()) > maxDraw) {
                    s_playerTrail1.pop_front();
                }
            }

            if (m_gameState.m_isDualMode && m_player2 && !m_player2->m_isDead) {
                float innerScale2 = (m_player2->m_vehicleSize >= 1.0f) ? 0.25f : 0.4f;
                s_playerTrail2.push_back({
                    m_player2->getObjectRect(),
                    m_player2->getObjectRect(innerScale2, innerScale2),
                    isHalfTick
                });
                if (!uncapped) {
                    while (static_cast<int>(s_playerTrail2.size()) > maxDraw) {
                        s_playerTrail2.pop_front();
                    }
                }
            }
        }
    }

    void update(float dt) {
        if (frame_counter::isBaselineStepping() || frame_counter::isShadowSimulating()) {
            GJBaseGameLayer::update(dt);
            return;
        }
        auto* pl = PlayLayer::get();
        if (frame_counter::isAnalyzing() && pl) {
            frame_counter::updateVisuals(pl, dt);
            return;
        }
        auto const& fast = Config::get().fast();

        // Stop Triggers on Death
        if (fast.stopTriggersOnDeath && pl) {
            if ((m_player1 && m_player1->m_isDead) || (m_player2 && m_player2->m_isDead)) {
                return;
            }
        }

        // Frame Stepper (Eclipse-style dt=0 freeze / 1/TPS step)
        if (fast.frameStepper) {
            bool usable = false;
            if (pl) {
                usable = !pl->m_isPaused && !pl->m_hasCompletedLevel && pl->m_started &&
                         (!m_player1 || !m_player1->m_isDead);
            } else if (auto* ed = LevelEditorLayer::get()) {
                usable = (ed->m_playbackMode == PlaybackMode::Playing);
            }

            if (usable && s_runtime.frameStepperPaused) {
                if (!s_runtime.stepNextFrame) {
                    GJBaseGameLayer::update(0.0f);
                    return;
                }
                s_runtime.stepNextFrame = false;
                float tps = static_cast<float>(fast.physicsTpsEnabled ? std::max(60, fast.physicsTps) : 240);
                dt = 1.0f / tps;
            }
        }

        GJBaseGameLayer::update(dt);
    }

    void addToGroups(GameObject* obj, bool duplicateTrigger) {
        if (obj && obj == s_lastEditedTrigger) {
            obj->m_outerSectionIndex = s_originalSectionIndex;
            GJBaseGameLayer::addToSection(obj);
            s_lastEditedTrigger = nullptr;
        }
        GJBaseGameLayer::addToGroups(obj, duplicateTrigger);
    }

    void updateDebugDraw() {
        s_slopeHitboxFix = true;
        GJBaseGameLayer::updateDebugDraw();
        s_slopeHitboxFix = false;
    }

    void shakeCamera(float duration, float strength, float interval) {
        if (isTrajectorySimulating() ||
            frame_counter::isBaselineStepping() ||
            frame_counter::isShadowSimulating() ||
            Config::get().getBool("cosmetic.no_shake", false) ||
            Config::get().getBool("cosmetic.no_end_shake", false) ||
            Config::get().getBool("cosmetic.no_camera_shake", false)) {
            return;
        }
        GJBaseGameLayer::shakeCamera(duration, strength, interval);
    }

    void lightningFlash(CCPoint from, CCPoint to, ccColor3B color, float lineWidth, float duration, int displacement, bool flash, float opacity) {
        auto& cfg = Config::get();
        if (isTrajectorySimulating() ||
            frame_counter::isBaselineStepping() ||
            frame_counter::isShadowSimulating() ||
            cfg.getBool("cosmetic.no_portal_lightning", false) ||
            cfg.getBool("cosmetic.no_bg_flash", false) ||
            cfg.getBool("cosmetic.no_lightning", false)) {
            return;
        }
        GJBaseGameLayer::lightningFlash(from, to, color, lineWidth, duration, displacement, flash, opacity);
    }

    void toggleFlipped(bool flip, bool noEffects) {
        if (isTrajectorySimulating() ||
            frame_counter::isShadowSimulating() ||
            Config::get().getBool("cosmetic.no_mirror", false) ||
            Config::get().getBool("cosmetic.no_mirror_portal", false)) {
            return;
        }
        GJBaseGameLayer::toggleFlipped(flip, noEffects);
    }

    bool canBeActivatedByPlayer(PlayerObject* player, EffectGameObject* object) {
        if (s_trajectorySimulating || frame_counter::isShadowSimulating()) {
            return false;
        }
        return GJBaseGameLayer::canBeActivatedByPlayer(player, object);
    }

    void playerTouchedRing(PlayerObject* player, RingObject* object) {
        if (s_trajectorySimulating || frame_counter::isShadowSimulating()) {
            return;
        }
        GJBaseGameLayer::playerTouchedRing(player, object);
    }

    void gameEventTriggered(GJGameEvent event, int material, int playerID) {
        if (isTrajectorySimulating() || frame_counter::isShadowSimulating()) {
            return;
        }
        GJBaseGameLayer::gameEventTriggered(event, material, playerID);
    }

    void playExitDualEffect(PlayerObject* player) {
        if (isTrajectorySimulating() || frame_counter::isBaselineStepping() || frame_counter::isShadowSimulating()) {
            return;
        }
        GJBaseGameLayer::playExitDualEffect(player);
    }

    void activateSFXTrigger(SFXTriggerGameObject* object) {
        if (isTrajectorySimulating() || frame_counter::isShadowSimulating()) {
            return;
        }
        GJBaseGameLayer::activateSFXTrigger(object);
    }

    void activateSongEditTrigger(SongTriggerGameObject* object) {
        if (isTrajectorySimulating() || frame_counter::isShadowSimulating()) {
            return;
        }
        GJBaseGameLayer::activateSongEditTrigger(object);
    }

    void flipGravity(PlayerObject* player, bool flip, bool noEffects) {
        if (frame_counter::isShadowSimulating()) {
            if (frame_counter::isShadowSimPlayer(player)) {
                GJBaseGameLayer::flipGravity(player, flip, true);
            }
            return;
        }
        if (isTrajectorySimulating()) {
            if (isTrajectorySimPlayer(player)) {
                GJBaseGameLayer::flipGravity(player, flip, true);
            }
            return;
        }
        GJBaseGameLayer::flipGravity(player, flip, noEffects);
    }

    void loadLevelSettings() {
        if (!Config::get().fast().forcePlatformer || !PlayLayer::get() || !m_levelSettings || m_levelSettings->m_platformerMode) {
            GJBaseGameLayer::loadLevelSettings();
            return;
        }
        m_levelSettings->m_platformerMode = true;
        int origLength = m_levelSettings->m_level ? m_levelSettings->m_level->m_levelLength : 0;
        GJBaseGameLayer::loadLevelSettings();
        if (m_levelSettings->m_level) {
            m_levelSettings->m_level->m_levelLength = origLength;
        }
        m_levelSettings->m_platformerMode = false;
    }

    void createBackground(int background) {
        auto& cfg = Config::get();
        if (!m_isEditor && cfg.fast().showLayout && cfg.getBool("level.show_layout.bg", true)) {
            background = 13;
        }
        GJBaseGameLayer::createBackground(background);
    }

    void createMiddleground(int middleground) {
        if (!m_isEditor && Config::get().fast().showLayout) {
            middleground = 0;
        }
        GJBaseGameLayer::createMiddleground(middleground);
    }

    void updateColor(
        cocos2d::ccColor3B& color,
        float fadeTime,
        int colorID,
        bool blending,
        float opacity,
        cocos2d::ccHSVValue& copyHSV,
        int colorIDToCopy,
        bool copyOpacity,
        EffectGameObject* callerObject,
        int unk1,
        int unk2
    ) {
        if (!m_isEditor && Config::get().fast().showLayout) {
            auto& cfg = Config::get();
            switch (colorID) {
                case 1000: // BG
                    if (cfg.getBool("level.show_layout.bg", true)) {
                        color = toCCColor3B(cfg.getColor("level.show_layout.bg_color", {0.16f, 0.16f, 0.24f, 1.0f}));
                        opacity = 1.0f;
                    }
                    break;
                case 1001: // G1
                case 1009: // G2
                    if (cfg.getBool("level.show_layout.ground", true)) {
                        color = toCCColor3B(cfg.getColor("level.show_layout.ground_color", {0.10f, 0.10f, 0.16f, 1.0f}));
                        opacity = 1.0f;
                    }
                    break;
                case 1002: // Line
                    color = {255, 255, 255};
                    opacity = 1.0f;
                    break;
                case 1013: // MG1
                case 1014: // MG2
                    if (cfg.getBool("level.show_layout.mg", true)) {
                        color = toCCColor3B(cfg.getColor("level.show_layout.mg_color", {0.13f, 0.13f, 0.20f, 1.0f}));
                        opacity = 1.0f;
                    }
                    break;
                default:
                    if (cfg.getBool("level.show_layout.obj", true)) {
                        color = toCCColor3B(cfg.getColor("level.show_layout.obj_color", {1.0f, 1.0f, 1.0f, 1.0f}));
                        opacity = 1.0f;
                        blending = false;
                        colorIDToCopy = 0;
                        copyOpacity = false;
                    }
                    break;
            }
        }
        GJBaseGameLayer::updateColor(
            color, fadeTime, colorID, blending, opacity,
            copyHSV, colorIDToCopy, copyOpacity, callerObject, unk1, unk2
        );
    }
};

// ============================================================================
// GJGroundLayer: Clean flat ground texture when Show Layout is enabled
// ============================================================================
class $modify(AxisLayoutGroundHook, GJGroundLayer) {
    static GJGroundLayer* create(int groundID, int lineType) {
        auto& cfg = Config::get();
        if (PlayLayer::get() && cfg.fast().showLayout && cfg.getBool("level.show_layout.ground", true)) {
            groundID = 1;
            lineType = 1;
        }
        return GJGroundLayer::create(groundID, lineType);
    }
};

// ============================================================================
// LevelSettingsLayer: All Modes Platformer starting gamemode buttons
// ============================================================================
class $modify(AxisAllModesLevelSettingsHook, LevelSettingsLayer) {
    void updateGameplayModeButtons() {
        LevelSettingsLayer::updateGameplayModeButtons();
        if (!Config::get().fast().allModesPlatformer || !m_modeToggles) return;
        for (unsigned int i = 0; i < m_modeToggles->count(); ++i) {
            if (auto* item = typeinfo_cast<CCMenuItem*>(m_modeToggles->objectAtIndex(i))) {
                if (!item->isEnabled()) {
                    item->setEnabled(true);
                    if (auto* rgba = typeinfo_cast<CCRGBAProtocol*>(item)) {
                        rgba->setColor(cocos2d::ccColor3B{255, 255, 255});
                        rgba->setOpacity(255);
                    }
                    if (auto* btn = typeinfo_cast<CCMenuItemSpriteExtra*>(item)) {
                        if (auto* norm = btn->getNormalImage()) {
                            if (auto* nRgba = typeinfo_cast<CCRGBAProtocol*>(norm)) {
                                nRgba->setColor(cocos2d::ccColor3B{255, 255, 255});
                                nRgba->setOpacity(255);
                            }
                        }
                    }
                }
            }
        }
    }
};

// ============================================================================
// PlayLayer Hooks (Noclip + Tint, Hitboxes + Trail, StartPos Switcher,
// Smart StartPos, Show Layout, Show Triggers, Safe Mode, Checkpoint Limit,
// Instant Complete, Respawn Time, 0% Practice Complete, Cosmetics)
// ============================================================================
class $modify(AxisPlayLayerHook, PlayLayer) {
    struct Fields {
        int m_savedJumps = 0;
        int m_savedAttempts = 0;
        bool m_hasRespawnedWithCheckpoint = false;
        bool m_instantCompleteDone = false;
        bool m_completedRun = false;
        bool m_wasShowLayout = false;
        bool m_wasForcePlatformer = false;
        cocos2d::CCLayerColor* m_noclipTintLayer = nullptr;
        cocos2d::CCLayerColor* m_layoutBgLayer = nullptr;
        cocos2d::CCDrawNode* m_hitboxNode = nullptr;
        cocos2d::CCDrawNode* m_trajDrawNode = nullptr;
        PlayerObject* m_trajSimPlayer1 = nullptr;
        PlayerObject* m_trajSimPlayer2 = nullptr;
        AxisStartPosSwitcherNode* m_startPosSwitcher = nullptr;
        float m_noclipTintAlpha = 0.0f;
        std::unordered_set<GameObject*> m_unhiddenLayoutObjects;
        std::unordered_set<GameObject*> m_invisibleLayoutObjects;
    };

    void syncStartPosSwitcher(float dt = 0.0f) {
        if (!m_fields->m_startPosSwitcher && m_uiLayer) {
            m_fields->m_startPosSwitcher = static_cast<AxisStartPosSwitcherNode*>(
                m_uiLayer->getChildByID("axis-startpos-switcher")
            );
        }
        if (m_fields->m_startPosSwitcher) {
            m_fields->m_startPosSwitcher->syncState(dt);
        }
    }

    void applyForcePlatformer(bool active) {
        bool levelPlat = (m_levelSettings && m_levelSettings->m_platformerMode);
        bool shouldPlat = active || levelPlat;
        if (m_player1) m_player1->togglePlatformerMode(shouldPlat);
        if (m_player2) m_player2->togglePlatformerMode(shouldPlat);
        if (m_uiLayer) m_uiLayer->togglePlatformerMode(shouldPlat);
        m_fields->m_wasForcePlatformer = active;
    }

    static GameObject* findClosestPortalBefore(std::vector<GameObject*> const& portals, float targetX) {
        GameObject* closest = nullptr;
        for (auto* obj : portals) {
            if (!obj) continue;
            if (obj->getPositionX() - 10.0f > targetX) break;
            closest = obj;
        }
        return closest;
    }

    void applySmartStartPos(StartPosObject* sp) {
        if (!sp || !sp->m_startSettings || !m_levelSettings) return;
        auto& cfg = Config::get();
        auto* dst = sp->m_startSettings;
        auto* lvl = m_levelSettings;
        float x = sp->getPositionX();

        dst->m_startDual = lvl->m_startDual;
        if (auto* dualObj = findClosestPortalBefore(s_dualPortals, x)) {
            dst->m_startDual = (dualObj->m_objectID == 286);
        }

        if (cfg.getBool("level.smart_startpos.gamemode", true)) {
            dst->m_startMode = lvl->m_startMode;
            if (auto* gmObj = findClosestPortalBefore(s_gamemodePortals, x)) {
                switch (gmObj->m_objectID) {
                    case 12:   dst->m_startMode = 0; break; // Cube
                    case 13:   dst->m_startMode = 1; break; // Ship
                    case 47:   dst->m_startMode = 2; break; // Ball
                    case 111:  dst->m_startMode = 3; break; // UFO
                    case 660:  dst->m_startMode = 4; break; // Wave
                    case 745:  dst->m_startMode = 5; break; // Robot
                    case 1331: dst->m_startMode = 6; break; // Spider
                    case 1933: dst->m_startMode = 7; break; // Swing
                }
            }
        }

        if (cfg.getBool("level.smart_startpos.size", true)) {
            dst->m_startMini = lvl->m_startMini;
            if (auto* szObj = findClosestPortalBefore(s_sizePortals, x)) {
                dst->m_startMini = (szObj->m_objectID == 101);
            }
        }

        if (cfg.getBool("level.smart_startpos.speed", true)) {
            dst->m_startSpeed = lvl->m_startSpeed;
            if (auto* spdObj = findClosestPortalBefore(s_speedPortals, x)) {
                switch (spdObj->m_objectID) {
                    case 200:  dst->m_startSpeed = Speed::Slow; break;
                    case 201:  dst->m_startSpeed = Speed::Normal; break;
                    case 202:  dst->m_startSpeed = Speed::Fast; break;
                    case 203:  dst->m_startSpeed = Speed::Faster; break;
                    case 1334: dst->m_startSpeed = Speed::Fastest; break;
                }
            }
        }

        if (cfg.getBool("level.smart_startpos.mirror", true)) {
            dst->m_mirrorMode = lvl->m_mirrorMode;
            if (auto* mirObj = findClosestPortalBefore(s_mirrorPortals, x)) {
                dst->m_mirrorMode = (mirObj->m_objectID == 45);
            }
        }
    }

    void applyLayoutToObject(GameObject* obj, bool colorObjs, cocos2d::ccColor3B objCol) {
        if (!obj) return;
        if (obj->m_objectType == GameObjectType::Modifier && !isSpeedPortalId(obj->m_objectID)) return;

        if (isLayoutDecoration(obj)) {
            obj->m_isHide = true;
            obj->setVisible(false);
            if (obj->m_glowSprite) obj->m_glowSprite->setVisible(false);
            if (obj->m_particle) obj->m_particle->setVisible(false);
            return;
        }
        if (obj->m_isGroupDisabled || obj->m_isGroupDisabledTemp) return;

        if (obj->m_isHide) {
            m_fields->m_unhiddenLayoutObjects.insert(obj);
            obj->m_isHide = false;
            if (!obj->m_isActivated) {
                obj->activateObject();
            }
        }
        if (obj->m_isInvisible) {
            m_fields->m_invisibleLayoutObjects.insert(obj);
            obj->m_isInvisible = false;
        }

        stripObjectColorForLayout(obj);
        obj->m_areaOpacityRelated = 255;
        obj->m_areaOpacityValue = 1.0f;
        obj->m_opacityMod = 1.0f;
        obj->m_opacityMod2 = 1.0f;
        obj->setVisible(true);
        if (obj->m_glowSprite) obj->m_glowSprite->setVisible(false);
        if (colorObjs) {
            obj->setOpacity(255);
            if (objCol.r != 255 || objCol.g != 255 || objCol.b != 255) {
                obj->setObjectColor(objCol);
                obj->setChildColor(objCol);
                if (obj->m_colorSprite) {
                    obj->m_colorSprite->setVisible(true);
                    obj->m_colorSprite->setOpacity(255);
                    obj->m_colorSprite->setColor(objCol);
                }
            }
        }
    }

    void applyShowLayoutColors() {
        auto& cfg = Config::get();
        if (!cfg.fast().showLayout) {
            if (m_fields->m_layoutBgLayer) {
                m_fields->m_layoutBgLayer->setVisible(false);
            }
            if (m_background) {
                m_background->setVisible(true);
            }
            return;
        }

        this->toggleGlitter(false);

        if (cfg.getBool("level.show_layout.bg", true)) {
            auto bgCol = toCCColor3B(cfg.getColor("level.show_layout.bg_color", {0.16f, 0.16f, 0.24f, 1.0f}));
            if (m_fields->m_layoutBgLayer) {
                m_fields->m_layoutBgLayer->setVisible(false);
            }
            if (m_background) {
                m_background->setVisible(true);
                m_background->setOpacity(255);
                m_background->setColor(bgCol);
            }
        }

        if (cfg.getBool("level.show_layout.ground", true)) {
            auto gCol = toCCColor3B(cfg.getColor("level.show_layout.ground_color", {0.10f, 0.10f, 0.16f, 1.0f}));
            if (m_groundLayer) {
                m_groundLayer->updateGround01Color(gCol);
                m_groundLayer->updateGround02Color(gCol);
                if (m_groundLayer->m_ground1Sprite) m_groundLayer->m_ground1Sprite->setOpacity(255);
                if (m_groundLayer->m_ground2Sprite) m_groundLayer->m_ground2Sprite->setOpacity(255);
                if (m_groundLayer->m_lineSprite) m_groundLayer->m_lineSprite->setColor({255, 255, 255});
            }
            if (m_groundLayer2) {
                m_groundLayer2->updateGround01Color(gCol);
                m_groundLayer2->updateGround02Color(gCol);
                if (m_groundLayer2->m_ground1Sprite) m_groundLayer2->m_ground1Sprite->setOpacity(255);
                if (m_groundLayer2->m_ground2Sprite) m_groundLayer2->m_ground2Sprite->setOpacity(255);
                if (m_groundLayer2->m_lineSprite) m_groundLayer2->m_lineSprite->setColor({255, 255, 255});
            }
        }

        if (cfg.getBool("level.show_layout.mg", true) && m_middleground) {
            auto mgCol = toCCColor3B(cfg.getColor("level.show_layout.mg_color", {0.13f, 0.13f, 0.20f, 1.0f}));
#ifndef GEODE_IS_WINDOWS
            m_middleground->updateGroundColor(mgCol, true);
            m_middleground->updateGroundColor(mgCol, false);
#endif
            if (m_middleground->m_ground1Sprite) m_middleground->m_ground1Sprite->setColor(mgCol);
            if (m_middleground->m_ground2Sprite) m_middleground->m_ground2Sprite->setColor(mgCol);
            auto colorBatch = [&](CCSpriteBatchNode* batch) {
                if (!batch || !batch->getChildren()) return;
                for (unsigned int i = 0; i < batch->getChildren()->count(); ++i) {
                    if (auto* spr = typeinfo_cast<CCRGBAProtocol*>(batch->getChildren()->objectAtIndex(i))) {
                        spr->setColor(mgCol);
                    }
                }
            };
            colorBatch(m_middleground->m_mg1BatchNode);
            colorBatch(m_middleground->m_mg2BatchNode);
        }
    }

    void applyShowLayout(bool active) {
        applyShowLayoutColors();
        if (!active) {
            for (auto* obj : m_fields->m_unhiddenLayoutObjects) {
                if (obj) {
                    obj->m_isHide = true;
                    obj->setVisible(false);
                }
            }
            m_fields->m_unhiddenLayoutObjects.clear();
            for (auto* obj : m_fields->m_invisibleLayoutObjects) {
                if (obj) {
                    obj->m_isInvisible = true;
                }
            }
            m_fields->m_invisibleLayoutObjects.clear();
            if (m_effectManager) {
                m_effectManager->updateColorEffects(0.0f);
            }
            return;
        }

        auto& cfg = Config::get();
        bool colorObjs = cfg.getBool("level.show_layout.obj", true);
        auto objCol = toCCColor3B(cfg.getColor("level.show_layout.obj_color", {1.0f, 1.0f, 1.0f, 1.0f}));

        // Handle live toggle ON after level was already loaded
        if (!m_fields->m_wasShowLayout && m_objects) {
            for (unsigned int i = 0; i < m_objects->count(); ++i) {
                if (auto* obj = static_cast<GameObject*>(m_objects->objectAtIndex(i))) {
                    applyLayoutToObject(obj, colorObjs, objCol);
                }
            }
        }

        bool customObjColor = colorObjs && (objCol.r != 255 || objCol.g != 255 || objCol.b != 255);
        int activeCount = std::min(m_activeObjectsCount, static_cast<int>(m_activeObjects.size()));
        for (int i = 0; i < activeCount; ++i) {
            auto* obj = m_activeObjects[i];
            if (!obj) continue;
            if (isLayoutDecoration(obj)) {
                obj->m_isHide = true;
                obj->setVisible(false);
                if (obj->m_glowSprite) obj->m_glowSprite->setVisible(false);
            } else if (customObjColor && !(obj->m_isGroupDisabled || obj->m_isGroupDisabledTemp)) {
                obj->setObjectColor(objCol);
                obj->setChildColor(objCol);
                if (obj->m_colorSprite) obj->m_colorSprite->setColor(objCol);
            }
        }
    }

    void updateInvisibleBlock(GameObject* object, float rightFadeBound, float leftFadeBound, float rightFadeWidth, float leftFadeWidth, cocos2d::ccColor3B const& lbgColor) {
        if (Config::get().fast().showLayout && object) {
            object->m_areaOpacityRelated = 255;
            object->setOpacity(255);
            return;
        }
        PlayLayer::updateInvisibleBlock(object, rightFadeBound, leftFadeBound, rightFadeWidth, leftFadeWidth, lbgColor);
    }

    void updatePlayHitboxNode() {
        auto const& fast = Config::get().fast();
        bool robtopHitboxes = m_isPracticeMode && GameManager::sharedState()->getGameVariable("0166");
        bool deathHitboxesActive = fast.showHitboxesOnDeath &&
            (s_runtime.isDead || (fast.showHitboxesOnDeathNoclip && s_runtime.noclipCollidingNow));
        bool showHitboxes = fast.showHitboxes || deathHitboxesActive;
        bool drawTrail = (fast.showHitboxesTrail && (!fast.showHitboxesTrailRequireHB || showHitboxes || robtopHitboxes)) ||
                         (deathHitboxesActive && fast.showHitboxesOnDeathTrail);

        if (m_debugDrawNode) {
            if (showHitboxes) {
                m_debugDrawNode->setVisible(false);
            } else {
                m_debugDrawNode->setVisible(robtopHitboxes);
            }
        }

        renderAxisHitboxesAndTrail(
            this,
            m_fields->m_hitboxNode,
            showHitboxes,
            drawTrail,
            deathHitboxesActive,
            fast,
            true
        );
    }

    void updateVisibility(float dt) {
        PlayLayer::updateVisibility(dt);
        bool active = Config::get().fast().showLayout;
        if (active || m_fields->m_wasShowLayout) {
            applyShowLayout(active);
            m_fields->m_wasShowLayout = active;
        }
        if (m_isPaused) {
            updatePlayHitboxNode();
        }
        if (!Config::get().fast().showTrajectory && m_fields->m_trajDrawNode) {
            m_fields->m_trajDrawNode->clear();
            m_fields->m_trajDrawNode->setVisible(false);
        }
    }

    bool init(GJGameLevel* level, bool dontCreateObjects) {
        s_runtime.noclipDeaths = 0;
        s_runtime.noclipFrames = 0;
        s_runtime.totalFrames = 0;
        s_resetTickClock = true;
        s_syncTickClock = false;
        s_runtime.noclipAccuracy = 100.0f;
        s_runtime.wouldDieThisTick = false;
        s_runtime.wasCollidingLastTick = false;
        s_runtime.noclipCollidingNow = false;
        s_runtime.hasNoclipDied = false;
        s_simPlayerPtr1 = nullptr;
        s_simPlayerPtr2 = nullptr;
        s_trajectorySimulating = false;
        s_trajectoryDead = false;
        s_runtime.currentRunStart = 0.0f;
        s_runtime.bestRunStart = 0.0f;
        s_runtime.bestRunEnd = 0.0f;
        s_runtime.totalClicks = 0;
        s_runtime.maxCPS = 0;
        s_runtime.isDead = false;
        s_runtime.trippedSafeMode = isSafeModeEnforced();
        s_runtime.replayPlaybackCursor = 0;

        s_startPositions.clear();
        s_currentStartPosIndex = -1;
        s_pendingStartPosSwitch = false;
        s_playerTrail1.clear();
        s_playerTrail2.clear();
        s_checkpointFrames.clear();
        s_gamemodePortals.clear();
        s_speedPortals.clear();
        s_sizePortals.clear();
        s_dualPortals.clear();
        s_mirrorPortals.clear();
        s_lastEditedTrigger = nullptr;
        s_lastDeathObject = nullptr;

        if (auto* gsm = GameStatsManager::sharedState()) {
            m_fields->m_savedJumps = gsm->getStat("1");
            m_fields->m_savedAttempts = gsm->getStat("2");
        }
        m_fields->m_hasRespawnedWithCheckpoint = false;
        m_fields->m_instantCompleteDone = false;
        m_fields->m_completedRun = false;
        m_fields->m_wasShowLayout = false;
        m_fields->m_wasForcePlatformer = false;
        m_fields->m_unhiddenLayoutObjects.clear();
        m_fields->m_invisibleLayoutObjects.clear();

        if (Config::get().isFlaggedCheatActive()) {
            Config::get().markAttemptCheated();
        }

        if (!PlayLayer::init(level, dontCreateObjects)) {
            return false;
        }

        if (Config::get().fast().forcePlatformer) {
            applyForcePlatformer(true);
        }

        frame_counter::onPlayLayerInit(this);

        return true;
    }

    void addObject(GameObject* obj) {
        auto& cfg = Config::get();
        auto const& fast = cfg.fast();

        if (obj && fast.showTriggers) {
            bool isTrigger = (obj->m_objectType == GameObjectType::Modifier);
            bool skipId = (obj->m_objectID == 3613 || obj->m_objectID == 3662 || obj->m_objectID == 2063);
            if (isTrigger && !skipId) {
                auto* eff = typeinfo_cast<EffectGameObject*>(obj);
                if (!eff || !eff->m_isTouchTriggered) {
                    s_lastEditedTrigger = obj;
                    s_originalSectionIndex = obj->m_outerSectionIndex;
                }
            }
        }

        // Show Layout (EclipseMenu / GDH / Scarlet Utils approach):
        // Filter out visual/alpha/color/pulse/gradient/shader/fade triggers and
        // strip color channels & Hide flags BEFORE PlayLayer::addObject builds batch nodes!
        bool layoutIsDeco = false;
        if (obj && fast.showLayout) {
            if (kLayoutFilterIDs.contains(obj->m_objectID)) {
                obj->m_isHide = true;
                return;
            }
            layoutIsDeco = isLayoutDecoration(obj);
            stripObjectColorForLayout(obj);
            obj->m_isHide = layoutIsDeco;
            if (!layoutIsDeco) {
                obj->m_isInvisible = false;
                obj->setOpacity(255);
            }
        }

        PlayLayer::addObject(obj);
        if (!obj) return;

        // Collect StartPos & portal objects for StartPos Switcher and Smart StartPos
        switch (obj->m_objectID) {
            case 31:
                if (auto* sp = typeinfo_cast<StartPosObject*>(obj)) {
                    s_startPositions.push_back(sp);
                }
                break;
            case 12: case 13: case 47: case 111: case 660: case 745: case 1331: case 1933:
                s_gamemodePortals.push_back(obj);
                break;
            case 45: case 46:
                s_mirrorPortals.push_back(obj);
                break;
            case 99: case 101:
                s_sizePortals.push_back(obj);
                break;
            case 286: case 287:
                s_dualPortals.push_back(obj);
                break;
            case 200: case 201: case 202: case 203: case 1334:
                s_speedPortals.push_back(obj);
                break;
            default:
                break;
        }

        if (fast.showLayout) {
            obj->m_isHide = layoutIsDeco;
            if (layoutIsDeco) {
                obj->setVisible(false);
                if (obj->m_glowSprite) obj->m_glowSprite->setVisible(false);
            } else {
                obj->setOpacity(255);
                if (cfg.getBool("level.show_layout.obj", true)) {
                    auto objCol = toCCColor3B(cfg.getColor("level.show_layout.obj_color", {1.0f, 1.0f, 1.0f, 1.0f}));
                    if (objCol.r != 255 || objCol.g != 255 || objCol.b != 255) {
                        obj->setObjectColor(objCol);
                        obj->setChildColor(objCol);
                        if (obj->m_colorSprite) obj->m_colorSprite->setColor(objCol);
                    }
                }
            }
        }
    }

    void createObjectsFromSetupFinished() {
        PlayLayer::createObjectsFromSetupFinished();

        auto sortByX = [](GameObject* a, GameObject* b) {
            return a->getPositionX() < b->getPositionX();
        };
        std::sort(s_startPositions.begin(), s_startPositions.end(), sortByX);
        std::sort(s_gamemodePortals.begin(), s_gamemodePortals.end(), sortByX);
        std::sort(s_speedPortals.begin(), s_speedPortals.end(), sortByX);
        std::sort(s_sizePortals.begin(), s_sizePortals.end(), sortByX);
        std::sort(s_dualPortals.begin(), s_dualPortals.end(), sortByX);
        std::sort(s_mirrorPortals.begin(), s_mirrorPortals.end(), sortByX);

        s_currentStartPosIndex = -1;
        if (m_startPosObject) {
            auto it = std::find(s_startPositions.begin(), s_startPositions.end(), m_startPosObject);
            if (it != s_startPositions.end()) {
                s_currentStartPosIndex = static_cast<int>(std::distance(s_startPositions.begin(), it));
            }
        }

        if (!s_startPositions.empty() && m_uiLayer) {
            if (auto* switcher = AxisStartPosSwitcherNode::create(this)) {
                switcher->setID("axis-startpos-switcher");
                m_uiLayer->addChild(switcher, 1000);
                m_fields->m_startPosSwitcher = switcher;
            }
        }

        if (Config::get().getBool("level.smart_startpos", false)) {
            for (auto* sp : s_startPositions) {
                applySmartStartPos(sp);
            }
        }

        bool layoutActive = Config::get().fast().showLayout;
        m_fields->m_wasShowLayout = layoutActive;
        if (layoutActive) {
            applyShowLayout(true);
        }
    }

    void storeCheckpoint(CheckpointObject* checkpoint) {
        if (checkpoint) {
            s_checkpointFrames[checkpoint] = s_runtime.totalFrames;
        }
        if (Config::get().getBool("level.checkpoint_limit_bypass", false) && checkpoint && m_checkpointArray) {
            m_checkpointArray->addObject(checkpoint);
            if (checkpoint->m_physicalCheckpointObject) {
                PlayLayer::addToSection(checkpoint->m_physicalCheckpointObject);
            }
            return;
        }
        PlayLayer::storeCheckpoint(checkpoint);
    }

    void loadFromCheckpoint(CheckpointObject* cp) {
        m_fields->m_hasRespawnedWithCheckpoint = true;
        int cpFrame = -1;
        if (cp) {
            auto it = s_checkpointFrames.find(cp);
            if (it != s_checkpointFrames.end()) {
                cpFrame = it->second;
            }
        }
        PlayLayer::loadFromCheckpoint(cp);
        if (cpFrame >= 0) {
            s_runtime.totalFrames = cpFrame;
            s_syncTickClock = true;
            int rState = Config::get().fast().replayState;
            if (rState == 1) {
                auto& evs = s_runtime.replayEvents;
                evs.erase(
                    std::remove_if(evs.begin(), evs.end(), [cpFrame](ReplayInputEvent const& e) {
                        return e.frame > cpFrame;
                    }),
                    evs.end()
                );
            } else if (rState == 2) {
                s_runtime.replayPlaybackCursor = 0;
                while (s_runtime.replayPlaybackCursor < s_runtime.replayEvents.size() &&
                       s_runtime.replayEvents[s_runtime.replayPlaybackCursor].frame <= cpFrame) {
                    s_runtime.replayPlaybackCursor++;
                }
            }
        }
    }

    void onQuit() {
        auto& cfg = Config::get();
        if (cfg.fast().replayState == 1 && !s_runtime.replayEvents.empty()) {
            saveCurrentReplay(false);
        }
        cfg.resetAttemptCheated();
        s_runtime.hasNoclipDied = false;
        s_runtime.trippedSafeMode = false;
        m_fields->m_unhiddenLayoutObjects.clear();
        m_fields->m_invisibleLayoutObjects.clear();
        s_startPositions.clear();
        s_currentStartPosIndex = -1;
        s_pendingStartPosSwitch = false;
        s_playerTrail1.clear();
        s_playerTrail2.clear();
        if (m_fields->m_hitboxNode) {
            m_fields->m_hitboxNode->clear();
            m_fields->m_hitboxNode = nullptr;
        }
        if (m_fields->m_trajDrawNode) {
            m_fields->m_trajDrawNode->clear();
            m_fields->m_trajDrawNode = nullptr;
        }
        m_fields->m_trajSimPlayer1 = nullptr;
        m_fields->m_trajSimPlayer2 = nullptr;
        s_simPlayerPtr1 = nullptr;
        s_simPlayerPtr2 = nullptr;
        s_trajectorySimulating = false;
        s_trajectoryDead = false;
        m_fields->m_startPosSwitcher = nullptr;
        s_cbfStepInputs.clear();
        s_cbfMidStep = false;
        s_cbfP1Split = false;
        s_cbfP2Split = false;
        s_cbfP2Handled = false;
        s_checkpointFrames.clear();
        s_gamemodePortals.clear();
        s_speedPortals.clear();
        s_sizePortals.clear();
        s_dualPortals.clear();
        s_mirrorPortals.clear();
        s_lastEditedTrigger = nullptr;
        frame_counter::onPlayLayerQuit(this);
        PlayLayer::onQuit();
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        if (frame_counter::isShadowSimulating() && frame_counter::isShadowSimPlayer(player)) {
            if (object == m_anticheatSpike) {
                return;
            }
            frame_counter::onShadowPlayerDestroyed(player, object);
            return;
        }
        if (frame_counter::isBaselineStepping()) {
            if (object == m_anticheatSpike) {
                return;
            }
            frame_counter::onBaselinePlayerDestroyed(player, object);
            if (player) {
                player->m_isDead = true;
            }
            return;
        }
        if (frame_counter::isAnalyzing()) {
            return;
        }
        if (s_trajectorySimulating && isTrajectorySimPlayer(player)) {
            if (player) player->m_isDead = true;
            s_trajectoryDead = true;
            return;
        }

        // Always allow GD's internal anticheat test spike during PlayLayer::init
        if (object == m_anticheatSpike) {
            PlayLayer::destroyPlayer(player, object);
            return;
        }

        auto& cfg = Config::get();
        auto const& fast = cfg.fast();
        if (cfg.isFlaggedCheatActive()) {
            cfg.markAttemptCheated();
        }
        s_runtime.trippedSafeMode = isSafeModeEnforced();

        // No Collision
        if (cfg.getBool("level.no_collision", false)) {
            if (!object) return;
            auto t = object->m_objectType;
            if ((t == GameObjectType::Hazard || t == GameObjectType::AnimatedHazard) && cfg.getBool("level.no_collision.hazards", true)) return;
            if (t == GameObjectType::Slope && cfg.getBool("level.no_collision.slopes", false)) return;
            if (t == GameObjectType::Solid && cfg.getBool("level.no_collision.solids", false)) return;
            if (cfg.getBool("level.no_collision.specials", false)) return;
        }

        // Noclip (delegates per-tick death/accuracy counting to processCommands)
        if (fast.noclip && !s_bypassNoclipKill) {
            bool isP1 = (player == m_player1);
            bool isP2 = (player == m_player2);
            bool allowNoclip = (isP1 && fast.noclipP1) || (isP2 && fast.noclipP2) || (!isP1 && !isP2);

            if (allowNoclip) {
                if (object) s_lastDeathObject = object;
                s_runtime.wouldDieThisTick = true;
                s_runtime.noclipCollidingNow = true;
                s_runtime.hasNoclipDied = true;
                if (cfg.isFlaggedCheatActive()) {
                    cfg.markAttemptCheated();
                }
                s_runtime.trippedSafeMode = isSafeModeEnforced();
                return;
            }
        }

        s_lastDeathObject = object;
        s_runtime.isDead = true;
        if (frame_counter::isLiveSyncAnalyzing()) {
            frame_counter::onLiveAnalysisPlayerDestroyed(this, player, object, s_runtime.totalFrames);
        }
        float curPct = this->getCurrentPercent();
        if ((curPct - s_runtime.currentRunStart) > (s_runtime.bestRunEnd - s_runtime.bestRunStart)) {
            s_runtime.bestRunStart = s_runtime.currentRunStart;
            s_runtime.bestRunEnd = curPct;
        }

        // Safe Mode: protect new bests & freeze jumps/attempts stats on death
        bool safeActive = isSafeModeEnforced();
        bool origTestMode = m_isTestMode;
        if (safeActive) {
            m_isTestMode = true;
            if (auto* gsm = GameStatsManager::sharedState()) {
                gsm->setStat("1", m_fields->m_savedJumps);
                gsm->setStat("2", m_fields->m_savedAttempts);
            }
        }

        PlayLayer::destroyPlayer(player, object);

        if (safeActive) {
            m_isTestMode = origTestMode;
        }

        // Respawn Time (ms) with Ignore Speedhack support
        if (cfg.getBool("level.respawn_time", false)) {
            int ms = std::clamp(cfg.getInt("level.respawn_time.ms", 500), 0, 10000);
            float delay = static_cast<float>(ms) / 1000.0f;
            if (cfg.getBool("level.respawn_time.ignore_speedhack", false) &&
                fast.speedhackEnabled && fast.speedhackSpeed > 0.01f &&
                !fast.speedhackGameplayOnly) {
                delay *= fast.speedhackSpeed;
            }
            if (auto* respawnSeq = this->getActionByTag(0x10)) {
                this->stopAction(respawnSeq);
                auto* newSeq = cocos2d::CCSequence::create(
                    cocos2d::CCDelayTime::create(delay),
                    cocos2d::CCCallFunc::create(this, callfunc_selector(PlayLayer::delayedResetLevel)),
                    nullptr
                );
                newSeq->setTag(0x10);
                this->runAction(newSeq);
            }
        }
    }

    void playGravityEffect(bool flip) {
        if (isTrajectorySimulating() || frame_counter::isBaselineStepping() || frame_counter::isShadowSimulating()) {
            return;
        }
        PlayLayer::playGravityEffect(flip);
    }

    void spawnCircle() {
        if (isTrajectorySimulating() || frame_counter::isBaselineStepping() || frame_counter::isShadowSimulating()) {
            return;
        }
        PlayLayer::spawnCircle();
    }

    void playEndAnimationToPos(cocos2d::CCPoint position) {
        if (frame_counter::isShadowSimulating()) {
            return;
        }
        if (frame_counter::isBaselineStepping()) {
            frame_counter::onBaselineReachedEnd();
            return;
        }
        if (frame_counter::isLiveSyncAnalyzing()) {
            frame_counter::onLiveAnalysisReachedEnd(this);
            return;
        }
        if (s_trajectorySimulating) {
            s_trajectoryDead = true;
            return;
        }
        PlayLayer::playEndAnimationToPos(position);
    }

    void playPlatformerEndAnimationToPos(cocos2d::CCPoint position, bool instant) {
        if (frame_counter::isShadowSimulating()) {
            return;
        }
        if (frame_counter::isBaselineStepping()) {
            frame_counter::onBaselineReachedEnd();
            return;
        }
        if (frame_counter::isLiveSyncAnalyzing()) {
            frame_counter::onLiveAnalysisReachedEnd(this);
            return;
        }
        if (s_trajectorySimulating) {
            s_trajectoryDead = true;
            return;
        }
        PlayLayer::playPlatformerEndAnimationToPos(position, instant);
    }

    void pauseGame(bool p0) {
        frame_counter::setPaused(true);
        // Release active holds cleanly when pausing during macro recording (xdBot style)
        if (Config::get().fast().replayState == 1 && !s_runtime.isReplayingInput) {
            auto releaseForPlayer = [&](PlayerObject* p, bool isP1) {
                if (!p) return;
                bool plat = (m_levelSettings && m_levelSettings->m_platformerMode) || Config::get().fast().forcePlatformer;
                for (int btn = 1; btn <= 3; ++btn) {
                    if (btn > 1 && !plat) continue;
                    auto it = p->m_holdingButtons.find(btn);
                    if (it != p->m_holdingButtons.end() && it->second) {
                        this->handleButton(false, btn, isP1);
                    }
                }
            };
            releaseForPlayer(m_player1, true);
            if (m_levelSettings && (m_levelSettings->m_twoPlayerMode || m_gameState.m_isDualMode)) {
                releaseForPlayer(m_player2, false);
            }
            if (!s_runtime.replayEvents.empty()) {
                saveCurrentReplay(false);
            }
        }

        if (Config::get().getBool("level.pause_during_complete", false)) {
            bool orig = m_levelEndAnimationStarted;
            m_levelEndAnimationStarted = false;
            PlayLayer::pauseGame(p0);
            m_levelEndAnimationStarted = orig;
            return;
        }
        PlayLayer::pauseGame(p0);
    }

    void togglePracticeMode(bool practiceMode) {
        PlayLayer::togglePracticeMode(practiceMode);
        syncStartPosSwitcher(0.0f);
    }

    void postUpdate(float dt) {
        if (frame_counter::isBaselineStepping() || frame_counter::isShadowSimulating()) {
            PlayLayer::postUpdate(dt);
            return;
        }
        if (isPhysicsTpsHiddenSubstep()) {
            return;
        }
        if (float rdt = getPhysicsTpsRealDelta(); rdt > 0.0f) {
            dt = rdt;
        }
        PlayLayer::postUpdate(dt);

        auto& cfg = Config::get();
        auto const& fast = cfg.fast();

        if (cfg.isFlaggedCheatActive()) {
            cfg.markAttemptCheated();
        }
        s_runtime.trippedSafeMode = isSafeModeEnforced();

        syncStartPosSwitcher(dt);

        if (fast.forcePlatformer != m_fields->m_wasForcePlatformer) {
            applyForcePlatformer(fast.forcePlatformer);
        }

        // Keep Show Layout colors stable against color triggers and handle live toggle
        if (fast.showLayout || m_fields->m_wasShowLayout) {
            applyShowLayout(fast.showLayout);
            m_fields->m_wasShowLayout = fast.showLayout;
        }

        // Player Z-Order (Player on Top / Player 1 on Top)
        if (cfg.getBool("cosmetic.player_on_top", false)) {
            if (m_player1) m_player1->setZOrder(999);
            if (m_player2) m_player2->setZOrder(998);
        } else if (cfg.getBool("cosmetic.player_1_on_top", false)) {
            if (m_player1 && m_player2) {
                m_player1->setZOrder(std::max(m_player1->getZOrder(), m_player2->getZOrder() + 1));
            }
        }

        // Noclip Tint Overlay
        if (fast.noclip && fast.noclipTint && m_uiLayer && !m_hasCompletedLevel) {
            if (!m_fields->m_noclipTintLayer) {
                auto col = toCCColor3B(fast.noclipTintColor);
                auto* tint = CCLayerColor::create({col.r, col.g, col.b, 0});
                tint->setID("axis-noclip-tint");
                m_uiLayer->addChild(tint, 900);
                m_fields->m_noclipTintLayer = tint;
            }
            if (s_runtime.noclipCollidingNow) {
                m_fields->m_noclipTintAlpha = std::min(1.0f, m_fields->m_noclipTintAlpha + std::max(0.25f, dt * 12.0f));
            } else {
                m_fields->m_noclipTintAlpha = std::max(0.0f, m_fields->m_noclipTintAlpha - dt * 5.0f);
            }
            auto col = toCCColor3B(fast.noclipTintColor);
            m_fields->m_noclipTintLayer->setColor(col);
            float maxOp = std::clamp(fast.noclipTintColor[3], 0.05f, 1.0f) * 95.0f;
            m_fields->m_noclipTintLayer->setOpacity(static_cast<GLubyte>(m_fields->m_noclipTintAlpha * maxOp));
        } else if (m_fields->m_noclipTintLayer) {
            m_fields->m_noclipTintLayer->setOpacity(0);
            m_fields->m_noclipTintAlpha = 0.0f;
        }

        // Update Best Run live (float precision)
        float curPct = this->getCurrentPercent();
        if (!s_runtime.isDead && (curPct - s_runtime.currentRunStart) > (s_runtime.bestRunEnd - s_runtime.bestRunStart)) {
            s_runtime.bestRunStart = s_runtime.currentRunStart;
            s_runtime.bestRunEnd = curPct;
        }

        // Instant Complete (works for both Classic & Platformer)
        if (cfg.getBool("level.instant_complete", false) && !m_hasCompletedLevel && !m_fields->m_instantCompleteDone && m_player1 && m_player1->isRunning()) {
            m_fields->m_instantCompleteDone = true;
            if (m_isPlatformer) {
                this->playPlatformerEndAnimationToPos({0.0f, 105.0f}, true);
            } else {
                this->playEndAnimationToPos({2.0f, 2.0f});
            }
        }

        // Auto Kill (null-safe m_level)
        if (cfg.getBool("level.auto_kill", false) && !s_runtime.isDead && m_player1 && m_level) {
            bool shouldKill = false;
            if (!m_level->isPlatformer() &&
                curPct >= cfg.getFloat("level.auto_kill.classic_pct", 99.0f)) {
                shouldKill = true;
            }
            if (m_level->isPlatformer() &&
                m_attemptTime >= static_cast<double>(cfg.getFloat("level.auto_kill.plat_time", 60.0f))) {
                shouldKill = true;
            }
            if (shouldKill) {
                PlayLayer::destroyPlayer(m_player1, nullptr);
            }
        }

        updatePlayHitboxNode();
        renderTrajectoryVisuals(
            this,
            m_fields->m_trajDrawNode,
            m_fields->m_trajSimPlayer1,
            m_fields->m_trajSimPlayer2,
            !m_hasCompletedLevel && !s_runtime.isDead
        );

        // Interface: Hide Attempt Label
        if (cfg.getBool("interface.hide_attempt", false) && m_attemptLabel) {
            m_attemptLabel->setVisible(false);
        }

        if (!frame_counter::isAnalyzing()) {
            frame_counter::updateVisuals(this, dt);
        }
    }

    void resetLevel() {
        if (frame_counter::isBaselineStepping()) {
            s_cbfStepInputs.clear();
            s_cbfMidStep = false;
            s_cbfP1Split = false;
            s_cbfP2Split = false;
            s_cbfP2Handled = false;
            int prevAttempts = m_level ? m_level->m_attempts.value() : 0;
            PlayLayer::resetLevel();
            if (m_level) m_level->m_attempts = prevAttempts;
            return;
        }
        auto& cfg = Config::get();

        // Pending StartPos Switch (Switch After Death)
        if (s_pendingStartPosSwitch) {
            int targetIdx = s_pendingStartPosIndex;
            s_pendingStartPosSwitch = false;
            applyStartPosImmediate(this, targetIdx);
            return;
        }

        if (s_runtime.continueAfterPlayback) {
            // Re-arm playback of the loaded portion on restart so user resumes recording when it finishes
            s_runtime.replayPlaybackCursor = 0;
            cfg.setInt("replay.state", 2);
            cfg.markDirty();
        } else if (m_fields->m_completedRun) {
            m_fields->m_completedRun = false;
        } else {
            // Silent auto-save before resetting a recording run from 0%
            if (cfg.fast().replayState == 1 && !s_runtime.replayEvents.empty()) {
                saveCurrentReplay(false);
            }
            if (cfg.fast().replayState == 1 && (!m_checkpointArray || m_checkpointArray->count() == 0)) {
                s_runtime.replayEvents.clear();
                s_runtime.replayDirty = false;
                s_checkpointFrames.clear();
            }
        }

        // Smart StartPos refresh
        if (cfg.getBool("level.smart_startpos", false)) {
            for (auto* sp : s_startPositions) {
                applySmartStartPos(sp);
            }
        }

        // Safe Mode: freeze attempt increment on level
        if (isSafeModeEnforced() && m_level) {
            int curAtt = m_level->m_attempts.value();
            if (curAtt > 0) m_level->m_attempts = curAtt - 1;
        }

        s_lastDeathObject = nullptr;
        s_runtime.hasNoclipDied = false;
        cfg.resetAttemptCheated();
        if (cfg.isFlaggedCheatActive()) {
            cfg.markAttemptCheated();
        }

        s_runtime.noclipDeaths = 0;
        s_runtime.noclipFrames = 0;
        s_runtime.totalFrames = 0;
        s_resetTickClock = true;
        s_syncTickClock = false;
        s_runtime.noclipAccuracy = 100.0f;
        s_runtime.wouldDieThisTick = false;
        s_runtime.wasCollidingLastTick = false;
        s_runtime.noclipCollidingNow = false;
        s_runtime.isDead = false;
        s_runtime.isHoldingClick = false;
        s_runtime.replayPlaybackCursor = 0;
        s_runtime.trippedSafeMode = isSafeModeEnforced();

        m_fields->m_hasRespawnedWithCheckpoint = false;
        m_fields->m_instantCompleteDone = false;
        s_playerTrail1.clear();
        s_playerTrail2.clear();
        if (m_fields->m_hitboxNode) {
            m_fields->m_hitboxNode->clear();
            m_fields->m_hitboxNode->setVisible(false);
        }
        if (m_fields->m_trajDrawNode) {
            m_fields->m_trajDrawNode->clear();
        }
        s_cbfStepInputs.clear();
        s_cbfMidStep = false;
        s_cbfP1Split = false;
        s_cbfP2Split = false;
        s_cbfP2Handled = false;

        if (m_fields->m_noclipTintLayer) {
            m_fields->m_noclipTintLayer->setOpacity(0);
            m_fields->m_noclipTintAlpha = 0.0f;
        }

        bool wantPlat = cfg.fast().forcePlatformer || (m_levelSettings && m_levelSettings->m_platformerMode);
        if (wantPlat != m_isPlatformer) {
            this->loadLevelSettings();
        }

        PlayLayer::resetLevel();

        if (cfg.fast().forcePlatformer || m_fields->m_wasForcePlatformer) {
            applyForcePlatformer(cfg.fast().forcePlatformer);
        }

        // StartPos Reset Camera
        if (s_currentStartPosIndex >= 0 && cfg.getBool("cosmetic.startpos_reset_camera", false)) {
            this->resetCamera();
        }

        // Auto Pickup Coins
        if (cfg.getBool("level.auto_pickup_coins", false) && m_objects) {
            int coinIdx = 0;
            for (unsigned int i = 0; i < m_objects->count(); ++i) {
                if (auto* coin = typeinfo_cast<EffectGameObject*>(m_objects->objectAtIndex(i))) {
                    if (coin->m_objectType == GameObjectType::SecretCoin || coin->m_objectType == GameObjectType::UserCoin) {
                        if (cfg.getBool(fmt::format("level.auto_pickup_coins.coin_{}", std::min(2, coinIdx)), true)) {
                            this->pickupItem(coin);
                        }
                        coinIdx++;
                    }
                }
            }
        }

        s_runtime.currentRunStart = this->getCurrentPercent();
        frame_counter::onPlayLayerReset(this);
    }

    void levelComplete() {
        if (frame_counter::isShadowSimulating()) {
            return;
        }
        if (frame_counter::isBaselineStepping()) {
            frame_counter::onBaselineReachedEnd();
            return;
        }
        if (frame_counter::isLiveSyncAnalyzing()) {
            frame_counter::onLiveAnalysisReachedEnd(this);
            return;
        }
        if (s_trajectorySimulating) {
            s_trajectoryDead = true;
            return;
        }
        auto& cfg = Config::get();

        m_fields->m_completedRun = true;
        if (cfg.fast().replayState == 1 && !s_runtime.replayEvents.empty()) {
            saveCurrentReplay(false);
            // Stop recording automatically upon completing the level so inputs remain intact
            cfg.setInt("replay.state", 0);
            cfg.markDirty();
        }
        s_runtime.continueAfterPlayback = false;

        // Accurate 0% Practice Complete (only if never respawned from a checkpoint!)
        if ((cfg.getBool("level.0_practice_complete", false) || cfg.getBool("level.zero_practice_complete", false)) &&
            m_isPracticeMode && !m_fields->m_hasRespawnedWithCheckpoint) {
            m_isPracticeMode = false;
        }

        // Avoid 0-second anti-cheat kick when Instant Complete is used
        if (cfg.getBool("level.instant_complete", false) && m_timePlayed < 1.0) {
            m_timePlayed = 10.0;
            m_attemptTime = 10.0;
        }

        // Safe Mode protection
        if (isSafeModeEnforced()) {
            bool wasTestMode = m_isTestMode;
            m_isTestMode = true;
            PlayLayer::levelComplete();
            m_isTestMode = wasTestMode;

            if (cfg.getBool("cheat_safety.safe_mode_popup", false)) {
                showQuickToast("Safe Mode active: level progress not saved", ToastIcon::Info, 0.85f);
            }
            return;
        }

        PlayLayer::levelComplete();
    }

    void showNewBest(bool newReward, int orbs, int stars, bool demonKey, bool noRetry, bool noTitle) {
        if (frame_counter::isBaselineStepping() ||
            frame_counter::isShadowSimulating() ||
            Config::get().getBool("cosmetic.no_new_best_popup", false) ||
            Config::get().getBool("cosmetic.no_new_best", false) ||
            isSafeModeEnforced()) {
            return;
        }
        PlayLayer::showNewBest(newReward, orbs, stars, demonKey, noRetry, noTitle);
    }
};

// ============================================================================
// LevelEditorLayer: Show Hitboxes, Hitbox Trail & Noclip Tint in Editor
// ============================================================================
class $modify(AxisEditorLayerHook, LevelEditorLayer) {
    struct Fields {
        bool m_axisDebugActive = false;
        cocos2d::CCLayerColor* m_noclipTintLayer = nullptr;
        cocos2d::CCDrawNode* m_hitboxNode = nullptr;
        cocos2d::CCDrawNode* m_trajDrawNode = nullptr;
        PlayerObject* m_trajSimPlayer1 = nullptr;
        PlayerObject* m_trajSimPlayer2 = nullptr;
        float m_noclipTintAlpha = 0.0f;
    };

    bool init(GJGameLevel* level, bool noUI) {
        s_playerTrail1.clear();
        s_playerTrail2.clear();
        s_lastDeathObject = nullptr;
        s_runtime.editorDead = false;
        s_runtime.wouldDieThisTick = false;
        s_runtime.wasCollidingLastTick = false;
        s_runtime.noclipCollidingNow = false;
        s_simPlayerPtr1 = nullptr;
        s_simPlayerPtr2 = nullptr;
        s_trajectorySimulating = false;
        s_trajectoryDead = false;
        return LevelEditorLayer::init(level, noUI);
    }

    void onPlaytest() {
        s_playerTrail1.clear();
        s_playerTrail2.clear();
        s_lastDeathObject = nullptr;
        s_runtime.editorDead = false;
        s_runtime.wouldDieThisTick = false;
        s_runtime.wasCollidingLastTick = false;
        s_runtime.noclipCollidingNow = false;
        if (m_fields->m_hitboxNode) {
            m_fields->m_hitboxNode->clear();
            m_fields->m_hitboxNode->setVisible(false);
        }
        if (m_fields->m_trajDrawNode) {
            m_fields->m_trajDrawNode->clear();
        }
        LevelEditorLayer::onPlaytest();
    }

    void playerTookDamage(PlayerObject* player) {
        if (s_trajectorySimulating && isTrajectorySimPlayer(player)) {
            if (player) player->m_isDead = true;
            s_trajectoryDead = true;
            return;
        }

        auto& cfg = Config::get();
        auto const& fast = cfg.fast();

        if (fast.noclip && !s_bypassNoclipKill) {
            bool isP1 = (player == m_player1);
            bool isP2 = (player == m_player2);
            bool allowNoclip = (isP1 && fast.noclipP1) || (isP2 && fast.noclipP2) || (!isP1 && !isP2);
            if (allowNoclip) {
                s_runtime.wouldDieThisTick = true;
                s_runtime.noclipCollidingNow = true;
                return;
            }
        }
        if (cfg.getBool("level.no_collision", false) && cfg.getBool("level.no_collision.hazards", true)) {
            return;
        }
        LevelEditorLayer::playerTookDamage(player);
        if ((m_player1 && m_player1->m_isDead) || (m_player2 && m_player2->m_isDead) ||
            this->m_playbackMode != PlaybackMode::Playing) {
            s_runtime.editorDead = true;
        }
    }

    void updateEditorHitboxesAndTrail() {
        auto const& fast = Config::get().fast();
        bool isPlaying = (this->m_playbackMode == PlaybackMode::Playing);
        bool editorRobtopHitboxes = GameManager::sharedState()->getGameVariable("0045");
        bool deathHitboxesActive = fast.showHitboxesOnDeath &&
            (s_runtime.editorDead || (isPlaying && fast.showHitboxesOnDeathNoclip && s_runtime.noclipCollidingNow));
        bool showHitboxes = fast.showHitboxes || deathHitboxesActive;
        bool drawTrail = (fast.showHitboxesTrail &&
            (fast.showHitboxesTrailAlwaysEditor || !fast.showHitboxesTrailRequireHB || showHitboxes || editorRobtopHitboxes)) ||
            (deathHitboxesActive && fast.showHitboxesOnDeathTrail);

        if (m_debugDrawNode) {
            if (showHitboxes) {
                m_fields->m_axisDebugActive = true;
                m_debugDrawNode->setVisible(false);
            } else if (m_fields->m_axisDebugActive) {
                m_fields->m_axisDebugActive = false;
                m_debugDrawNode->setVisible(editorRobtopHitboxes);
            }
        }

        renderAxisHitboxesAndTrail(
            this,
            m_fields->m_hitboxNode,
            showHitboxes,
            drawTrail,
            deathHitboxesActive,
            fast,
            isPlaying || s_runtime.editorDead
        );

        bool showTraj = (m_player1 && !m_player1->m_isDead) && (!isPlaying || !s_runtime.editorDead);
        renderTrajectoryVisuals(
            this,
            m_fields->m_trajDrawNode,
            m_fields->m_trajSimPlayer1,
            m_fields->m_trajSimPlayer2,
            showTraj
        );
    }

    void updateVisibility(float dt) {
        LevelEditorLayer::updateVisibility(dt);
        if (this->m_playbackMode != PlaybackMode::Playing) {
            updateEditorHitboxesAndTrail();
        }
    }

    void postUpdate(float dt) {
        auto const& fast = Config::get().fast();
        bool isPlaying = (this->m_playbackMode == PlaybackMode::Playing);

        if (isPlaying && fast.noclip && !s_bypassNoclipKill) {
            if (m_player1 && fast.noclipP1) m_player1->m_maybeIsColliding = false;
            if (m_player2 && fast.noclipP2) m_player2->m_maybeIsColliding = false;
        }

        LevelEditorLayer::postUpdate(dt);

        // Noclip Tint during editor playtest
        if (isPlaying && fast.noclip && fast.noclipTint && m_uiLayer) {
            if (!m_fields->m_noclipTintLayer) {
                auto col = toCCColor3B(fast.noclipTintColor);
                auto* tint = CCLayerColor::create({col.r, col.g, col.b, 0});
                tint->setID("axis-editor-noclip-tint");
                m_uiLayer->addChild(tint, 900);
                m_fields->m_noclipTintLayer = tint;
            }
            if (s_runtime.noclipCollidingNow) {
                m_fields->m_noclipTintAlpha = std::min(1.0f, m_fields->m_noclipTintAlpha + std::max(0.25f, dt * 12.0f));
            } else {
                m_fields->m_noclipTintAlpha = std::max(0.0f, m_fields->m_noclipTintAlpha - dt * 5.0f);
            }
            auto col = toCCColor3B(fast.noclipTintColor);
            m_fields->m_noclipTintLayer->setColor(col);
            float maxOp = std::clamp(fast.noclipTintColor[3], 0.05f, 1.0f) * 95.0f;
            m_fields->m_noclipTintLayer->setOpacity(static_cast<GLubyte>(m_fields->m_noclipTintAlpha * maxOp));
        } else if (m_fields->m_noclipTintLayer) {
            m_fields->m_noclipTintLayer->setOpacity(0);
            m_fields->m_noclipTintAlpha = 0.0f;
        }

        updateEditorHitboxesAndTrail();
    }
};

// ============================================================================
// EndLevelLayer: Hide Endscreen, Hide Cheats/Extras, Replay Last Checkpoint
// ============================================================================
class $modify(AxisEndLevelLayerHook, EndLevelLayer) {
    void customSetup() {
        EndLevelLayer::customSetup();
        auto& cfg = Config::get();

        if (cfg.getBool("cosmetic.hide_endscreen", false) && m_mainLayer) {
            m_mainLayer->setVisible(false);
        }

        // Add subtle Axis cheat indicator dot on endscreen unless hidden
        if (!cfg.getBool("interface.hide_endscreen_cheats", false) &&
            !cfg.getBool("interface.hide_endscreen_extras", false) &&
            m_mainLayer) {
            auto* dot = CCLabelBMFont::create(".", "bigFont.fnt");
            if (dot) {
                bool cheating = cfg.isFlaggedCheatActive();
                bool tripped = cfg.hasAttemptCheated() || s_runtime.trippedSafeMode;
                if (cheating) dot->setColor({243, 139, 168});
                else if (tripped) dot->setColor({250, 179, 135});
                else dot->setColor({166, 227, 161});

                auto winSize = CCDirector::sharedDirector()->getWinSize();
                dot->setPosition({winSize.width * 0.5f - 165.0f, winSize.height * 0.5f + 100.0f});
                dot->setScale(1.1f);
                dot->setID("axis-endscreen-cheat-dot");
                m_mainLayer->addChild(dot, 20);
            }
        }
    }

    void onReplay(CCObject* sender) {
        if (Config::get().getBool("level.replay_last_checkpoint", false) &&
            m_playLayer && m_playLayer->m_isPracticeMode && m_playLayer->getLastCheckpoint()) {
            this->onRestartCheckpoint(sender);
            return;
        }
        EndLevelLayer::onReplay(sender);
    }
};

// ============================================================================
// GameObject: Hitbox Multiplier (zero-alloc FastConfig), Show Triggers,
// Slope Mirror-Portal Hitbox Bugfix
// ============================================================================
class $modify(AxisHitboxGameObjectHook, GameObject) {
    void customSetup() {
        if (Config::get().fast().showTriggers && isTriggerObjectId(this->m_objectID)) {
            bool origEditor = this->m_editorEnabled;
            this->m_editorEnabled = true;
            GameObject::customSetup();
            this->m_editorEnabled = origEditor;
            return;
        }
        GameObject::customSetup();
    }

    void addGlow(std::string frame) {
        GameObject::addGlow(std::move(frame));
        if (!PlayLayer::get() || !Config::get().fast().showLayout) return;
        this->m_isHide = isLayoutDecoration(this);
    }

    void setVisible(bool visible) {
        if (visible && Config::get().fast().showLayout && PlayLayer::get()) {
            if (isLayoutDecoration(this)) {
                visible = false;
            }
        }
        GameObject::setVisible(visible);
    }

    void determineSlopeDirection() {
        if (s_slopeHitboxFix) return;
        GameObject::determineSlopeDirection();
    }

    cocos2d::CCRect getObjectRect(float x, float y) {
        auto const& fast = Config::get().fast();
        if (fast.hitboxMultiplier && !frame_counter::isBaselineStepping() && !frame_counter::isShadowSimulating()) {
            float mult = 1.0f;
            if (this->m_objectType == GameObjectType::Hazard) {
                if (fast.hitboxMultHazards) mult = fast.hitboxMultHazardsVal;
            } else if (this->m_objectType == GameObjectType::AnimatedHazard) {
                if (fast.hitboxMultSaws) mult = fast.hitboxMultSawsVal;
            } else if (this->m_objectType == GameObjectType::Solid || this->m_objectType == GameObjectType::Slope) {
                if (fast.hitboxMultSolids) mult = fast.hitboxMultSolidsVal;
            }
            return GameObject::getObjectRect(x * mult, y * mult);
        }
        return GameObject::getObjectRect(x, y);
    }
};

// ============================================================================
// GameToolbox: Random Seed (non-Windows — fast_rand_0_1 is win inline)
// ============================================================================
#ifndef GEODE_IS_WINDOWS
class $modify(AxisRandomSeedHook, GameToolbox) {
    static float fast_rand_0_1() {
        if (!frame_counter::isBaselineStepping() && !frame_counter::isShadowSimulating() &&
            Config::get().getBool("level.random_seed", false)) {
            uint32_t seed = static_cast<uint32_t>(Config::get().getInt("level.random_seed.seed", 1));
            static uint32_t s_state = 1;
            if (Config::get().getBool("level.random_seed.lock_variance", false)) {
                s_state = seed ^ 0x9E3779B9u;
            } else {
                s_state = (s_state ^ seed) * 1664525u + 1013904223u;
            }
            return static_cast<float>(s_state & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
        }
        return GameToolbox::fast_rand_0_1();
    }
};
#endif

} // namespace axis::hacks
