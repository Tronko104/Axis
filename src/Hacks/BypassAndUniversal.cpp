// Portions / interoperability:
// - Compact Lists moved to src/Hacks/EPL/CompactLists.cpp (EPL-2.0).
// - Click Between Frames by syzzi / theyareonit (MIT License, https://github.com/theyareonit/Click-Between-Frames):
//   Runtime setting interoperability lookup only ("soft-toggle").

#include "Hacks.hpp"
#include "../Core/Config.hpp"
#include "../UI/Menu.hpp"

#include <Geode/Geode.hpp>
#include <Geode/modify/CCScheduler.hpp>
#include <Geode/modify/CCTextInputNode.hpp>
#include <Geode/modify/CCTransitionFade.hpp>
#include <Geode/modify/CreatorLayer.hpp>
#include <Geode/modify/FMODAudioEngine.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/GJListLayer.hpp>
#include <Geode/modify/GameManager.hpp>
#include <Geode/modify/GameStatsManager.hpp>
#include <Geode/modify/LevelPage.hpp>
#include <Geode/modify/MenuGameLayer.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/OptionsLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/RewardUnlockLayer.hpp>
#include <Geode/modify/SliderTouchLogic.hpp>

#ifdef GEODE_IS_WINDOWS
#include <Windows.h>
#elif defined(GEODE_IS_MACOS)
#define CommentType CommentTypeDummy
#include <CoreGraphics/CoreGraphics.h>
#include <CoreServices/CoreServices.h>
#undef CommentType
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <string_view>

using namespace geode::prelude;
using axis::core::Config;

namespace axis::hacks {

namespace {
float s_lastAppliedFps = -1.0f;
bool s_lastAppliedUnlockFps = false;
bool s_lastAppliedVsync = false;
float s_lastAppliedAudioPitch = 1.0f;
bool s_lastPitchShiftOn = false;
float s_lastPitchSemitones = 0.0f;
FMOD::DSP* s_pitchDsp = nullptr;
Mod* s_cbfMod = nullptr;
// One-shot latch for the missing-CBF popup. syncCBFSettings runs again on every
// menu toggle, keybind flip and bulk reset, so without this latch the alert would
// come back the next time anyone touched the CBF row. It re-arms only after the
// saved preference has been seen off, which is exactly the moment when asking the
// user to turn CBF on again is a new intention.
bool s_cbfMissingPopupShown = false;

bool s_tpsHiddenSubstep = false;
float s_tpsRealDelta = 0.0f;

double getSteadyMs() {
    using namespace std::chrono;
    return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}

bool isSpeedhackEffectiveNow(axis::core::FastConfig const& fast) {
    if (!fast.speedhackEnabled) return false;

    if (fast.speedhackGameplayOnly) {
        if (auto* pl = PlayLayer::get()) {
            // m_started is false while the level is still entering (the camera drop and
            // the first spawn frame). Multiplying those frames by 0.25 made the player
            // take seconds to start the first time a level was opened; gameplay only
            // means gameplay, so the entry runs at 1x and the multiplier starts with
            // the first real attempt frame.
            if (!pl->m_started) return false;
            if (pl->m_isPaused || pl->m_hasCompletedLevel || pl->m_levelEndAnimationStarted) {
                return false;
            }
            if (getRuntimeState().isDead) {
                return false;
            }
            if (pl->m_player1 && pl->m_player1->m_isDead) {
                return false;
            }
            if (pl->m_gameState.m_isDualMode && pl->m_player2 && pl->m_player2->m_isDead) {
                return false;
            }
            return true;
        }
        if (auto* lel = LevelEditorLayer::get()) {
            if (lel->m_playbackMode != PlaybackMode::Playing) {
                return false;
            }
            if (lel->m_player1 && lel->m_player1->m_isDead) {
                return false;
            }
            return true;
        }
        return false;
    }

    if (fast.speedhackClassic) {
        return true;
    }
    if (auto* pl = PlayLayer::get()) {
        return !pl->m_isPaused && !pl->m_hasCompletedLevel;
    }
    if (auto* lel = LevelEditorLayer::get()) {
        return (lel->m_playbackMode == PlaybackMode::Playing);
    }
    return true;
}
} // namespace

bool isPhysicsTpsHiddenSubstep() {
    return s_tpsHiddenSubstep;
}

float getPhysicsTpsRealDelta() {
    return s_tpsRealDelta;
}

void syncCBFSettings() {
    if (!s_cbfMod) {
        s_cbfMod = Loader::get()->getLoadedMod("syzzi.click_between_frames");
    }

    auto& cfg = Config::get();
    bool wantCbf = cfg.getBool("level.cbf", false);
    bool wantCos = cfg.getBool("level.cbf.click_on_steps", false);

    if (s_cbfMod) {
        // In syzzi.click_between_frames, "soft-toggle" disables CBF when true
        if (s_cbfMod->hasSetting("soft-toggle")) {
            s_cbfMod->setSettingValue<bool>("soft-toggle", !wantCbf);
        }
        if (s_cbfMod->hasSetting("click-on-steps")) {
            if (wantCbf) {
                s_cbfMod->setSettingValue<bool>("click-on-steps", true);
                cfg.setBool("level.cbf.click_on_steps", true);
            } else {
                s_cbfMod->setSettingValue<bool>("click-on-steps", wantCos);
            }
        }
    } else if (!wantCbf) {
        s_cbfMissingPopupShown = false;
    } else {
        cfg.setBool("level.cbf", false);
        if (!s_cbfMissingPopupShown) {
            s_cbfMissingPopupShown = true;
            FLAlertLayer::create("Missing Mod", "Please install the Click Between Frames mod to use this feature.", "OK")->show();
        }
    }
}

void applyThreadPriority() {
#ifdef GEODE_IS_WINDOWS
    auto& cfg = Config::get();
    if (!cfg.getBool("universal.thread_priority", false)) {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);
        return;
    }
    int lvl = std::clamp(cfg.getInt("universal.thread_priority.level", 2), 0, 4);
    static const int kWinPrio[5] = {
        THREAD_PRIORITY_LOWEST,
        THREAD_PRIORITY_BELOW_NORMAL,
        THREAD_PRIORITY_NORMAL,
        THREAD_PRIORITY_ABOVE_NORMAL,
        THREAD_PRIORITY_HIGHEST
    };
    SetThreadPriority(GetCurrentThread(), kWinPrio[lvl]);
#endif
}

void applyDisplayFullscreen() {
#ifdef GEODE_IS_DESKTOP
    if (PlayLayer::get() || LevelEditorLayer::get()) {
        showQuickToast("Exit level or editor before toggling fullscreen", ToastIcon::Warning, 0.9f);
        return;
    }
    auto& cfg = Config::get();
    bool fs = cfg.getBool("display.fullscreen", true);
    bool borderless = (cfg.getInt("display.fullscreen_mode", 1) == 1);
    if (auto* gm = GameManager::sharedState()) {
        gm->setGameVariable("0025", fs);
        gm->switchScreenMode(fs, borderless, false, false);
    }
#endif
}

void updateDisplayAndSpeedhack(float /*dt*/) {
    auto& cfg = Config::get();
    auto const& fast = cfg.fast();

    // 1. FPS Unlock & VSync sync (only apply when changed to avoid clobbering GD settings)
    bool unlockFps = fast.unlockFps;
    float targetFps = static_cast<float>(fast.targetFps);
    bool vsync = fast.vsync;

    if (unlockFps != s_lastAppliedUnlockFps || std::abs(targetFps - s_lastAppliedFps) > 0.01f || vsync != s_lastAppliedVsync) {
        s_lastAppliedUnlockFps = unlockFps;
        s_lastAppliedFps = targetFps;
        s_lastAppliedVsync = vsync;

        if (auto* gm = GameManager::sharedState()) {
            gm->setGameVariable("0116", unlockFps);
            gm->setGameVariable("0030", vsync);
            gm->m_customFPSTarget = targetFps;
#ifdef GEODE_IS_WINDOWS
            gm->updateCustomFPS();
#endif
        }
        if (auto* dir = CCDirector::sharedDirector()) {
            double interval = unlockFps ? (1.0 / static_cast<double>(targetFps)) : (1.0 / 60.0);
            dir->setAnimationInterval(interval);
        }
    }

    // 2. Speedhack Audio (only writes master channel pitch when value changes!)
    cfg.flushSave(false);
    if (auto* fmod = FMODAudioEngine::sharedEngine()) {
        float desiredAudioPitch = 1.0f;
        if (fast.speedhackAudio && isSpeedhackEffectiveNow(fast)) {
            desiredAudioPitch = std::clamp(fast.speedhackSpeed, 0.05f, 10.0f);
        }

        if (std::abs(desiredAudioPitch - s_lastAppliedAudioPitch) > 0.0005f) {
            FMOD::ChannelGroup* masterGroup = nullptr;
            if (fmod->m_system && fmod->m_system->getMasterChannelGroup(&masterGroup) == FMOD_OK && masterGroup) {
                masterGroup->setPitch(desiredAudioPitch);
                s_lastAppliedAudioPitch = desiredAudioPitch;
            }
        }

        // 3. True Pitch Shifter via FMOD_DSP_TYPE_PITCHSHIFT on background music channel
        bool pitchShiftOn = cfg.getBool("universal.pitch_shifter", false);
        float semitones = std::clamp(cfg.getFloat("universal.pitch_shifter.semitones", 0.0f), -12.0f, 12.0f);

        if (pitchShiftOn != s_lastPitchShiftOn || (pitchShiftOn && std::abs(semitones - s_lastPitchSemitones) > 0.01f)) {
            s_lastPitchShiftOn = pitchShiftOn;
            s_lastPitchSemitones = semitones;

            if (fmod->m_backgroundMusicChannel && fmod->m_system) {
                if (s_pitchDsp) {
                    fmod->m_backgroundMusicChannel->removeDSP(s_pitchDsp);
                    s_pitchDsp->release();
                    s_pitchDsp = nullptr;
                }
                if (pitchShiftOn && std::abs(semitones) > 0.01f) {
                    float pitchMult = std::clamp(std::pow(2.0f, semitones / 12.0f), 0.5f, 2.0f);
                    if (fmod->m_system->createDSPByType(FMOD_DSP_TYPE_PITCHSHIFT, &s_pitchDsp) == FMOD_OK && s_pitchDsp) {
                        s_pitchDsp->setParameterFloat(FMOD_DSP_PITCHSHIFT_FFTSIZE, 2048.0f);
                        s_pitchDsp->setParameterFloat(FMOD_DSP_PITCHSHIFT_PITCH, pitchMult);
                        fmod->m_backgroundMusicChannel->addDSP(0, s_pitchDsp);
                    }
                }
            }
        }
    }

    // 4. Lock Cursor during active unpaused gameplay when menu is closed
#ifdef GEODE_IS_DESKTOP
    if (cfg.getBool("universal.lock_cursor", false) && !axis::ui::Menu::get().isOpen()) {
        if (auto* pl = PlayLayer::get(); pl && !pl->m_isPaused && !pl->m_hasCompletedLevel) {
#ifdef GEODE_IS_WINDOWS
            HWND hwnd = nullptr;
            if (HDC dc = wglGetCurrentDC()) {
                hwnd = WindowFromDC(dc);
            }
            if (!hwnd) {
                hwnd = GetForegroundWindow();
            }
            if (hwnd && GetForegroundWindow() == hwnd) {
                RECT rect;
                if (GetWindowRect(hwnd, &rect)) {
                    SetCursorPos((rect.left + rect.right) / 2, (rect.top + rect.bottom) / 2);
                }
            }
#elif defined(GEODE_IS_MACOS)
            if (CGEventRef ev = CGEventCreate(nullptr)) {
                auto pt = CGEventGetLocation(ev);
                CFRelease(ev);
                CGWarpMouseCursorPosition(pt);
            }
#endif
        }
    }
#endif
}

// ============================================================================
// CCScheduler: Real FPS Measurement, Speedhack, Lock Delta, Display/Audio sync
// ============================================================================
class $modify(AxisSchedulerHook, CCScheduler) {
    void update(float dt) {
        auto& cfg = Config::get();
        auto const& fast = cfg.fast();

        // Measure real frame rate & accumulate session timer
        recordFrameTimestamp();
        auto& rt = getRuntimeState();
        rt.sessionStartTime += static_cast<double>(std::clamp(dt, 0.0f, 0.25f));

        updateDisplayAndSpeedhack(dt);

        // Display: Lock Delta
        if (fast.lockDelta && !fast.realTime) {
            float fps = static_cast<float>(std::clamp(fast.targetFps, 30, 3600));
            dt = 1.0f / fps;
        }

        // Speedhack
        if (isSpeedhackEffectiveNow(fast)) {
            dt *= fast.speedhackSpeed;
            if (isCbfActive()) {
                if (auto* dir = CCDirector::sharedDirector()) {
                    dir->setActualDeltaTime(dir->getActualDeltaTime() * fast.speedhackSpeed);
                }
            }
        }

        CCScheduler::update(dt);
    }
};

// ============================================================================
// GJBaseGameLayer: Physics TPS Bypass (multi-step + hidden postUpdate)
// ============================================================================
class $modify(AxisPhysicsTPSHook, GJBaseGameLayer) {
    struct Fields {
        double m_tpsExtraDelta = 0.0;
    };

    double calcModifiedDeltaForTps(float dt, double tps, bool updateExtraDelta) {
        double spt = 1.0 / tps;
        double d = static_cast<double>(dt);
        if (updateExtraDelta && m_resumeTimer > 0) {
            --m_resumeTimer;
            d = 0.0;
        }
        double totalDelta = d + m_extraDelta;
        double timestep = static_cast<double>(std::min(m_gameState.m_timeWarp, 1.0f)) * spt;
        double steps = std::round(totalDelta / timestep);
        double newDelta = steps * timestep;
        if (updateExtraDelta) {
            m_extraDelta = totalDelta - newDelta;
        }
        return newDelta;
    }

    double getModifiedDelta(float dt) {
        auto const& fast = Config::get().fast();
        if (!fast.physicsTpsEnabled || fast.physicsTps == 240 || m_isEditor) {
            return GJBaseGameLayer::getModifiedDelta(dt);
        }
        return calcModifiedDeltaForTps(dt, static_cast<double>(std::clamp(fast.physicsTps, 60, 100000)), true);
    }

    void update(float dt) {
        auto const& fast = Config::get().fast();
        if (!fast.physicsTpsEnabled || fast.physicsTps == 240 || m_isEditor || !m_started) {
            s_tpsHiddenSubstep = false;
            s_tpsRealDelta = 0.0f;
            GJBaseGameLayer::update(dt);
            return;
        }

        auto* fields = m_fields.self();
        fields->m_tpsExtraDelta += static_cast<double>(dt);
        s_tpsRealDelta = static_cast<float>(calcModifiedDeltaForTps(dt, 240.0, false));
        double stepDt = 1.0 / static_cast<double>(std::clamp(fast.physicsTps, 60, 100000));

        if (fields->m_tpsExtraDelta >= stepDt) {
            size_t steps = static_cast<size_t>(fields->m_tpsExtraDelta / stepDt);
            fields->m_tpsExtraDelta -= static_cast<double>(steps) * stepDt;

            double startMs = getSteadyMs();
            double budgetMs = std::max(16.0, static_cast<double>(dt) * 1000.0);
            s_tpsHiddenSubstep = true;
            while (steps > 1) {
                GJBaseGameLayer::update(static_cast<float>(stepDt));
                --steps;
                if ((getSteadyMs() - startMs) > budgetMs) {
                    break;
                }
            }
            s_tpsHiddenSubstep = false;
            GJBaseGameLayer::update(static_cast<float>(stepDt * static_cast<double>(steps)));
        }
        s_tpsRealDelta = 0.0f;
    }
};

// ============================================================================
// GameManager: Unlock Icons, Colors, Vaults, Keymaster
// ============================================================================
class $modify(AxisGameManagerHook, GameManager) {
    bool isIconUnlocked(int id, IconType type) {
        if (Config::get().getBool("bypass.unlock_icons", false)) {
            return id > 0;
        }
        return GameManager::isIconUnlocked(id, type);
    }

    bool isColorUnlocked(int id, UnlockType type) {
        if (Config::get().getBool("bypass.unlock_icons", false)) {
            return true;
        }
        return GameManager::isColorUnlocked(id, type);
    }

    bool getUGV(char const* key) {
        if (key) {
            std::string_view k(key);
            auto& cfg = Config::get();
            if (cfg.getBool("bypass.unlock_vaults", false)) {
                if (k == "4" || k == "5" || k == "7" || k == "8" || k == "9") return true;
            }
            if (cfg.getBool("bypass.keymaster", false)) {
                if (k == "8" || k == "9" || k == "10" || k == "13" || k == "14" || k == "15") return true;
            }
            if (cfg.getBool("bypass.challenge", false)) {
                if (k == "12" || k == "13") return true;
            }
            if (cfg.getBool("bypass.treasure_room", false) || cfg.getBool("bypass.unlock_shops", false)) {
                if (k == "11" || k == "20" || k == "34" || k == "35") return true;
            }
        }
        return GameManager::getUGV(key);
    }
};

// ============================================================================
// GameStatsManager: Music Customiser, Practice Music Sync, Shops, Treasure Room
// ============================================================================
class $modify(AxisGameStatsManagerHook, GameStatsManager) {
    bool isItemUnlocked(UnlockType type, int id) {
        auto& cfg = Config::get();
        if (cfg.getBool("bypass.unlock_icons", false)) {
            return true;
        }
        // Item 16 = Music Customiser, Item 17 = Practice Music Sync
        if (type == UnlockType::GJItem && id == 16 && cfg.getBool("bypass.music_unlocker", false)) {
            return true;
        }
        if (type == UnlockType::GJItem && id == 17 && cfg.getBool("level.practice_music", false)) {
            return true;
        }
        if (cfg.getBool("bypass.unlock_shops", false)) {
            return true;
        }
        return GameStatsManager::isItemUnlocked(type, id);
    }

    int getStat(char const* key) {
        int val = GameStatsManager::getStat(key);
        if (key) {
            std::string_view k(key);
            auto& cfg = Config::get();
            // Stat "12" = user coins (Vault requires 10), "13" = diamonds (Challenge requires 200), "21" = demon keys (Treasure room requires 5)
            if (k == "12" && cfg.getBool("bypass.unlock_vaults", false)) {
                return std::max(val, 100);
            }
            if (k == "13" && (cfg.getBool("bypass.challenge", false) || cfg.getBool("bypass.unlock_shops", false))) {
                return std::max(val, 1000);
            }
            if (k == "21" && cfg.getBool("bypass.treasure_room", false)) {
                return std::max(val, 10);
            }
        }
        return val;
    }
};

// ============================================================================
// LevelPage: Main Levels Bypass
// ============================================================================
class $modify(AxisLevelPageHook, LevelPage) {
    void onPlay(CCObject* sender) {
        if (Config::get().getBool("bypass.main_levels", false) && m_level) {
            int origReq = m_level->m_requiredCoins;
            m_level->m_requiredCoins = 0;
            LevelPage::onPlay(sender);
            m_level->m_requiredCoins = origReq;
            return;
        }
        LevelPage::onPlay(sender);
    }
};

// ============================================================================
// SliderTouchLogic: Slider Limit Bypass (horizontal & vertical + thumb activate)
// ============================================================================
class $modify(AxisSliderTouchLogicHook, SliderTouchLogic) {
    void ccTouchMoved(CCTouch* touch, CCEvent* event) {
        if (Config::get().getBool("bypass.slider_limit", false) && m_thumb && m_slider && touch) {
            auto pos = this->convertToNodeSpace(touch->getLocation());
            if (m_thumb->m_vertical) {
                m_thumb->setPositionY(pos.y);
            } else {
                m_thumb->setPositionX(pos.x);
            }
            m_slider->updateBar();
            m_thumb->activate();
            return;
        }
        SliderTouchLogic::ccTouchMoved(touch, event);
    }
};

// ============================================================================
// CCTextInputNode: Text Length & Character Filter Bypass (proper save/restore)
// ============================================================================
class $modify(AxisTextInputHook, CCTextInputNode) {
    bool onTextFieldInsertText(cocos2d::CCTextFieldTTF* sender, char const* text, int nLen, cocos2d::enumKeyCodes keyCodes) {
        if (!Config::get().getBool("bypass.text_length", false)) {
            return CCTextInputNode::onTextFieldInsertText(sender, text, nLen, keyCodes);
        }

        auto origAllowed = m_allowedChars;
        int origLimit = m_maxLabelLength;

        if (text) {
            m_allowedChars = text;
        }
        m_maxLabelLength = static_cast<int>(getString().size()) + nLen + 64;

        bool ret = CCTextInputNode::onTextFieldInsertText(sender, text, nLen, keyCodes);

        m_allowedChars = origAllowed;
        m_maxLabelLength = origLimit;
        return ret;
    }
};

// ============================================================================
// CCTransitionFade: No Transition & Transition Customiser duration
// ============================================================================
class $modify(AxisTransitionHook, CCTransitionFade) {
    static CCTransitionFade* create(float duration, CCScene* scene) {
        auto& cfg = Config::get();
        if (cfg.getBool("universal.no_transition", false)) {
            duration = 0.0f;
        } else if (cfg.getBool("universal.transition_customiser", false)) {
            duration = std::clamp(cfg.getFloat("universal.transition_customiser.duration", 0.5f), 0.0f, 5.0f);
        }
        return CCTransitionFade::create(duration, scene);
    }
};

// ============================================================================
// FMODAudioEngine: No Music Fade Out & Analysis Audio Suppression
// ============================================================================
class $modify(AxisFMODAudioHook, FMODAudioEngine) {
    void fadeOutMusic(float duration, int channel) {
        if (Config::get().getBool("universal.no_music_fade_out", false)) {
            return;
        }
        FMODAudioEngine::fadeOutMusic(duration, channel);
    }

    int playEffect(std::string path) {
        return FMODAudioEngine::playEffect(std::move(path));
    }

    int playEffect(std::string path, float speed, float unknown, float volume) {
        return FMODAudioEngine::playEffect(std::move(path), speed, unknown, volume);
    }

    int playEffectAdvanced(
        std::string path, float speed, float unknown, float volume, float pitch,
        bool fastFourierTransform, bool reverb, int startMillis, int endMillis,
        int fadeIn, int fadeOut, bool loopEnabled, int effectID, bool override,
        bool noPreload, int channelID, int uniqueID, float minInterval, int sfxGroup
    ) {
        return FMODAudioEngine::playEffectAdvanced(
            std::move(path), speed, unknown, volume, pitch,
            fastFourierTransform, reverb, startMillis, endMillis,
            fadeIn, fadeOut, loopEnabled, effectID, override,
            noPreload, channelID, uniqueID, minInterval, sfxGroup
        );
    }

    void playMusic(std::string path, bool shouldLoop, float fadeInTime, int channel) {
        FMODAudioEngine::playMusic(std::move(path), shouldLoop, fadeInTime, channel);
    }

    void loadAndPlayMusic(std::string path, unsigned int time, int musicID) {
        FMODAudioEngine::loadAndPlayMusic(std::move(path), time, musicID);
    }
};

// ============================================================================
// RewardUnlockLayer: Fast Chests
// ============================================================================
class $modify(AxisRewardUnlockHook, RewardUnlockLayer) {
    struct Fields {
        bool m_fastChestsArmed = false;
        bool m_fastChestsRewardDone = false;
        bool m_fastChestsEffectPlayed = false;
        bool m_fastChestsCloseScheduled = false;
    };

    void onFastChestsClose() {
        m_fields->m_fastChestsArmed = false;
        this->showCloseButton();
    }

    // The reveal (the chest open, the reward pops and the CurrencyRewardLayer
    // that applies the orbs) runs once per chest. Two paths can start it: this
    // hook's fast collect and the game's own flow after the early close. The
    // latch drops the second start, so the animation plays once and the reward
    // is added to the save once.
    void playRewardEffect() {
        if (Config::get().getBool("universal.fast_chests", false)) {
            if (m_fields->m_fastChestsEffectPlayed) {
                return;
            }
            m_fields->m_fastChestsEffectPlayed = true;
        }
        RewardUnlockLayer::playRewardEffect();
    }

    // The chest reveal in showCollectReward is a sequence of timed steps on this
    // layer (playRewardEffect -> step2 -> step3 -> showCloseButton). Fast Chests
    // cannot raise an action speed: cocos2d-x has no CCActionManager::setSpeed,
    // and the shared director action manager would speed the whole game.
    // So it skips the reveal and jumps straight to the game's own showCloseButton().
    //
    // playRewardEffect() reads m_rewardItem, which the stock function stores right
    // before it calls the effect. Calling the effect without that store crashed on
    // Android (SIGSEGV in playRewardEffect + 0x44, fault at 0x40: a null reward item),
    // so the fast path keeps the stock gate and the stock store, and it starts the
    // effect only on a live layer that is still the one held by its page.
    bool showCollectReward(GJRewardItem* item) {
        if (!Config::get().getBool("universal.fast_chests", false)) {
            return RewardUnlockLayer::showCollectReward(item);
        }

        // Same gate as the stock function: a null item, or one that does not
        // belong to this chest, goes back to the game (which returns false).
        if (!item || m_chestType != static_cast<int>(item->m_rewardType)) {
            return RewardUnlockLayer::showCollectReward(item);
        }

        // One pass per chest. The game's own path can call this again after the
        // early close; the second call must not store the item again, start the
        // effect again or schedule a second close.
        if (m_fields->m_fastChestsRewardDone) {
            return true;
        }
        m_fields->m_fastChestsRewardDone = true;

        bool const firstCollect = !m_animationPlayed;
        m_rewardItem = item;
        m_fields->m_fastChestsArmed = true;

        // Check the layer itself, not a pointer saved earlier, and only once:
        // it must be in the scene, running, with its chest built, and it must be
        // the same instance the open rewards page holds. A layer that fails any
        // of these keeps the unlock below and only loses the visual effect.
        bool const layerReady = firstCollect
            && this->getParent() != nullptr
            && this->isRunning()
            && m_chestSprite != nullptr
            && m_rewardsPage != nullptr
            && m_rewardsPage->m_openLayer == this;

        if (layerReady) {
            this->playRewardEffect();
        }

        // The reward is already granted by the server, so the unlock does not
        // depend on the effect: mark the collect and show the button right away.
        // The close is scheduled once, never twice.
        m_rewardCollected = true;
        m_animationPlayed = true;
        if (!m_fields->m_fastChestsCloseScheduled) {
            m_fields->m_fastChestsCloseScheduled = true;
            this->runAction(CCSequence::create(
                CCDelayTime::create(0.01f),
                CCCallFunc::create(this, callfunc_selector(AxisRewardUnlockHook::onFastChestsClose)),
                nullptr));
        }
        return true;
    }

    void showCloseButton() {
        if (m_fields->m_fastChestsArmed) {
            m_fields->m_fastChestsArmed = false;
        }
        RewardUnlockLayer::showCloseButton();
    }
};

// Compact Lists hooks live in src/Hacks/EPL/CompactLists.cpp (EPL-2.0)

// ============================================================================
// GJListLayer: Transparent Lists
// ============================================================================
class $modify(AxisListLayerHook, GJListLayer) {
    bool init(BoomListView* list, char const* title, ccColor4B color, float width, float height, int type) {
        if (Config::get().getBool("universal.transparent_lists", false)) {
            color.a = 0;
        }
        return GJListLayer::init(list, title, color, width, height, type);
    }
};

// ============================================================================
// MenuGameLayer: Main Menu Play & Custom Background
// ============================================================================
class $modify(AxisMenuGameLayerHook, MenuGameLayer) {
    void tryJump(float dt) {
        if (Config::get().getBool("universal.main_menu_play", false)) {
            return; // Disable auto-jump so user can control the icon
        }
        MenuGameLayer::tryJump(dt);
    }

    bool ccTouchBegan(CCTouch* touch, CCEvent* event) {
        if (Config::get().getBool("universal.main_menu_play", false) && m_playerObject && !m_playerObject->m_isSpider) {
            m_playerObject->pushButton(PlayerButton::Jump);
            m_playerObject->releaseButton(PlayerButton::Jump);
            return true;
        }
        return MenuGameLayer::ccTouchBegan(touch, event);
    }

    void update(float dt) {
        MenuGameLayer::update(dt);

        if (Config::get().getBool("universal.custom_bg", false) && m_backgroundSprite) {
            auto c = Config::get().getColor("universal.custom_bg.color", {1.0f, 1.0f, 1.0f, 1.0f});
            m_backgroundSprite->setColor({
                static_cast<GLubyte>(std::clamp(c[0] * 255.0f, 0.0f, 255.0f)),
                static_cast<GLubyte>(std::clamp(c[1] * 255.0f, 0.0f, 255.0f)),
                static_cast<GLubyte>(std::clamp(c[2] * 255.0f, 0.0f, 255.0f))
            });
        }
    }
};

// ============================================================================
// MenuLayer: Hide Menu Snow
// ============================================================================
class $modify(AxisMenuLayerInterfaceHook, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        if (Config::get().getBool("interface.hide_menu_snow", false)) {
            if (auto* children = this->getChildren()) {
                for (unsigned int i = 0; i < children->count(); ++i) {
                    if (auto* snow = typeinfo_cast<CCParticleSnow*>(children->objectAtIndex(i))) {
                        snow->setVisible(false);
                    }
                }
            }
        }
        return true;
    }
};

// ============================================================================
// CreatorLayer: Custom Background & Hide RobsVault Shortcut
// ============================================================================
class $modify(AxisCreatorLayerHook, CreatorLayer) {
    bool init() {
        if (!CreatorLayer::init()) return false;

        if (Config::get().getBool("universal.custom_bg", false)) {
            if (auto* bg = typeinfo_cast<CCSprite*>(this->getChildByID("background"))) {
                auto c = Config::get().getColor("universal.custom_bg.color", {1.0f, 1.0f, 1.0f, 1.0f});
                bg->setColor({
                    static_cast<GLubyte>(std::clamp(c[0] * 255.0f, 0.0f, 255.0f)),
                    static_cast<GLubyte>(std::clamp(c[1] * 255.0f, 0.0f, 255.0f)),
                    static_cast<GLubyte>(std::clamp(c[2] * 255.0f, 0.0f, 255.0f))
                });
            }
        }
        if (Config::get().getBool("interface.hide_robsvault", false)) {
            if (auto* vaultBtn = this->getChildByIDRecursive("vault-button")) {
                vaultBtn->setVisible(false);
            }
        }
        return true;
    }
};

// ============================================================================
// OptionsLayer & PauseLayer: Allow Low Volume
// ============================================================================
class $modify(AxisOptionsLayerVolumeHook, OptionsLayer) {
    void musicSliderChanged(CCObject* sender) {
        OptionsLayer::musicSliderChanged(sender);
        if (Config::get().getBool("universal.allow_low_volume", false)) {
            if (auto* thumb = typeinfo_cast<SliderThumb*>(sender)) {
                if (auto* fmod = FMODAudioEngine::sharedEngine()) {
                    float orig = fmod->getBackgroundMusicVolume();
                    float val = thumb->getValue();
                    fmod->setBackgroundMusicVolume(val);
                    if (orig <= 0.0f && val > 0.0f) {
                        GameManager::sharedState()->playMenuMusic();
                    }
                }
            }
        }
    }

    void sfxSliderChanged(CCObject* sender) {
        OptionsLayer::sfxSliderChanged(sender);
        if (Config::get().getBool("universal.allow_low_volume", false)) {
            if (auto* thumb = typeinfo_cast<SliderThumb*>(sender)) {
                if (auto* fmod = FMODAudioEngine::sharedEngine()) {
                    fmod->setEffectsVolume(thumb->getValue());
                }
            }
        }
    }
};

class $modify(AxisPauseLayerVolumeHook, PauseLayer) {
    void musicSliderChanged(CCObject* sender) {
        PauseLayer::musicSliderChanged(sender);
        if (Config::get().getBool("universal.allow_low_volume", false)) {
            if (auto* thumb = typeinfo_cast<SliderThumb*>(sender)) {
                if (auto* fmod = FMODAudioEngine::sharedEngine()) {
                    fmod->setBackgroundMusicVolume(thumb->getValue());
                }
            }
        }
    }

    void sfxSliderChanged(CCObject* sender) {
        PauseLayer::sfxSliderChanged(sender);
        if (Config::get().getBool("universal.allow_low_volume", false)) {
            if (auto* thumb = typeinfo_cast<SliderThumb*>(sender)) {
                if (auto* fmod = FMODAudioEngine::sharedEngine()) {
                    fmod->setEffectsVolume(thumb->getValue());
                }
            }
        }
    }
};

} // namespace axis::hacks
