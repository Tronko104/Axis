#include "Hacks.hpp"
#include "../Core/Config.hpp"
#include "../UI/Menu.hpp"

#include <Geode/Geode.hpp>
#include <Geode/modify/CCScheduler.hpp>
#include <Geode/modify/CCTransitionFade.hpp>
#include <Geode/modify/CCTextInputNode.hpp>
#include <Geode/modify/CreatorLayer.hpp>
#include <Geode/modify/FMODAudioEngine.hpp>
#include <Geode/modify/GJListLayer.hpp>
#include <Geode/modify/GameLevelManager.hpp>
#include <Geode/modify/GameManager.hpp>
#include <Geode/modify/GameStatsManager.hpp>
#include <Geode/modify/GameToolbox.hpp>
#include <Geode/modify/LevelPage.hpp>
#include <Geode/modify/MenuGameLayer.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/OptionsLayer.hpp>
#include <Geode/modify/SliderTouchLogic.hpp>

#include <algorithm>
#include <cmath>

using namespace geode::prelude;
using axis::core::Config;

namespace axis::hacks {

static float s_lastAppliedFps = -1.0f;
static bool s_lastAppliedUnlockFps = false;
static bool s_lastAppliedVsync = false;

void updateDisplayAndSpeedhack(float /*dt*/) {
    auto& cfg = Config::get();

    // 1. FPS Unlock & VSync sync
    bool unlockFps = cfg.getBool("display.unlock_fps", true);
    float targetFps = std::clamp(static_cast<float>(cfg.getInt("display.fps", 120)), 10.0f, 3600.0f);
    bool vsync = cfg.getBool("display.vsync", false);

    if (unlockFps != s_lastAppliedUnlockFps || std::abs(targetFps - s_lastAppliedFps) > 0.01f || vsync != s_lastAppliedVsync) {
        s_lastAppliedUnlockFps = unlockFps;
        s_lastAppliedFps = targetFps;
        s_lastAppliedVsync = vsync;

        if (auto* dir = CCDirector::sharedDirector()) {
            double interval = unlockFps ? (1.0 / static_cast<double>(targetFps)) : (1.0 / 60.0);
            dir->setAnimationInterval(interval);
        }
        if (auto* gm = GameManager::sharedState()) {
            gm->setGameVariable("0030", vsync);
        }
    }

    // 2. Speedhack Audio & Pitch Shifter sync
    if (auto* fmod = FMODAudioEngine::sharedEngine()) {
        float pitch = 1.0f;
        if (cfg.getBool("speedhack.enabled", false) && cfg.getBool("speedhack.audio", true)) {
            pitch *= std::clamp(cfg.getFloat("speedhack.speed", 0.4f), 0.01f, 100.0f);
        }
        if (cfg.getBool("universal.pitch_shifter", false)) {
            float semitones = std::clamp(cfg.getFloat("universal.pitch_shifter.semitones", 0.0f), -24.0f, 24.0f);
            pitch *= std::pow(2.0f, semitones / 12.0f);
        }

        if (fmod->m_globalChannel) {
            FMOD::ChannelGroup* masterGroup = nullptr;
            if (fmod->m_system && fmod->m_system->getMasterChannelGroup(&masterGroup) == FMOD_OK && masterGroup) {
                masterGroup->setPitch(pitch);
            }
        }
    }
}

// ============================================================================
// CCScheduler: Speedhack + Lock Delta + Display/Audio sync
// ============================================================================
class $modify(AxisSchedulerHook, CCScheduler) {
    void update(float dt) {
        auto& cfg = Config::get();

        // Initialize session timer once
        auto& rt = getRuntimeState();
        if (rt.sessionStartTime <= 0.0) {
            rt.sessionStartTime = 1.0;
        } else {
            rt.sessionStartTime += static_cast<double>(dt);
        }

        updateDisplayAndSpeedhack(dt);

        // Display: Lock Delta
        if (cfg.getBool("display.lock_delta", false)) {
            float fps = std::clamp(static_cast<float>(cfg.getInt("display.fps", 120)), 30.0f, 3600.0f);
            dt = 1.0f / fps;
        }

        // Speedhack
        if (cfg.getBool("speedhack.enabled", false)) {
            float speed = std::clamp(cfg.getFloat("speedhack.speed", 0.4f), 0.01f, 100.0f);
            dt *= speed;
        }

        CCScheduler::update(dt);
    }
};

// ============================================================================
// GameManager: Unlock Icons, Colors, Vaults, Keymaster, Practice Music
// ============================================================================
class $modify(AxisGameManagerHook, GameManager) {
    bool isIconUnlocked(int id, IconType type) {
        if (Config::get().getBool("bypass.unlock_icons", false)) {
            return true;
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
            std::string k(key);
            // Vaults & Chamberlain
            if (Config::get().getBool("bypass.unlock_vaults", false)) {
                if (k == "4" || k == "5" || k == "7" || k == "8" || k == "9") {
                    return true;
                }
            }
            // Keymaster & basement doors
            if (Config::get().getBool("bypass.keymaster", false)) {
                if (k == "8" || k == "9" || k == "10" || k == "13" || k == "14" || k == "15") {
                    return true;
                }
            }
            // Challenge Level unlock
            if (Config::get().getBool("bypass.challenge", false)) {
                if (k == "12" || k == "13") {
                    return true;
                }
            }
            // Treasure Room & Shops
            if (Config::get().getBool("bypass.treasure_room", false) || Config::get().getBool("bypass.unlock_shops", false)) {
                if (k == "11" || k == "20" || k == "34" || k == "35") {
                    return true;
                }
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
        if (Config::get().getBool("bypass.unlock_icons", false)) {
            return true;
        }
        // Item 16 = Music Customiser, Item 17 = Practice Music Sync
        if (type == UnlockType::GJItem && id == 16 && Config::get().getBool("bypass.music_unlocker", false)) {
            return true;
        }
        if (type == UnlockType::GJItem && id == 17 &&
            (Config::get().getBool("level.practice_music", false) || Config::get().getBool("cosmetic.practice_music", false))) {
            return true;
        }
        if (Config::get().getBool("bypass.unlock_shops", false)) {
            return true;
        }
        return GameStatsManager::isItemUnlocked(type, id);
    }

    int getStat(char const* key) {
        int val = GameStatsManager::getStat(key);
        if (key) {
            std::string k(key);
            // Stat "12" = user coins (Vault requires 10), "13" = diamonds (Challenge requires 200), "21" = demon keys (Treasure room requires 5)
            if (k == "12" && Config::get().getBool("bypass.unlock_vaults", false)) {
                return std::max(val, 100);
            }
            if (k == "13" && (Config::get().getBool("bypass.challenge", false) || Config::get().getBool("bypass.unlock_shops", false))) {
                return std::max(val, 1000);
            }
            if (k == "21" && Config::get().getBool("bypass.treasure_room", false)) {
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
// SliderTouchLogic: Slider Limit Bypass
// ============================================================================
class $modify(AxisSliderTouchLogicHook, SliderTouchLogic) {
    void ccTouchMoved(CCTouch* touch, CCEvent* event) {
        if (Config::get().getBool("bypass.slider_limit", false) && m_thumb) {
            auto pos = this->convertTouchToNodeSpace(touch);
            if (m_slider) {
                float width = m_length > 0.0f ? m_length : 200.0f;
                float val = (pos.x + (width * 0.5f)) / width;
                m_thumb->setPosition({pos.x, m_thumb->getPositionY()});
                m_thumb->setValue(val);
                if (m_activateThumb) {
                    m_slider->updateBar();
                }
                return;
            }
        }
        SliderTouchLogic::ccTouchMoved(touch, event);
    }
};

// ============================================================================
// CCTextInputNode: Text Length & Character Filter Bypass
// ============================================================================
class $modify(AxisTextInputHook, CCTextInputNode) {
    void updateLabel(gd::string str) {
        if (Config::get().getBool("bypass.text_length", false)) {
            this->m_maxLabelLength = 99999;
            this->m_allowedChars = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.,-!?:;()[]{}<>_+=/*\\|@#$%^&*~`'\" ";
        }
        CCTextInputNode::updateLabel(str);
    }
};

// ============================================================================
// CCTransitionFade: No Transition
// ============================================================================
class $modify(AxisTransitionHook, CCTransitionFade) {
    static CCTransitionFade* create(float duration, CCScene* scene) {
        if (Config::get().getBool("universal.no_transition", false)) {
            duration = 0.0f;
        }
        return CCTransitionFade::create(duration, scene);
    }
};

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
// MenuGameLayer: Immortal Icons & Menu Gameplay
// ============================================================================
class $modify(AxisMenuGameLayerHook, MenuGameLayer) {
    void destroyPlayer() {
        if (Config::get().getBool("universal.immortal_icons", false)) {
            return;
        }
        MenuGameLayer::destroyPlayer();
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
// CreatorLayer: Custom Background & TransparentBG
// ============================================================================
// CreatorLayer: Custom Background & TransparentBG
// ============================================================================
class $modify(AxisCreatorLayerHook, CreatorLayer) {
    bool init() {
        if (!CreatorLayer::init()) return false;

        if (Config::get().getBool("universal.transparent_bg", false) || Config::get().getBool("universal.custom_bg", false)) {
            if (auto* bg = typeinfo_cast<CCSprite*>(this->getChildByID("background"))) {
                if (Config::get().getBool("universal.custom_bg", false)) {
                    auto c = Config::get().getColor("universal.custom_bg.color", {1.0f, 1.0f, 1.0f, 1.0f});
                    bg->setColor({
                        static_cast<GLubyte>(std::clamp(c[0] * 255.0f, 0.0f, 255.0f)),
                        static_cast<GLubyte>(std::clamp(c[1] * 255.0f, 0.0f, 255.0f)),
                        static_cast<GLubyte>(std::clamp(c[2] * 255.0f, 0.0f, 255.0f))
                    });
                } else {
                    bg->setColor({255, 255, 255});
                }
            }
        }
        return true;
    }
};

// ============================================================================
// OptionsLayer: Allow Low Volume
// ============================================================================
class $modify(AxisOptionsLayerVolumeHook, OptionsLayer) {
    void musicSliderChanged(CCObject* sender) {
        OptionsLayer::musicSliderChanged(sender);
        if (Config::get().getBool("universal.allow_low_volume", false)) {
            if (auto* thumb = typeinfo_cast<SliderThumb*>(sender)) {
                if (auto* fmod = FMODAudioEngine::sharedEngine()) {
                    fmod->setBackgroundMusicVolume(thumb->getValue());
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

// ============================================================================
// GameToolbox: Short Numbers / No Short Numbers
// ============================================================================
class $modify(AxisGameToolboxHook, GameToolbox) {
    static gd::string intToShortString(int value) {
        if (!Config::get().getBool("universal.short_numbers", false)) {
            return fmt::format("{}", value);
        }
        return GameToolbox::intToShortString(value);
    }
};

} // namespace axis::hacks

