#include "Hacks.hpp"
#include "FrameCounter.hpp"
#include "../Core/Config.hpp"

#include <Geode/Geode.hpp>
#include <Geode/modify/CCCircleWave.hpp>
#include <Geode/modify/CCMotionStreak.hpp>
#include <Geode/modify/CCParticleSystemQuad.hpp>
#include <Geode/modify/DrawGridLayer.hpp>
#include <Geode/modify/EditLevelLayer.hpp>
#ifndef GEODE_IS_WINDOWS
#include <Geode/modify/EditorOptionsLayer.hpp>
#endif
#include <Geode/modify/EditorPauseLayer.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <Geode/modify/EffectGameObject.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/GameObject.hpp>
#include <Geode/modify/GameSettingsLayer.hpp>
#include <Geode/modify/HardStreak.hpp>
#include <Geode/modify/LevelEditorLayer.hpp>
#include <Geode/modify/LevelInfoLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/ShaderLayer.hpp>
#include <Geode/modify/ShareLevelLayer.hpp>
#include <Geode/modify/SongSelectNode.hpp>
#include <Geode/modify/UILayer.hpp>

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

using namespace geode::prelude;
using axis::core::Config;

namespace axis::hacks {

// ============================================================================
// LevelInfoLayer: Copy Hack (save/restore password) & Auto Song Download
// ============================================================================
class $modify(AxisLevelInfoLayerHook, LevelInfoLayer) {
    bool init(GJGameLevel* level, bool challenge) {
        if (!level) return LevelInfoLayer::init(level, challenge);
        auto origPass = level->m_password;
        if (Config::get().getBool("creator.copy_hack", false)) {
            level->m_password = 1;
        }
        bool ret = LevelInfoLayer::init(level, challenge);
        level->m_password = origPass;
        return ret;
    }

    void levelDownloadFinished(GJGameLevel* level) {
        if (level) {
            auto origPass = level->m_password;
            if (Config::get().getBool("creator.copy_hack", false)) {
                level->m_password = 1;
            }
            LevelInfoLayer::levelDownloadFinished(level);
            level->m_password = origPass;
        } else {
            LevelInfoLayer::levelDownloadFinished(level);
        }

        if (Config::get().getBool("level.auto_song_download", false)) {
            if (m_songWidget && m_songWidget->m_downloadBtn && m_songWidget->m_downloadBtn->isVisible()) {
                m_songWidget->m_downloadBtn->activate();
            }
        }
    }

    void tryCloneLevel(CCObject* sender) {
        if (m_level && Config::get().getBool("creator.copy_hack", false)) {
            auto origPass = m_level->m_password;
            m_level->m_password = 1;
            LevelInfoLayer::tryCloneLevel(sender);
            m_level->m_password = origPass;
            return;
        }
        LevelInfoLayer::tryCloneLevel(sender);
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
// PauseLayer & EditorPauseLayer: Native Level Edit, Hide Pause Menu,
// Confirm Exit / Restart / Full Reset / Practice / Normal (with recursion guards)
// ============================================================================
class $modify(AxisPauseLayerHook, PauseLayer) {
    struct Fields {
        bool m_confirmQuit = false;
        bool m_confirmRestart = false;
        bool m_confirmRestartFull = false;
        bool m_confirmPractice = false;
        bool m_confirmNormal = false;
        bool m_pauseHidden = false;
        GLubyte m_savedBgOpacity = 75;
        std::vector<std::pair<CCNode*, bool>> m_savedChildVis;
        CCMenu* m_hideToggleMenu = nullptr;
        CCSprite* m_hideBg = nullptr;
        CCSprite* m_eyeOpenSpr = nullptr;
        CCSprite* m_eyeClosedSpr = nullptr;
    };

    void togglePauseMenuHidden() {
        auto* f = m_fields.self();
        if (!f->m_pauseHidden) {
            f->m_pauseHidden = true;
            f->m_savedBgOpacity = this->getOpacity();
            this->setOpacity(0);
            f->m_savedChildVis.clear();
            if (auto* children = this->getChildren()) {
                for (unsigned int i = 0; i < children->count(); ++i) {
                    auto* node = static_cast<CCNode*>(children->objectAtIndex(i));
                    if (!node || node == f->m_hideToggleMenu) continue;
                    f->m_savedChildVis.push_back({node, node->isVisible()});
                    node->setVisible(false);
                }
            }
            if (f->m_hideBg) f->m_hideBg->setOpacity(55);
            if (f->m_eyeOpenSpr) f->m_eyeOpenSpr->setVisible(false);
            if (f->m_eyeClosedSpr) {
                f->m_eyeClosedSpr->setVisible(true);
                f->m_eyeClosedSpr->setOpacity(135);
            }
        } else {
            f->m_pauseHidden = false;
            this->setOpacity(f->m_savedBgOpacity);
            if (auto* children = this->getChildren()) {
                for (auto const& entry : f->m_savedChildVis) {
                    if (entry.first && children->containsObject(entry.first)) {
                        entry.first->setVisible(entry.second);
                    }
                }
            }
            f->m_savedChildVis.clear();
            if (f->m_hideBg) f->m_hideBg->setOpacity(105);
            if (f->m_eyeOpenSpr) {
                f->m_eyeOpenSpr->setVisible(true);
                f->m_eyeOpenSpr->setOpacity(195);
            }
            if (f->m_eyeClosedSpr) f->m_eyeClosedSpr->setVisible(false);
        }
    }

    void customSetup() {
        auto* bgl = GJBaseGameLayer::get();
        GJLevelType origType{};
        bool swappedType = false;

        if (bgl && bgl->m_level && Config::get().getBool("creator.level_edit", false)) {
            origType = bgl->m_level->m_levelType;
            bgl->m_level->m_levelType = GJLevelType::Editor;
            swappedType = true;
        }

        PauseLayer::customSetup();

        if (swappedType && bgl && bgl->m_level) {
            bgl->m_level->m_levelType = origType;
        }

        auto& cfg = Config::get();
        if (cfg.getBool("interface.hide_pause_iconic", false)) {
            if (auto* btn = this->getChildByIDRecursive("icon-kit-button")) {
                btn->setVisible(false);
            }
            if (auto* btn2 = this->getChildByIDRecursive("garage-button")) {
                btn2->setVisible(false);
            }
        }

        if (cfg.getBool("cosmetic.hide_pause_menu", false) || cfg.getBool("interface.hide_pause_menu", false)) {
            auto* f = m_fields.self();
            auto* dir = CCDirector::sharedDirector();
            CCPoint btnPos{dir->getScreenRight() - 36.0f, dir->getScreenTop() - 36.0f};

            auto* toggleMenu = CCMenu::create();
            toggleMenu->setID("axis-hide-pause-menu"_spr);
            toggleMenu->setPosition({0.0f, 0.0f});
            this->addChild(toggleMenu, 999);
            f->m_hideToggleMenu = toggleMenu;

            constexpr float kDia = 28.0f;
            auto* wrap = CCNode::create();
            wrap->setContentSize({kDia, kDia});

            if (auto* bg = CCSprite::create("axis_ic_circle_bg.png"_spr)) {
                auto sz = bg->getContentSize();
                float maxD = std::max(sz.width, sz.height);
                if (maxD > 0.01f) bg->setScale(kDia / maxD);
                bg->setColor({28, 30, 44});
                bg->setOpacity(190);
                bg->setPosition({kDia * 0.5f, kDia * 0.5f});
                wrap->addChild(bg, 0);
                f->m_hideBg = bg;
            }

            if (auto* openIc = CCSprite::create("axis_ic_eye.png"_spr)) {
                auto sz = openIc->getContentSize();
                float maxD = std::max(sz.width, sz.height);
                if (maxD > 0.01f) openIc->setScale(14.0f / maxD);
                openIc->setColor({235, 238, 250});
                openIc->setOpacity(195);
                openIc->setPosition({kDia * 0.5f, kDia * 0.5f});
                wrap->addChild(openIc, 1);
                f->m_eyeOpenSpr = openIc;
            }

            if (auto* closedIc = CCSprite::create("axis_ic_eye_off.png"_spr)) {
                auto sz = closedIc->getContentSize();
                float maxD = std::max(sz.width, sz.height);
                if (maxD > 0.01f) closedIc->setScale(14.0f / maxD);
                closedIc->setColor({235, 238, 250});
                closedIc->setOpacity(135);
                closedIc->setPosition({kDia * 0.5f, kDia * 0.5f});
                closedIc->setVisible(false);
                wrap->addChild(closedIc, 1);
                f->m_eyeClosedSpr = closedIc;
            }

            auto* btn = CCMenuItemExt::createSpriteExtra(wrap, [this](CCObject*) {
                togglePauseMenuHidden();
            });
            btn->setID("axis-hide-pause-toggle"_spr);
            btn->m_scaleMultiplier = 1.08f;
            btn->setPosition(btnPos);
            toggleMenu->addChild(btn);
        }
    }

    void onTryEdit(CCObject* sender) {
        if (Config::get().getBool("creator.level_edit", false)) {
            PauseLayer::goEdit();
            return;
        }
        PauseLayer::onTryEdit(sender);
    }

    void onQuit(CCObject* sender) {
        if (!m_fields->m_confirmQuit && Config::get().getBool("level.confirm_exit", false)) {
            geode::createQuickPopup(
                "Confirm Quit",
                "Are you sure you want to <cr>exit</c> the level?",
                "Cancel", "Exit",
                [this, sender](auto*, bool btn2) {
                    if (btn2) {
                        m_fields->m_confirmQuit = true;
                        PauseLayer::onQuit(sender);
                        m_fields->m_confirmQuit = false;
                    }
                }
            );
            return;
        }
        PauseLayer::onQuit(sender);
    }

    void onRestart(CCObject* sender) {
        if (!m_fields->m_confirmRestart &&
            (Config::get().getBool("level.confirm_reset", false) || Config::get().getBool("level.confirm_restart", false))) {
            geode::createQuickPopup(
                "Confirm Restart",
                "Are you sure you want to <cr>restart</c> the level?",
                "Cancel", "Restart",
                [this, sender](auto*, bool btn2) {
                    if (btn2) {
                        m_fields->m_confirmRestart = true;
                        PauseLayer::onRestart(sender);
                        m_fields->m_confirmRestart = false;
                    }
                }
            );
            return;
        }
        PauseLayer::onRestart(sender);
    }

    void onRestartFull(CCObject* sender) {
        if (!m_fields->m_confirmRestartFull && Config::get().getBool("level.confirm_full_reset", false)) {
            geode::createQuickPopup(
                "Confirm Full Restart",
                "Are you sure you want to <cr>fully restart</c> the level from 0%?",
                "Cancel", "Restart",
                [this, sender](auto*, bool btn2) {
                    if (btn2) {
                        m_fields->m_confirmRestartFull = true;
                        PauseLayer::onRestartFull(sender);
                        m_fields->m_confirmRestartFull = false;
                    }
                }
            );
            return;
        }
        PauseLayer::onRestartFull(sender);
    }

    void onPracticeMode(CCObject* sender) {
        if (!m_fields->m_confirmPractice && Config::get().getBool("level.confirm_practice", false)) {
            geode::createQuickPopup(
                "Confirm Practice",
                "Are you sure you want to enter <cg>Practice Mode</c>?",
                "Cancel", "Practice",
                [this, sender](auto*, bool btn2) {
                    if (btn2) {
                        m_fields->m_confirmPractice = true;
                        PauseLayer::onPracticeMode(sender);
                        m_fields->m_confirmPractice = false;
                    }
                }
            );
            return;
        }
        PauseLayer::onPracticeMode(sender);
    }

    void onNormalMode(CCObject* sender) {
        if (!m_fields->m_confirmNormal && Config::get().getBool("level.confirm_normal", false)) {
            geode::createQuickPopup(
                "Confirm Normal Mode",
                "Are you sure you want to exit <cg>Practice Mode</c>?",
                "Cancel", "Normal",
                [this, sender](auto*, bool btn2) {
                    if (btn2) {
                        m_fields->m_confirmNormal = true;
                        PauseLayer::onNormalMode(sender);
                        m_fields->m_confirmNormal = false;
                    }
                }
            );
            return;
        }
        PauseLayer::onNormalMode(sender);
    }
};

class $modify(AxisEditorPauseLayerHook, EditorPauseLayer) {
    void customSetup() {
        auto* bgl = GJBaseGameLayer::get();
        GJLevelType origType{};
        bool swappedType = false;

        if (bgl && bgl->m_level && Config::get().getBool("creator.level_edit", false)) {
            origType = bgl->m_level->m_levelType;
            bgl->m_level->m_levelType = GJLevelType::Editor;
            swappedType = true;
        }

        EditorPauseLayer::customSetup();

        if (swappedType && bgl && bgl->m_level) {
            bgl->m_level->m_levelType = origType;
        }
    }
};

// ============================================================================
// EditorUI: Free Scroll, Hide UI, Custom Object Bypass (null-safe)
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

    void onNewCustomItem(CCObject* sender) {
        if (Config::get().getBool("creator.custom_object_bypass", false)) {
            if (auto* gm = GameManager::sharedState()) {
                cocos2d::CCArray* newObjs = nullptr;
                if (!m_selectedObjects || m_selectedObjects->count() == 0) {
                    if (!m_selectedObject) return;
                    newObjs = cocos2d::CCArray::createWithObject(m_selectedObject);
                } else {
                    newObjs = m_selectedObjects;
                }
                if (newObjs && newObjs->count() > 0) {
                    gm->addNewCustomObject(copyObjects(newObjs, false, false));
                    m_selectedObjectIndex = 0;
                    reloadCustomItems();
                }
                return;
            }
        }
        EditorUI::onNewCustomItem(sender);
    }
};

// ============================================================================
// LevelEditorLayer: Smooth Editor Trail
// ============================================================================
class $modify(AxisSmoothTrailLELHook, LevelEditorLayer) {
    void postUpdate(float dt) {
        if (Config::get().fast().smoothEditorTrail) {
            m_trailTimer = 0.1f;
        }
        LevelEditorLayer::postUpdate(dt);
    }
};

// ============================================================================
// SongSelectNode: Default Song Bypass
// ============================================================================
class $modify(AxisDefaultSongHook, SongSelectNode) {
    void audioPrevious(CCObject* sender) {
        if (Config::get().getBool("creator.default_song_bypass", false)) {
            m_selectedSongID = std::max(0, m_selectedSongID - 1);
            this->updateAudioLabel();
            return;
        }
        SongSelectNode::audioPrevious(sender);
    }

    void audioNext(CCObject* sender) {
        if (Config::get().getBool("creator.default_song_bypass", false)) {
            m_selectedSongID = std::max(0, m_selectedSongID + 1);
            this->updateAudioLabel();
            return;
        }
        SongSelectNode::audioNext(sender);
    }
};

// ============================================================================
// GameSettingsLayer / EditorOptionsLayer: Toolbox Button Bypass (Windows + Android)
// ============================================================================
class $modify(AxisGameSettingsToolboxHook, GameSettingsLayer) {
    void onButtonRows(CCObject* sender) {
        if (Config::get().getBool("creator.toolbox_button_bypass", false) && sender) {
            m_buttonRows = std::max(1, m_buttonRows + (sender->getTag() ? 1 : -1));
            if (m_buttonRowsLabel) {
                m_buttonRowsLabel->setString(fmt::format("{}", m_buttonRows).c_str());
            }
            return;
        }
        GameSettingsLayer::onButtonRows(sender);
    }

    void onButtonsPerRow(CCObject* sender) {
        if (Config::get().getBool("creator.toolbox_button_bypass", false) && sender) {
            m_buttonsPerRow = std::max(1, m_buttonsPerRow + (sender->getTag() ? 1 : -1));
            if (m_buttonsPerRowLabel) {
                m_buttonsPerRowLabel->setString(fmt::format("{}", m_buttonsPerRow).c_str());
            }
            return;
        }
        GameSettingsLayer::onButtonsPerRow(sender);
    }
};

#ifndef GEODE_IS_WINDOWS
class $modify(AxisToolboxBypassHook, EditorOptionsLayer) {
    void onButtonRows(CCObject* sender) {
        if (Config::get().getBool("creator.toolbox_button_bypass", false) && sender) {
            m_buttonRows = std::max(1, m_buttonRows + (sender->getTag() ? 1 : -1));
            if (m_buttonRowsLabel) {
                m_buttonRowsLabel->setString(fmt::format("{}", m_buttonRows).c_str());
            }
            return;
        }
        EditorOptionsLayer::onButtonRows(sender);
    }

    void onButtonsPerRow(CCObject* sender) {
        if (Config::get().getBool("creator.toolbox_button_bypass", false) && sender) {
            m_buttonsPerRow = std::max(1, m_buttonsPerRow + (sender->getTag() ? 1 : -1));
            if (m_buttonsPerRowLabel) {
                m_buttonsPerRowLabel->setString(fmt::format("{}", m_buttonsPerRow).c_str());
            }
            return;
        }
        EditorOptionsLayer::onButtonsPerRow(sender);
    }
};
#endif

// ============================================================================
// DrawGridLayer: Hide Grid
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
// ShaderLayer: No Shaders
// ============================================================================
class $modify(AxisShaderLayerHook, ShaderLayer) {
    void performCalculations() {
        auto const& fast = Config::get().fast();
        if (fast.noShaders || fast.showLayout) {
            return;
        }
        ShaderLayer::performCalculations();
    }
};

// ============================================================================
// PlayLayer Cosmetics: No Pulse, Accurate Percentage, Show Total Attempts
// ============================================================================
class $modify(AxisCosmeticPlayLayerHook, PlayLayer) {
    void updateVisibility(float dt) {
        if (Config::get().fast().noPulse) {
            auto* fmod = FMODAudioEngine::get();
            float origPulse1 = fmod ? fmod->m_pulse1 : 0.7f;
            float origAudioScale = m_audioEffectsLayer ? m_audioEffectsLayer->m_audioScale : 0.7f;

            if (fmod) fmod->m_pulse1 = 0.7f;
            if (m_audioEffectsLayer) m_audioEffectsLayer->m_audioScale = 0.7f;

            PlayLayer::updateVisibility(dt);

            if (fmod) fmod->m_pulse1 = origPulse1;
            if (m_audioEffectsLayer) m_audioEffectsLayer->m_audioScale = origAudioScale;
            return;
        }
        PlayLayer::updateVisibility(dt);
    }

    void updateProgressbar() {
        PlayLayer::updateProgressbar();

        auto const& fast = Config::get().fast();
        if (!fast.accuratePercentage || !m_percentageLabel || !m_level) return;
        if (m_level->isPlatformer()) return;

        float pct = this->getCurrentPercent();
        if (fast.accuratePercentageBetter && m_player1 && m_levelLength > 0.0f) {
            float rawPct = (m_player1->getPositionX() / m_levelLength) * 100.0f;
            pct = std::clamp(rawPct, 0.0f, 100.0f);
            if (m_progressFill && m_progressBar) {
                auto barRect = m_progressBar->getTextureRect();
                float maxW = std::max(0.0f, barRect.size.width - 5.0f);
                m_progressFill->setTextureRect({
                    0.0f, 0.0f,
                    maxW * (pct / 100.0f),
                    barRect.size.height * 0.5f
                });
            }
        }

        int decimals = std::clamp(fast.accuratePercentageDecimals, 0, 8);
        m_percentageLabel->setString(fmt::format("{:.{}f}%", pct, decimals).c_str());
    }

    void updateAttempts() {
        PlayLayer::updateAttempts();
        if (Config::get().getBool("cosmetic.show_total_attempts", false) && m_attemptLabel && m_level) {
            m_attemptLabel->setString(fmt::format("Attempt {}", m_level->m_attempts.value()).c_str());
        }
    }
};

// ============================================================================
// GameObject: No Glow, Force Don't Fade, Force Don't Enter (FastConfig hot-path)
// ============================================================================
class $modify(AxisGameObjectHook, GameObject) {
    void customSetup() {
        GameObject::customSetup();
        auto const& fast = Config::get().fast();
        if (fast.noGlow) {
            this->m_hasNoGlow = true;
        }
        auto& cfg = Config::get();
        if (cfg.getBool("cosmetic.force_dont_fade", false)) {
            this->m_ignoreFade = true;
        }
        if (cfg.getBool("cosmetic.force_dont_enter", false)) {
            this->m_ignoreEnter = true;
        }
    }

    void playShineEffect() {
        if (isTrajectorySimulating()) {
            return;
        }
        GameObject::playShineEffect();
    }
};

class $modify(AxisTrajectoryEffectObjHook, EffectGameObject) {
    void triggerObject(GJBaseGameLayer* layer, int uniqueID, std::vector<int> const* remapKeys) {
        if (isTrajectorySimulating()) {
            return;
        }
        EffectGameObject::triggerObject(layer, uniqueID, remapKeys);
    }
};

// ============================================================================
// HardStreak: Wave Pulse Size, No Wave Pulse, No Wave Trail, Solid Wave Trail
// ============================================================================
class $modify(AxisHardStreakHook, HardStreak) {
    void addPoint(cocos2d::CCPoint point) {
        if (isTrajectorySimulating()) {
            return;
        }
        HardStreak::addPoint(point);
    }

    void updateStroke(float dt) {
        auto const& fast = Config::get().fast();
        if (fast.noWaveTrail) {
            this->setVisible(false);
            return;
        }
        if (!this->isVisible()) {
            this->setVisible(true);
        }
        if (fast.noWavePulse) {
            this->m_pulseSize = 1.0f;
        } else if (fast.wavePulseSize) {
            this->m_pulseSize = std::clamp(fast.wavePulseMult, 0.0f, 10.0f);
        }
        if (fast.solidWaveTrail) {
            this->m_isSolid = true;
            this->setBlendFunc({GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA});
        }
        HardStreak::updateStroke(dt);
    }
};

// ============================================================================
// CCMotionStreak: Trail Cutting (allocator-safe fade/segment scaling)
// ============================================================================
class $modify(AxisMotionStreakHook, cocos2d::CCMotionStreak) {
    bool initWithFade(float fade, float minSeg, float stroke, cocos2d::ccColor3B const& color, cocos2d::CCTexture2D* texture) {
        if (Config::get().getBool("cosmetic.trail_cutting", false)) {
            float rate = std::clamp(Config::get().getFloat("cosmetic.trail_cutting.rate", 1.0f), 0.1f, 10.0f);
            fade = std::max(0.01f, fade / rate);
            minSeg = std::max(0.1f, minSeg * rate);
        }
        return CCMotionStreak::initWithFade(fade, minSeg, stroke, color, texture);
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
        if (isTrajectorySimulating() ||
            ((cfg.getBool("cosmetic.no_orb_ring", false) ||
              cfg.getBool("cosmetic.no_circle_effect", false) ||
              cfg.getBool("cosmetic.no_portal_circle", false)) && PlayLayer::get())) {
            this->setVisible(false);
        }
        return true;
    }
};

// ============================================================================
// CCParticleSystemQuad: No Particles (zero-alloc FastConfig hot-path)
// ============================================================================
class $modify(AxisParticlesHook, CCParticleSystemQuad) {
    void draw() {
        auto const& fast = Config::get().fast();
        if ((fast.noParticles || fast.noParticlesClassic || fast.showLayout) && PlayLayer::get()) {
            return;
        }
        CCParticleSystemQuad::draw();
    }
};

// ============================================================================
// UILayer: Hide Pause Button, Hide Practice Buttons, Allow Pause Buffering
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

    void onPause(CCObject* sender) {
        if (Config::get().getBool("level.allow_pause_buffering", false)) {
            if (auto* pl = PlayLayer::get()) {
                uint32_t orig = pl->m_gameState.m_pauseCounter;
                pl->m_gameState.m_pauseCounter = 0;
                UILayer::onPause(sender);
                pl->m_gameState.m_pauseCounter = orig;
                return;
            }
        }
        UILayer::onPause(sender);
    }
};

// ============================================================================
// GJBaseGameLayer: Collect Coins In Practice, All Modes Platformer, No Camera Zoom
// ============================================================================
class $modify(AxisPracticeCoinsBGLHook, GJBaseGameLayer) {
    void collisionCheckObjects(PlayerObject* player, std::vector<GameObject*>* sectionObjects, int objectCount, float dt) {
        if (frame_counter::isShadowSimulating()) {
            if (!sectionObjects || !player) {
                GJBaseGameLayer::collisionCheckObjects(player, sectionObjects, objectCount, dt);
                return;
            }
            std::vector<GameObject*> filtered;
            frame_counter::filterShadowCollisionObjects(this, player, sectionObjects, objectCount, &filtered);
            GJBaseGameLayer::collisionCheckObjects(
                player,
                &filtered,
                static_cast<int>(filtered.size()),
                dt
            );
            return;
        }
        if (isTrajectorySimulating()) {
            if (!sectionObjects || !player) {
                GJBaseGameLayer::collisionCheckObjects(player, sectionObjects, objectCount, dt);
                return;
            }
            std::vector<GameObject*> filtered;
            filterTrajectoryCollisionObjects(this, player, sectionObjects, objectCount, &filtered);
            GJBaseGameLayer::collisionCheckObjects(
                player,
                &filtered,
                static_cast<int>(filtered.size()),
                dt
            );
            return;
        }

        auto const& fast = Config::get().fast();

        if (!frame_counter::isBaselineStepping() && m_isPracticeMode && fast.collectCoinsPractice && sectionObjects && player) {
            int count = std::clamp(objectCount, 0, static_cast<int>(sectionObjects->size()));
            auto playerRect = player->getObjectRect();
            for (int i = 0; i < count; ++i) {
                auto* obj = sectionObjects->at(i);
                if (obj && (obj->m_objectType == GameObjectType::SecretCoin || obj->m_objectType == GameObjectType::UserCoin)) {
                    if (playerRect.intersectsRect(obj->getObjectRect())) {
                        if (auto* effectObj = typeinfo_cast<EffectGameObject*>(obj)) {
                            this->pickupItem(effectObj);
                        }
                    }
                }
            }
        }

        GJBaseGameLayer::collisionCheckObjects(player, sectionObjects, objectCount, dt);

        if (m_isPlatformer && fast.allModesPlatformer && sectionObjects && player) {
            int count = std::clamp(objectCount, 0, static_cast<int>(sectionObjects->size()));
            auto playerRect = player->getObjectRect();
            for (int i = 0; i < count; ++i) {
                auto* obj = sectionObjects->at(i);
                if (!obj || obj->m_isDecoration || obj->m_isDecoration2 || obj->m_shouldDeactivate) {
                    continue;
                }
                if (obj->m_objectType != GameObjectType::WavePortal && obj->m_objectType != GameObjectType::SwingPortal) {
                    continue;
                }
                auto* eff = typeinfo_cast<EffectGameObject*>(obj);
                if (!eff) continue;

                bool intersects = false;
                if (obj->m_orientedBox && player->m_orientedBox) {
                    intersects = obj->m_orientedBox->overlaps(player->m_orientedBox);
                } else {
                    intersects = playerRect.intersectsRect(obj->getObjectRect());
                }

                if (intersects && this->canBeActivatedByPlayer(player, eff)) {
                    this->playerWillSwitchMode(player, obj);
                    this->switchToFlyMode(player, obj, false, static_cast<int>(obj->m_objectType));
                    obj->playShineEffect();
                }
            }
        }
    }

    void updateZoom(float zoom, float duration, int easing, float rate, int uniqueID, int controlID) {
        if (Config::get().getBool("cosmetic.no_camera_zoom", false)) {
            return;
        }
        GJBaseGameLayer::updateZoom(zoom, duration, easing, rate, uniqueID, controlID);
    }
};

} // namespace axis::hacks
