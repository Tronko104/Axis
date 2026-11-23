#include "Core/Config.hpp"
#include "Core/KeybindManager.hpp"
#include "Core/Localisation.hpp"
#include "Hacks/Hacks.hpp"
#include "UI/Menu.hpp"

#include <Geode/Geode.hpp>
#include <Geode/modify/AppDelegate.hpp>
#include <Geode/modify/CCKeyboardDispatcher.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/ui/OverlayManager.hpp>

#include <algorithm>

using namespace geode::prelude;
using axis::core::Config;
using axis::core::KeybindManager;
using axis::core::Localisation;
using axis::ui::Menu;

namespace {

// Draggable cross-platform floating menu button (essential for Android/iOS, optional on Desktop)
class AxisFloatingButton : public cocos2d::CCMenu {
public:
    static AxisFloatingButton* create() {
        auto* ret = new AxisFloatingButton();
        if (ret && ret->init()) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    bool init() override {
        if (!CCMenu::init()) return false;

        this->setZOrder(512);
        this->setPosition({0.0f, 0.0f});
        this->setID("axis-floating-button"_spr);

        auto* lbl = cocos2d::CCLabelBMFont::create("A", "bigFont.fnt");
        m_sprite = CircleButtonSprite::create(lbl, CircleBaseColor::Pink, CircleBaseSize::Small);
        if (!m_sprite) return false;

        auto winSize = cocos2d::CCDirector::sharedDirector()->getWinSize();
        float sx = std::clamp(Config::get().getFloat("home.floating_button.x", 42.0f), 20.0f, std::max(24.0f, winSize.width - 20.0f));
        float sy = std::clamp(Config::get().getFloat("home.floating_button.y", winSize.height * 0.5f), 20.0f, std::max(24.0f, winSize.height - 20.0f));
        m_sprite->setPosition({sx, sy});
        m_sprite->setScale(0.75f);
        m_sprite->setOpacity(110);
        m_sprite->setID("axis-floating-sprite");
        this->addChild(m_sprite);

        this->scheduleUpdate();
        return true;
    }

    bool shouldHide() const {
        if (!Config::get().getBool("home.floating_button", false)) return true;
        if (auto* pl = PlayLayer::get()) {
            if (!pl->m_isPaused && !pl->m_hasCompletedLevel) return true;
        }
        if (auto* lel = LevelEditorLayer::get()) {
            if (lel->m_playbackMode == PlaybackMode::Playing) return true;
        }
        return false;
    }

    void update(float) override {
        bool hidden = shouldHide();
        this->setVisible(!hidden);
        if (hidden || !m_sprite) return;

        float dt = CCDirector::sharedDirector()->getActualDeltaTime();
        if (m_haveReleased) {
            m_postClickTimer -= dt;
            if (m_postClickTimer <= 0.0f) {
                m_postClickTimer = 0.0f;
                m_haveReleased = false;
                m_sprite->stopAllActions();
                m_sprite->runAction(CCFadeTo::create(0.2f, 110));
            }
        }
    }

    bool ccTouchBegan(CCTouch* touch, CCEvent*) override {
        if (shouldHide() || !m_sprite) return false;
        auto touchPos = this->convertToNodeSpace(touch->getLocation());
        float radius = m_sprite->getScaledContentSize().width * 0.55f;
        if (ccpDistance(touchPos, m_sprite->getPosition()) > radius) {
            return false;
        }
        m_haveMoved = false;
        m_haveReleased = false;
        m_startPos = touchPos;
        m_sprite->stopAllActions();
        m_sprite->runAction(CCFadeTo::create(0.1f, 240));
        return true;
    }

    void ccTouchMoved(CCTouch* touch, CCEvent*) override {
        if (!m_sprite) return;
        auto touchPos = this->convertToNodeSpace(touch->getLocation());
        if (!m_haveMoved && ccpDistance(touchPos, m_startPos) < 10.0f) return;
        m_haveMoved = true;

        auto winSize = CCDirector::sharedDirector()->getWinSize();
        touchPos.x = std::clamp(touchPos.x, 16.0f, std::max(20.0f, winSize.width - 16.0f));
        touchPos.y = std::clamp(touchPos.y, 16.0f, std::max(20.0f, winSize.height - 16.0f));
        m_sprite->setPosition(touchPos);
    }

    void ccTouchEnded(CCTouch*, CCEvent*) override {
        if (!m_sprite) return;
        if (m_haveMoved) {
            auto pos = m_sprite->getPosition();
            Config::get().setFloat("home.floating_button.x", pos.x);
            Config::get().setFloat("home.floating_button.y", pos.y);
            Config::get().markDirty();
            m_sprite->stopAllActions();
            m_sprite->runAction(CCFadeTo::create(0.2f, 110));
            return;
        }
        m_haveReleased = true;
        m_postClickTimer = 1.0f;
        Menu::get().toggle();
    }

    void ccTouchCancelled(CCTouch* touch, CCEvent* event) override {
        ccTouchEnded(touch, event);
    }

    void registerWithTouchDispatcher() override {
        CCTouchDispatcher::get()->addTargetedDelegate(this, -1000, true);
    }

private:
    CCSprite* m_sprite = nullptr;
    CCPoint m_startPos{};
    bool m_haveMoved = false;
    bool m_haveReleased = false;
    float m_postClickTimer = 0.0f;
};

static bool s_floatingButtonAttached = false;

} // namespace

$on_mod(Loaded) {
    Config::get().init();
    Localisation::get().init();
    KeybindManager::get().init();
    axis::hacks::applyThreadPriority();

    // Respect Geode v5 "open-menu-keybind" setting (defaults to Tab in mod.json)
    geode::listenForKeybindSettingPresses("open-menu-keybind", [](Keybind const&, bool down, bool repeat, double) {
        if (down && !repeat) {
            if (!Menu::get().isOpen() && CCIMEDispatcher::sharedDispatcher()->hasDelegate()) {
                return;
            }
            Menu::get().toggle();
        }
    });
}

class $modify(AxisAppDelegateHook, AppDelegate) {
    void trySaveGame(bool force) {
        Config::get().flushSave(true);
        AppDelegate::trySaveGame(force);
    }
};

class $modify(AxisMenuLayerInit, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        Menu::get().init();
        axis::hacks::syncCBFSettings();

        if (!s_floatingButtonAttached) {
            if (auto* overlay = geode::OverlayManager::get()) {
                if (auto* btn = AxisFloatingButton::create()) {
                    overlay->addChild(btn, 512);
                    s_floatingButtonAttached = true;
                }
            }
        }
        return true;
    }
};

class $modify(AxisKeyboardDispatcher, CCKeyboardDispatcher) {
    bool dispatchKeyboardMSG(enumKeyCodes key, bool isKeyDown, bool isKeyRepeat, double timestamp) {
        auto& cfg = Config::get();

        // Never intercept gameplay/hack shortcuts while the user is typing in a GD text field
        bool typingInGD = CCIMEDispatcher::sharedDispatcher()->hasDelegate();

        if (isKeyDown && !isKeyRepeat && !typingInGD) {
            int kInt = static_cast<int>(key);

            // Alt Menu Hotkey (primary Tab / Geode keybind is handled by listenForKeybindSettingPresses)
            int altKey = cfg.getInt("home.shortcut.alt", 0);
            if (altKey > 0 && kInt == altKey) {
                Menu::get().toggle();
                return true;
            }

            // Icon Kit Hotkey (uses static GJGarageLayer::scene() without leaking a throwaway node)
            int iconKey = cfg.getInt("home.shortcut.iconic", 0);
            if (iconKey > 0 && kInt == iconKey && !Menu::get().isOpen()) {
                if (auto* dir = CCDirector::sharedDirector()) {
                    if (auto* scene = dir->getRunningScene(); scene && !scene->getChildByType<GJGarageLayer>(0)) {
                        if (auto* garageScene = GJGarageLayer::scene()) {
                            dir->replaceScene(CCTransitionFade::create(0.5f, garageScene));
                            return true;
                        }
                    }
                }
            }

            // Frame Stepper keys
            if (cfg.fast().frameStepper && !Menu::get().isOpen()) {
                int stepKey = cfg.getInt("level.frame_stepper.step_key", static_cast<int>(enumKeyCodes::KEY_C));
                int pauseKey = cfg.getInt("level.frame_stepper.pause_key", 0);
                if (stepKey > 0 && kInt == stepKey) {
                    axis::hacks::getRuntimeState().stepNextFrame = true;
                }
                if (pauseKey > 0 && kInt == pauseKey) {
                    auto& rt = axis::hacks::getRuntimeState();
                    rt.frameStepperPaused = !rt.frameStepperPaused;
                }
            }

            // StartPos Switcher keys
            if (cfg.getBool("level.startpos_switcher", false) && !Menu::get().isOpen()) {
                if (auto* pl = PlayLayer::get(); pl && !pl->m_isPaused) {
                    int leftKey = cfg.getInt("level.startpos_switcher.left_key", static_cast<int>(enumKeyCodes::KEY_Q));
                    int rightKey = cfg.getInt("level.startpos_switcher.right_key", static_cast<int>(enumKeyCodes::KEY_E));
                    if (leftKey > 0 && kInt == leftKey) {
                        axis::hacks::switchStartPosDelta(-1);
                        return true;
                    }
                    if (rightKey > 0 && kInt == rightKey) {
                        axis::hacks::switchStartPosDelta(1);
                        return true;
                    }
                    if (cfg.getBool("level.startpos_switcher.quick_switch", false)) {
                        int qs0 = cfg.getInt("level.startpos_switcher.qs_0", 0);
                        if (qs0 > 0 && kInt == qs0) {
                            axis::hacks::switchStartPosToIndex(-1);
                            return true;
                        }
                        for (int i = 0; i < 15; ++i) {
                            int qsk = cfg.getInt(fmt::format("level.startpos_switcher.qs_{}", i + 1), 0);
                            if (qsk > 0 && kInt == qsk) {
                                axis::hacks::switchStartPosToIndex(i);
                                return true;
                            }
                        }
                    }
                }
            }
        }

        // Main Menu Play keyboard controls (Space / Up / W)
        if (!isKeyRepeat && !typingInGD && !Menu::get().isOpen() &&
            cfg.getBool("universal.main_menu_play", false)) {
            if (key == enumKeyCodes::KEY_Space || key == enumKeyCodes::KEY_Up ||
                key == enumKeyCodes::KEY_ArrowUp || key == enumKeyCodes::KEY_W) {
                if (auto* scene = CCDirector::sharedDirector()->getRunningScene()) {
                    if (auto* ml = scene->getChildByType<MenuLayer>(0)) {
                        if (auto* mgl = ml->getChildByType<MenuGameLayer>(0)) {
                            if (mgl->m_playerObject && !mgl->m_playerObject->m_isSpider) {
                                if (isKeyDown) mgl->m_playerObject->pushButton(PlayerButton::Jump);
                                else mgl->m_playerObject->releaseButton(PlayerButton::Jump);
                            }
                        }
                    }
                }
            }
        }

        // Utility custom P1 / P2 keybinds inside PlayLayer
        if (!isKeyRepeat && !typingInGD && !Menu::get().isOpen()) {
            if (auto* pl = PlayLayer::get(); pl && !pl->m_isPaused) {
                int k = static_cast<int>(key);
                if (k > 0) {
                    if (k == cfg.getInt("utility.p1_click", 0)) pl->handleButton(isKeyDown, 1, true);
                    if (k == cfg.getInt("utility.p1_left", 0))  pl->handleButton(isKeyDown, 2, true);
                    if (k == cfg.getInt("utility.p1_right", 0)) pl->handleButton(isKeyDown, 3, true);
                    if (k == cfg.getInt("utility.p2_click", 0)) pl->handleButton(isKeyDown, 1, false);
                    if (k == cfg.getInt("utility.p2_left", 0))  pl->handleButton(isKeyDown, 2, false);
                    if (k == cfg.getInt("utility.p2_right", 0)) pl->handleButton(isKeyDown, 3, false);
                }
            }
        }

        // Dispatch user-bound hack keybinds
        if (isKeyDown && !isKeyRepeat && !typingInGD && !Menu::get().isOpen()) {
            KeybindManager::get().onKeyDown(key);
        }

        return CCKeyboardDispatcher::dispatchKeyboardMSG(key, isKeyDown, isKeyRepeat, timestamp);
    }
};
