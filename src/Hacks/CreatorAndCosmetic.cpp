#include "Hacks.hpp"
#include "../Core/Config.hpp"

#include <Geode/Geode.hpp>
#include <Geode/modify/CCCircleWave.hpp>
#include <Geode/modify/CCParticleSystemQuad.hpp>
#include <Geode/modify/DrawGridLayer.hpp>
#include <Geode/modify/EditLevelLayer.hpp>
#include <Geode/modify/EditorPauseLayer.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/GameObject.hpp>
#include <Geode/modify/HardStreak.hpp>
#include <Geode/modify/LevelEditorLayer.hpp>
#include <Geode/modify/LevelInfoLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/ShareLevelLayer.hpp>
#include <Geode/modify/UILayer.hpp>

#include <algorithm>
#include <cmath>

using namespace geode::prelude;
using axis::core::Config;

namespace axis::hacks {

// ============================================================================
// LevelInfoLayer: Copy Hack
// ============================================================================
class $modify(AxisLevelInfoLayerHook, LevelInfoLayer) {
    bool init(GJGameLevel* level, bool challenge) {
        if (level && Config::get().getBool("creator.copy_hack", false)) {
            level->m_password = 1;
        }
        return LevelInfoLayer::init(level, challenge);
    }
};

// ============================================================================
// EditLevelLayer & ShareLevelLayer: Verify Hack & No C Mark
// ============================================================================
class $modify(AxisEditLevelLayerHook, EditLevelLayer) {
    bool init(GJGameLevel* level) {
        if (level) {
            if (Config::get().getBool("creator.verify_hack", false)) {
                level->m_isVerifiedRaw = true;
                level->m_isVerified = true;
            }
            if (Config::get().getBool("creator.no_c_mark", false)) {
                level->m_originalLevel = 0;
            }
        }
        return EditLevelLayer::init(level);
    }
};

class $modify(AxisShareLevelLayerHook, ShareLevelLayer) {
    bool init(GJGameLevel* level) {
        if (level) {
            if (Config::get().getBool("creator.verify_hack", false)) {
                level->m_isVerifiedRaw = true;
                level->m_isVerified = true;
            }
            if (Config::get().getBool("creator.no_c_mark", false)) {
                level->m_originalLevel = 0;
            }
        }
        return ShareLevelLayer::init(level);
    }
};

// ============================================================================
// PauseLayer: Level Edit, Hide Pause Menu, Confirm Quit/Restart/Practice
// ============================================================================
class $modify(AxisPauseLayerHook, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();

        // Creator: Level Edit button on any level if missing
        if (Config::get().getBool("creator.level_edit", false)) {
            if (auto* pl = PlayLayer::get()) {
                if (pl->m_level && pl->m_level->m_levelType != GJLevelType::Editor) {
                    if (auto* menu = this->getChildByID("center-button-menu")) {
                        if (!menu->getChildByID("edit-button")) {
                            auto* spr = CCSprite::createWithSpriteFrameName("GJ_editBtn_001.png");
                            if (spr) {
                                spr->setScale(0.75f);
                                auto* btn = CCMenuItemSpriteExtra::create(
                                    spr, this, menu_selector(PauseLayer::onEdit)
                                );
                                btn->setID("edit-button");
                                menu->addChild(btn);
                                menu->updateLayout();
                            }
                        }
                    }
                }
            }
        }

        // Cosmetic: Hide Pause Menu
        if (Config::get().getBool("cosmetic.hide_pause_menu", false) || Config::get().getBool("interface.hide_pause_menu", false)) {
            this->setVisible(false);
        }
    }

    void onEdit(CCObject* sender) {
        if (Config::get().getBool("creator.level_edit", false)) {
            if (auto* pl = PlayLayer::get()) {
                if (pl->m_level) {
                    auto origType = pl->m_level->m_levelType;
                    pl->m_level->m_levelType = GJLevelType::Editor;
                    PauseLayer::onEdit(sender);
                    pl->m_level->m_levelType = origType;
                    return;
                }
            }
        }
        PauseLayer::onEdit(sender);
    }

    void onQuit(CCObject* sender) {
        if (Config::get().getBool("level.confirm_exit", false)) {
            geode::createQuickPopup(
                "Confirm Quit",
                "Are you sure you want to exit the level?",
                "Cancel", "Exit",
                [this, sender](auto*, bool btn2) {
                    if (btn2) {
                        PauseLayer::onQuit(sender);
                    }
                }
            );
            return;
        }
        PauseLayer::onQuit(sender);
    }

    void onRestart(CCObject* sender) {
        if (Config::get().getBool("level.confirm_reset", false) || Config::get().getBool("level.confirm_restart", false)) {
            geode::createQuickPopup(
                "Confirm Restart",
                "Are you sure you want to restart the level?",
                "Cancel", "Restart",
                [this, sender](auto*, bool btn2) {
                    if (btn2) {
                        PauseLayer::onRestart(sender);
                    }
                }
            );
            return;
        }
        PauseLayer::onRestart(sender);
    }

    void onPracticeMode(CCObject* sender) {
        if (Config::get().getBool("level.confirm_practice", false)) {
            geode::createQuickPopup(
                "Confirm Practice",
                "Are you sure you want to toggle Practice Mode?",
                "Cancel", "Confirm",
                [this, sender](auto*, bool btn2) {
                    if (btn2) {
                        PauseLayer::onPracticeMode(sender);
                    }
                }
            );
            return;
        }
        PauseLayer::onPracticeMode(sender);
    }
};

// ============================================================================
// EditorUI: Free Scroll, Hide UI, Editor Extension
// ============================================================================
class $modify(AxisEditorUIHook, EditorUI) {
    void constrainGameLayerPosition(float x, float y) {
        if (Config::get().getBool("creator.free_scroll", false)) {
            return;
        }
        EditorUI::constrainGameLayerPosition(x, y);
    }

    bool init(LevelEditorLayer* editorLayer) {
        if (!EditorUI::init(editorLayer)) return false;
        if (Config::get().getBool("creator.hide_ui", false)) {
            this->setVisible(false);
        }
        return true;
    }
};

// ============================================================================
// DrawGridLayer: Hide Grid, Hide Preview Line, Hide Trigger Lines
// ============================================================================
class $modify(AxisDrawGridLayerHook, DrawGridLayer) {
    void draw() {
        if (Config::get().getBool("creator.hide_grid", false)) {
            return;
        }
        DrawGridLayer::draw();
    }
};

// ============================================================================
// GameObject: No Glow, Force Don't Fade, Force Don't Enter
// ============================================================================
class $modify(AxisGameObjectHook, GameObject) {
    void customSetup() {
        GameObject::customSetup();
        auto& cfg = Config::get();
        if (cfg.getBool("cosmetic.no_glow", false)) {
            this->m_hasNoGlow = true;
        }
        if (cfg.getBool("cosmetic.force_dont_fade", false)) {
            this->m_ignoreFade = true;
        }
        if (cfg.getBool("cosmetic.force_dont_enter", false)) {
            this->m_ignoreEnter = true;
        }
    }
};

// ============================================================================
// HardStreak: Wave Pulse Size, No Wave Pulse, No Wave Trail, Solid Wave Trail
// ============================================================================
class $modify(AxisHardStreakHook, HardStreak) {
    void updateStroke(float dt) {
        auto& cfg = Config::get();
        if (cfg.getBool("cosmetic.no_wave_trail", false)) {
            this->setVisible(false);
            return;
        }
        if (cfg.getBool("cosmetic.no_wave_pulse", false)) {
            this->m_pulseSize = 1.0f;
        } else if (cfg.getBool("cosmetic.wave_pulse_size", false)) {
            this->m_pulseSize = std::clamp(cfg.getFloat("cosmetic.wave_pulse_size.mult", 2.1f), 0.0f, 10.0f);
        }
        if (cfg.getBool("cosmetic.solid_wave_trail", false)) {
            this->m_isSolid = true;
            this->setBlendFunc({GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA});
        }
        HardStreak::updateStroke(dt);
    }
};

// ============================================================================
// CCCircleWave: No Orb Ring / No Circle Effect / No Portal Circle
// ============================================================================
class $modify(AxisCircleWaveHook, CCCircleWave) {
    bool init(float startRadius, float endRadius, float duration, bool fadeIn, bool easeOut) {
        if (!CCCircleWave::init(startRadius, endRadius, duration, fadeIn, easeOut)) {
            return false;
        }
        auto& cfg = Config::get();
        if ((cfg.getBool("cosmetic.no_orb_ring", false) ||
             cfg.getBool("cosmetic.no_circle_effect", false) ||
             cfg.getBool("cosmetic.no_portal_circle", false)) && PlayLayer::get()) {
            this->setVisible(false);
        }
        return true;
    }
};

// ============================================================================
// CCParticleSystemQuad: No Particles
// ============================================================================
class $modify(AxisParticlesHook, CCParticleSystemQuad) {
    void draw() {
        auto& cfg = Config::get();
        if ((cfg.getBool("cosmetic.no_particles", false) || cfg.getBool("cosmetic.no_particles_classic", false)) && PlayLayer::get()) {
            return;
        }
        CCParticleSystemQuad::draw();
    }
};

// ============================================================================
// UILayer: Hide Pause Button & Hide Practice Buttons
// ============================================================================
class $modify(AxisUILayerHook, UILayer) {
    bool init(GJBaseGameLayer* gameLayer) {
        if (!UILayer::init(gameLayer)) return false;

        auto& cfg = Config::get();
        if (cfg.getBool("cosmetic.hide_pause_button", false) || cfg.getBool("interface.hide_pause_button", false)) {
            if (auto* pauseMenu = this->getChildByID("pause-button-menu")) {
                pauseMenu->setVisible(false);
            }
        }
        if (cfg.getBool("interface.hide_practice_buttons", false) && m_checkpointMenu) {
            m_checkpointMenu->setVisible(false);
        }
        return true;
    }
};

// ============================================================================
// EditorUI: Custom Object Bypass
// ============================================================================
class $modify(AxisCustomObjectBypassHook, EditorUI) {
    void onNewCustomItem(CCObject* sender) {
        if (Config::get().getBool("creator.custom_object_bypass", false)) {
            if (auto* gm = GameManager::sharedState()) {
                cocos2d::CCArray* newObjs = nullptr;
                if (!m_selectedObjects || m_selectedObjects->count() == 0) {
                    newObjs = cocos2d::CCArray::createWithObject(m_selectedObject);
                } else {
                    newObjs = m_selectedObjects;
                }
                gm->addNewCustomObject(copyObjects(newObjs, false, false));
                m_selectedObjectIndex = 0;
                reloadCustomItems();
                return;
            }
        }
        EditorUI::onNewCustomItem(sender);
    }
};

// ============================================================================
// GJBaseGameLayer: Collect Coins In Practice
// ============================================================================
class $modify(AxisPracticeCoinsBGLHook, GJBaseGameLayer) {
    void collisionCheckObjects(PlayerObject* player, gd::vector<GameObject*>* sectionObjects, int objectCount, float dt) {
        if (m_isPracticeMode &&
            (Config::get().getBool("level.collect_coins_practice", false) || Config::get().getBool("cosmetic.coins_practice", false)) &&
            sectionObjects && player) {
            for (int i = 0; i < objectCount; ++i) {
                if (i < static_cast<int>(sectionObjects->size())) {
                    auto* obj = sectionObjects->at(i);
                    if (obj && (obj->m_objectType == GameObjectType::SecretCoin || obj->m_objectType == GameObjectType::UserCoin)) {
                        if (player->getObjectRect().intersectsRect(obj->getObjectRect())) {
                            if (auto* effectObj = typeinfo_cast<EffectGameObject*>(obj)) {
                                this->pickupItem(effectObj);
                            }
                        }
                    }
                }
            }
        }
        GJBaseGameLayer::collisionCheckObjects(player, sectionObjects, objectCount, dt);
    }
};

} // namespace axis::hacks

