#include "Hacks.hpp"
#include "../Core/Config.hpp"

#include <Geode/Geode.hpp>
#include <Geode/modify/EndLevelLayer.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/GameObject.hpp>
#include <Geode/modify/OptionsLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/utils/file.hpp>
#include <Geode/utils/web.hpp>
#include <matjson.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <filesystem>
#include <fstream>

using namespace geode::prelude;
using axis::core::Config;

namespace axis::hacks {

static LevelRuntimeState s_runtime;
static std::vector<StartPosObject*> s_startPositions;
static int s_currentStartPosIndex = -1;
static int s_autoClickFrameCounter = 0;

LevelRuntimeState& getRuntimeState() {
    return s_runtime;
}

static double getSteadySeconds() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

void recordClickDown() {
    s_runtime.totalClicks++;
    s_runtime.isHoldingClick = true;
    double now = getSteadySeconds();
    s_runtime.clickTimestamps.push_back(now);
}

void recordClickUp() {
    s_runtime.isHoldingClick = false;
}

int getCurrentCPS() {
    double now = getSteadySeconds();
    auto& ts = s_runtime.clickTimestamps;
    ts.erase(
        std::remove_if(ts.begin(), ts.end(), [now](double t) { return (now - t) > 1.0; }),
        ts.end()
    );
    return static_cast<int>(ts.size());
}

// ============================================================================
// Screenshot Helper
// ============================================================================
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
    auto screenshotsDir = Mod::get()->getSaveDir() / "screenshots";
    std::error_code ec;
    std::filesystem::create_directories(screenshotsDir, ec);

    auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::string filename = fmt::format("Axis_Screenshot_{}.png", static_cast<long long>(now));
    auto fullPath = screenshotsDir / filename;

    if (mode == 0 || mode == 2) {
        if (auto* img = rt->newCCImage()) {
            img->saveToFile(fullPath.string().c_str(), false);
            img->release();
        }
    }
    if (mode == 0 || mode == 1) {
        geode::utils::clipboard::write(fullPath.string());
    }

    Notification::create(
        fmt::format("Screenshot captured ({})", filename),
        NotificationIcon::Success,
        1.5f
    )->show();
}

// ============================================================================
// Utility Actions
// ============================================================================
void uncompleteCurrentLevel() {
    auto* pl = PlayLayer::get();
    if (!pl || !pl->m_level) {
        Notification::create("Open a level first to uncomplete it", NotificationIcon::Warning, 1.5f)->show();
        return;
    }
    auto* lvl = pl->m_level;
    lvl->m_normalPercent = 0;
    lvl->m_practicePercent = 0;
    lvl->m_newNormalPercent2 = 0;
    lvl->m_orbCompletion = 0;
    lvl->m_bestTime = 0;
    lvl->m_bestPoints = 0;
    Notification::create("Level progress reset to 0%", NotificationIcon::Success, 1.5f)->show();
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
    if (auto* devTools = Loader::get()->getLoadedMod("geode.devtools")) {
        Notification::create("Geode DevTools is loaded (press F11)", NotificationIcon::Info, 1.5f)->show();
    } else {
        Notification::create("Geode DevTools mod not installed", NotificationIcon::Warning, 1.5f)->show();
    }
}

// ============================================================================
// Replay Actions
// ============================================================================
static std::filesystem::path getReplaysDir() {
    auto dir = Mod::get()->getSaveDir() / "replays";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir;
}

std::vector<std::string> listReplays() {
    std::vector<std::string> out;
    std::error_code ec;
    for (auto const& entry : std::filesystem::directory_iterator(getReplaysDir(), ec)) {
        if (entry.is_regular_file()) {
            out.push_back(entry.path().stem().string());
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

void saveCurrentReplay() {
    std::string fname = Config::get().getString("replay.filename", "");
    if (fname.empty()) {
        if (auto* pl = PlayLayer::get(); pl && pl->m_level) {
            fname = pl->m_level->m_levelName;
        }
        if (fname.empty()) fname = "axis_replay";
        Config::get().setString("replay.filename", fname);
    }

    matjson::Value root = matjson::Value::object();
    root["format"] = "axis-replay-v1";
    root["fps"] = Config::get().getFloat("display.fps", 240.0f);

    std::vector<matjson::Value> arr;
    arr.reserve(s_runtime.replayEvents.size());
    for (auto const& ev : s_runtime.replayEvents) {
        matjson::Value item = matjson::Value::object();
        item["frame"] = ev.frame;
        item["button"] = ev.button;
        item["p2"] = ev.player2;
        item["down"] = ev.down;
        item["x"] = ev.x;
        item["y"] = ev.y;
        item["rot"] = ev.rotation;
        item["yVel"] = ev.yVel;
        arr.push_back(std::move(item));
    }
    root["inputs"] = std::move(arr);

    auto path = getReplaysDir() / (fname + ".json");
    std::ofstream ofs(path);
    if (ofs.is_open()) {
        ofs << root.dump(2);
        Notification::create(fmt::format("Saved replay '{}'", fname), NotificationIcon::Success, 1.5f)->show();
    }
}

void clearCurrentReplay() {
    s_runtime.replayEvents.clear();
    s_runtime.replayPlaybackCursor = 0;
    Notification::create("Cleared current replay buffer", NotificationIcon::Info, 1.2f)->show();
}

void deleteCurrentReplay() {
    std::string fname = Config::get().getString("replay.filename", "");
    if (fname.empty()) return;
    std::error_code ec;
    auto path = getReplaysDir() / (fname + ".json");
    if (std::filesystem::remove(path, ec)) {
        Notification::create(fmt::format("Deleted replay '{}'", fname), NotificationIcon::Info, 1.2f)->show();
    }
}

void convertCurrentReplay(bool toJson) {
    saveCurrentReplay();
    std::string fname = Config::get().getString("replay.filename", "axis_replay");
    std::string ext = toJson ? ".exported.json" : ".gdr";
    auto outPath = getReplaysDir() / (fname + ext);

    matjson::Value gdr = matjson::Value::object();
    gdr["author"] = "Axis";
    gdr["description"] = "Exported from Axis Mod Menu";
    gdr["framerate"] = Config::get().getFloat("display.fps", 240.0f);
    gdr["gameVersion"] = 22081;

    std::vector<matjson::Value> inputs;
    for (auto const& ev : s_runtime.replayEvents) {
        matjson::Value in = matjson::Value::object();
        in["frame"] = ev.frame;
        in["btn"] = ev.button;
        in["2p"] = ev.player2;
        in["down"] = ev.down;
        inputs.push_back(std::move(in));
    }
    gdr["inputs"] = std::move(inputs);

    std::ofstream ofs(outPath);
    if (ofs.is_open()) {
        ofs << gdr.dump(2);
        Notification::create(fmt::format("Converted to {}{}", fname, ext), NotificationIcon::Success, 1.5f)->show();
    }
}

void openReplaysFolder() {
    geode::utils::file::openFolder(getReplaysDir());
}

// ============================================================================
// PlayerObject Hooks (Level & Cosmetic)
// ============================================================================
class $modify(AxisPlayerObjectHook, PlayerObject) {
    void playDeathEffect() {
        if (Config::get().getBool("cosmetic.no_death_effect", false)) {
            return;
        }
        PlayerObject::playDeathEffect();
    }

    void playSpiderDashEffect(CCPoint from, CCPoint to) {
        if (Config::get().getBool("cosmetic.no_spider_dash", false)) {
            return;
        }
        PlayerObject::playSpiderDashEffect(from, to);
    }

    void toggleGhostEffect(GhostType type) {
        if (Config::get().getBool("cosmetic.no_ghost_trail", false)) {
            type = GhostType::Disabled;
        }
        PlayerObject::toggleGhostEffect(type);
    }

    void update(float dt) {
        auto& cfg = Config::get();

        if (cfg.getBool("level.jump_hack", false)) {
            this->m_isOnGround = true;
        }
        if (cfg.getBool("level.force_ice", false)) {
            this->m_isOnIce = !cfg.getBool("level.force_ice.disable", false);
        }
        if (cfg.getBool("level.force_platformer", false) || cfg.getBool("level.all_modes_platformer", false)) {
            this->togglePlatformerMode(true);
        }

        PlayerObject::update(dt);

        if (cfg.getBool("cosmetic.hide_player", false)) {
            this->setVisible(false);
        }
        if (cfg.getBool("cosmetic.no_trail", false) && m_regularTrail) {
            m_regularTrail->setVisible(false);
        } else if (cfg.getBool("cosmetic.trail_always_on", false) && m_regularTrail) {
            m_regularTrail->setVisible(true);
            m_regularTrail->setOpacity(255);
        }
        if (cfg.getBool("cosmetic.no_dash_fire", false) && m_dashFireSprite) {
            m_dashFireSprite->setVisible(false);
        }
        if (cfg.getBool("cosmetic.no_robot_fire", false) && m_robotBurstParticles) {
            m_robotBurstParticles->setVisible(false);
        }
    }

    bool pushButton(PlayerButton btn) {
        if (Config::get().getBool("level.shipcopter", false) && m_isShip) {
            this->flipGravity(!m_isUpsideDown, true);
        }
        return PlayerObject::pushButton(btn);
    }
};

// ============================================================================
// GJBaseGameLayer Hooks (Input, Replay, Auto Clicker, Frame Stepper)
// ============================================================================
class $modify(AxisBaseGameLayerHook, GJBaseGameLayer) {
    void handleButton(bool down, int button, bool isPlayer1) {
        if (button == 1) {
            if (down) recordClickDown();
            else recordClickUp();
        }

        int replayState = Config::get().getInt("replay.state", 0);
        if (replayState == 1) { // Record
            PlayerObject* p = isPlayer1 ? m_player1 : m_player2;
            ReplayInputEvent ev;
            ev.frame = s_runtime.totalFrames;
            ev.button = button;
            ev.player2 = !isPlayer1;
            ev.down = down;
            if (p) {
                ev.x = p->getPositionX();
                ev.y = p->getPositionY();
                ev.rotation = p->getRotation();
                ev.yVel = p->m_yVelocity;
            }
            s_runtime.replayEvents.push_back(ev);
        }

        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }

    void update(float dt) {
        auto& cfg = Config::get();

        // Frame Stepper
        if (cfg.getBool("level.frame_stepper", false) && PlayLayer::get() && !PlayLayer::get()->m_isPaused) {
            if (!s_runtime.stepNextFrame) {
                return;
            }
            s_runtime.stepNextFrame = false;
        }

        s_runtime.totalFrames++;

        // Auto Clicker (Hold / Release / Offset / Mode)
        if (cfg.getBool("level.auto_clicker", false) && PlayLayer::get() && !PlayLayer::get()->m_isPaused && !s_runtime.isDead) {
            int holdFrames = std::max(1, cfg.getInt("level.auto_clicker.hold", 1));
            int relFrames = std::max(1, cfg.getInt("level.auto_clicker.release", 5));
            int offsetFrames = std::max(0, cfg.getInt("level.auto_clicker.offset", 0));
            int cycle = holdFrames + relFrames;
            if (s_runtime.totalFrames >= offsetFrames) {
                int posInCycle = (s_runtime.totalFrames - offsetFrames) % cycle;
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

        // Replay Playback
        if (cfg.getInt("replay.state", 0) == 2 && !s_runtime.replayEvents.empty()) {
            while (s_runtime.replayPlaybackCursor < s_runtime.replayEvents.size() &&
                   s_runtime.replayEvents[s_runtime.replayPlaybackCursor].frame <= s_runtime.totalFrames) {
                auto const& ev = s_runtime.replayEvents[s_runtime.replayPlaybackCursor];
                GJBaseGameLayer::handleButton(ev.down, ev.button, !ev.player2);
                s_runtime.replayPlaybackCursor++;
            }
        }

        GJBaseGameLayer::update(dt);
    }
};

// ============================================================================
// PlayLayer Hooks (Noclip, Hitboxes, StartPos Switcher, Safe Mode, Cosmetics)
// ============================================================================
class $modify(AxisPlayLayerHook, PlayLayer) {
    bool init(GJGameLevel* level, bool useReplay, bool dontCreateObjects) {
        s_runtime.noclipDeaths = 0;
        s_runtime.noclipFrames = 0;
        s_runtime.totalFrames = 0;
        s_runtime.noclipAccuracy = 100.0f;
        s_runtime.wasCollidingLastFrame = false;
        s_runtime.currentRunStart = 0;
        s_runtime.bestRunStart = 0;
        s_runtime.bestRunEnd = 0;
        s_runtime.totalClicks = 0;
        s_runtime.isDead = false;
        s_runtime.trippedSafeMode = Config::get().isSafeModeActive();
        s_runtime.replayPlaybackCursor = 0;
        s_startPositions.clear();
        s_currentStartPosIndex = -1;

        if (!PlayLayer::init(level, useReplay, dontCreateObjects)) {
            return false;
        }

        // Collect StartPos objects for StartPos Switcher & Smart StartPos
        if (m_objects) {
            for (int i = 0; i < m_objects->count(); ++i) {
                if (auto* sp = typeinfo_cast<StartPosObject*>(m_objects->objectAtIndex(i))) {
                    s_startPositions.push_back(sp);
                }
            }
        }

        // Show Layout: strip decorative objects & apply custom layout colors
        if (Config::get().getBool("level.show_layout", false) && m_objects) {
            for (int i = 0; i < m_objects->count(); ++i) {
                if (auto* obj = typeinfo_cast<GameObject*>(m_objects->objectAtIndex(i))) {
                    if (obj->m_objectType == GameObjectType::Decoration) {
                        obj->setVisible(false);
                    }
                }
            }
        }

        return true;
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        // Always allow GD's internal anticheat test spike during PlayLayer::init
        if (object == m_anticheatSpike) {
            PlayLayer::destroyPlayer(player, object);
            return;
        }

        auto& cfg = Config::get();
        if (cfg.isSafeModeActive()) {
            s_runtime.trippedSafeMode = true;
        }

        // No Collision
        if (cfg.getBool("level.no_collision", false)) {
            if (!object) return;
            auto t = object->m_objectType;
            if ((t == GameObjectType::Hazard || t == GameObjectType::AnimatedHazard) && cfg.getBool("level.no_collision.hazards", true)) return;
            if (t == GameObjectType::Slope && cfg.getBool("level.no_collision.slopes", false)) return;
            if (t == GameObjectType::Solid && cfg.getBool("level.no_collision.solids", false)) return;
            if (cfg.getBool("level.no_collision.specials", false)) return;
            if (cfg.getBool("level.no_collision.hazards", true)) return;
        }

        // Noclip
        if (cfg.getBool("level.noclip", false)) {
            bool isP1 = (player == m_player1);
            bool isP2 = (player == m_player2);
            bool allowNoclip = (isP1 && cfg.getBool("level.noclip.p1", true)) ||
                               (isP2 && cfg.getBool("level.noclip.p2", true)) ||
                               (!isP1 && !isP2);

            if (allowNoclip) {
                s_runtime.noclipFrames++;
                if (!s_runtime.wasCollidingLastFrame) {
                    s_runtime.noclipDeaths++;
                    s_runtime.wasCollidingLastFrame = true;
                }
                if (s_runtime.totalFrames > 0) {
                    float acc = 100.0f * (1.0f - static_cast<float>(s_runtime.noclipFrames) / static_cast<float>(s_runtime.totalFrames));
                    s_runtime.noclipAccuracy = std::clamp(acc, 0.0f, 100.0f);
                }

                // Noclip Limits check
                bool killFromLimit = false;
                if (cfg.getBool("level.noclip_limits", false)) {
                    if (cfg.getBool("level.noclip_limits.deaths_on", false) &&
                        s_runtime.noclipDeaths > cfg.getInt("level.noclip_limits.deaths_limit", 3)) {
                        killFromLimit = true;
                    }
                    if (cfg.getBool("level.noclip_limits.acc_on", true) &&
                        s_runtime.noclipAccuracy < cfg.getFloat("level.noclip_limits.acc_limit", 99.0f)) {
                        killFromLimit = true;
                    }
                }

                if (!killFromLimit) {
                    return;
                }
            }
        }

        s_runtime.isDead = true;
        int curPct = this->getCurrentPercentInt();
        if ((curPct - s_runtime.currentRunStart) > (s_runtime.bestRunEnd - s_runtime.bestRunStart)) {
            s_runtime.bestRunStart = s_runtime.currentRunStart;
            s_runtime.bestRunEnd = curPct;
        }

        PlayLayer::destroyPlayer(player, object);

        // Respawn Delay / Respawn Time (ms)
        if (Config::get().getBool("level.respawn_time", false)) {
            int ms = std::clamp(Config::get().getInt("level.respawn_time.ms", 500), 0, 10000);
            float delay = static_cast<float>(ms) / 1000.0f;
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

    void pauseGame(bool p0) {
        if (Config::get().getBool("level.pause_during_complete", false)) {
            bool orig = m_levelEndAnimationStarted;
            m_levelEndAnimationStarted = false;
            PlayLayer::pauseGame(p0);
            m_levelEndAnimationStarted = orig;
            return;
        }
        PlayLayer::pauseGame(p0);
    }

    void postUpdate(float dt) {
        s_runtime.wasCollidingLastFrame = false;
        PlayLayer::postUpdate(dt);

        auto& cfg = Config::get();
        if (cfg.isSafeModeActive()) {
            s_runtime.trippedSafeMode = true;
        }

        if (s_runtime.totalFrames > 0) {
            float acc = 100.0f * (1.0f - static_cast<float>(s_runtime.noclipFrames) / static_cast<float>(s_runtime.totalFrames));
            s_runtime.noclipAccuracy = std::clamp(acc, 0.0f, 100.0f);
        }

        // Update Best Run live
        int curPct = this->getCurrentPercentInt();
        if (!s_runtime.isDead && (curPct - s_runtime.currentRunStart) > (s_runtime.bestRunEnd - s_runtime.bestRunStart)) {
            s_runtime.bestRunStart = s_runtime.currentRunStart;
            s_runtime.bestRunEnd = curPct;
        }

        // Instant Complete
        if (cfg.getBool("level.instant_complete", false) && !m_hasCompletedLevel && s_runtime.totalFrames == 5) {
            this->playPlatformerEndAnimationToPos({0.0f, 0.0f}, false);
        }

        // Auto Kill
        if (cfg.getBool("level.auto_kill", false) && !s_runtime.isDead && m_player1) {
            bool shouldKill = false;
            if (!m_level->isPlatformer() &&
                this->getCurrentPercent() >= cfg.getFloat("level.auto_kill.classic_pct", 99.0f)) {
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

        // Show Hitboxes / Show Hitboxes on Death
        bool showHitboxes = cfg.getBool("level.show_hitboxes", false) ||
                            (cfg.getBool("level.show_hitboxes_on_death", false) && s_runtime.isDead);
        if (m_debugDrawNode) {
            if (showHitboxes) {
                m_debugDrawNode->setVisible(true);
                this->updateDebugDraw();
            } else if (!m_isPracticeMode && !GameManager::sharedState()->getGameVariable("0166")) {
                m_debugDrawNode->setVisible(false);
            }
        }

        // Interface: Hide Attempt Label
        if (cfg.getBool("interface.hide_attempt", false) && m_attemptLabel) {
            m_attemptLabel->setVisible(false);
        }
    }

    void resetLevel() {
        auto& cfg = Config::get();

        // Auto-save replay if recording
        if (cfg.getInt("replay.state", 0) == 1 && cfg.getBool("replay.auto_save", true) && !s_runtime.replayEvents.empty()) {
            saveCurrentReplay();
        }
        if (cfg.getInt("replay.state", 0) == 1) {
            s_runtime.replayEvents.clear();
        }

        s_runtime.noclipDeaths = 0;
        s_runtime.noclipFrames = 0;
        s_runtime.totalFrames = 0;
        s_runtime.noclipAccuracy = 100.0f;
        s_runtime.wasCollidingLastFrame = false;
        s_runtime.isDead = false;
        s_runtime.replayPlaybackCursor = 0;
        s_runtime.trippedSafeMode = cfg.isSafeModeActive();

        PlayLayer::resetLevel();

        // Auto Pickup Coins
        if (cfg.getBool("level.auto_pickup_coins", false) && m_objects) {
            int coinIdx = 0;
            for (int i = 0; i < m_objects->count(); ++i) {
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

        s_runtime.currentRunStart = this->getCurrentPercentInt();
    }


    void levelComplete() {
        auto& cfg = Config::get();

        // 0% Practice Complete
        if ((cfg.getBool("level.0_practice_complete", false) || cfg.getBool("level.zero_practice_complete", false)) &&
            m_isPracticeMode && s_runtime.currentRunStart == 0) {
            m_isPracticeMode = false;
        }

        // Safe Mode protection
        if (cfg.isSafeModeActive() || s_runtime.trippedSafeMode) {
            bool wasTestMode = m_isTestMode;
            m_isTestMode = true;
            PlayLayer::levelComplete();
            m_isTestMode = wasTestMode;

            if (cfg.getBool("cheat_safety.safe_mode_popup", false)) {
                Notification::create("Safe Mode active: level progress was not saved", NotificationIcon::Info, 2.0f)->show();
            }
            return;
        }

        PlayLayer::levelComplete();
    }

    void showNewBest(bool newReward, int orbs, int stars, bool demonKey, bool noRetry, bool noTitle) {
        if (Config::get().getBool("cosmetic.no_new_best_popup", false) ||
            Config::get().getBool("cosmetic.no_new_best", false) ||
            Config::get().isSafeModeActive() || s_runtime.trippedSafeMode) {
            return;
        }
        PlayLayer::showNewBest(newReward, orbs, stars, demonKey, noRetry, noTitle);
    }

    void shakeCamera(float duration, float strength, float interval) {
        if (Config::get().getBool("cosmetic.no_shake", false) ||
            Config::get().getBool("cosmetic.no_end_shake", false) ||
            Config::get().getBool("cosmetic.no_camera_shake", false)) {
            return;
        }
        PlayLayer::shakeCamera(duration, strength, interval);
    }

    void lightningFlash(CCPoint from, CCPoint to, ccColor3B color, float lineWidth, float duration, int displacement, bool flash, float opacity) {
        auto& cfg = Config::get();
        if (cfg.getBool("cosmetic.no_respawn_flash", false) ||
            cfg.getBool("cosmetic.no_portal_lightning", false) ||
            cfg.getBool("cosmetic.no_bg_flash", false) ||
            cfg.getBool("cosmetic.no_lightning", false)) {
            return;
        }
        PlayLayer::lightningFlash(from, to, color, lineWidth, duration, displacement, flash, opacity);
    }

    void toggleFlipped(bool flip, bool instant) {
        if (Config::get().getBool("cosmetic.no_mirror", false) || Config::get().getBool("cosmetic.no_mirror_portal", false)) {
            return;
        }
        PlayLayer::toggleFlipped(flip, instant);
    }
};

// ============================================================================
// EndLevelLayer: Hide Endscreen Extras / Cheats
// ============================================================================
class $modify(AxisEndLevelLayerHook, EndLevelLayer) {
    void customSetup() {
        EndLevelLayer::customSetup();
        if (Config::get().getBool("cosmetic.hide_endscreen", false) && m_mainLayer) {
            m_mainLayer->setVisible(false);
        }
    }
};

// ============================================================================
// GameObject: Hitbox Multiplier
// ============================================================================
class $modify(AxisHitboxGameObjectHook, GameObject) {
    cocos2d::CCRect getObjectRect(float x, float y) {
        auto& cfg = Config::get();
        if (cfg.getBool("level.hitbox_multiplier", false) || cfg.getBool("level.hitbox_multiplier.enabled", false)) {
            float mult = 1.0f;
            if (this->m_objectType == GameObjectType::Hazard) {
                if (cfg.getBool("level.hitbox_mult.hazards", true)) {
                    mult = cfg.getFloat("level.hitbox_mult.hazards_val", 0.5f);
                }
            } else if (this->m_objectType == GameObjectType::AnimatedHazard) {
                if (cfg.getBool("level.hitbox_mult.saws", true)) {
                    mult = cfg.getFloat("level.hitbox_mult.saws_val", 0.5f);
                }
            } else if (this->m_objectType == GameObjectType::Solid || this->m_objectType == GameObjectType::Slope) {
                if (cfg.getBool("level.hitbox_mult.solids", false)) {
                    mult = cfg.getFloat("level.hitbox_mult.solids_val", 1.0f);
                }
            }
            return GameObject::getObjectRect(x * mult, y * mult);
        }
        return GameObject::getObjectRect(x, y);
    }
};

} // namespace axis::hacks

