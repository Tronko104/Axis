#include "Core/Config.hpp"
#include "Core/KeybindManager.hpp"
#include "Core/Localisation.hpp"
#include "Hacks/Hacks.hpp"
#include "UI/Menu.hpp"
#include "UI/MobileUI.hpp"

#include <Geode/Geode.hpp>
#include <Geode/modify/AppDelegate.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/utils/Keyboard.hpp>

using namespace geode::prelude;
using axis::core::Config;
using axis::core::KeybindManager;
using axis::core::Localisation;
using axis::ui::Menu;
using axis::ui::MobileUI;

namespace {

inline bool isAxisMenuOpen() {
#ifdef GEODE_IS_MOBILE
    return MobileUI::get().isOpen();
#else
    return Menu::get().isOpen() || MobileUI::get().isOpen();
#endif
}

inline void toggleAxisMenu() {
#ifdef GEODE_IS_MOBILE
    MobileUI::get().toggle();
#else
    Menu::get().toggle();
#endif
}

} // namespace

void listenKeyboardShortcuts();

$on_mod(Loaded) {
    Config::get().init();
    Localisation::get().init();
    KeybindManager::get().init();
    axis::hacks::applyThreadPriority();

    // Respect Geode v5/v6 "open-menu-keybind" setting (defaults to Tab in mod.json)
    geode::listenForKeybindSettingPresses("open-menu-keybind", [](Keybind const&, bool down, bool repeat, double) {
        if (down && !repeat) {
            if (!isAxisMenuOpen() && CCIMEDispatcher::sharedDispatcher()->hasDelegate()) {
                return;
            }
            toggleAxisMenu();
        }
    });

    // Keyboard shortcuts go through Geode's own keyboard event: it runs before the
    // dispatcher and a Stop result swallows the key, which is what the old
    // CCKeyboardDispatcher hook did. Hooking that class directly does not build with
    // Geode 6.0.0-beta.3 (its generated modify header loses the cocos2d:: qualifier
    // on enumKeyCodes), and Geode itself only calls the dispatcher when the event
    // propagates.
    listenKeyboardShortcuts();
}

$on_game(TexturesLoaded) {
    MobileUI::get().ensureFloatingButton();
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

        // On Desktop, initialize the Axis ImGui menu.
        // On Android/iOS, skip ImGui entirely to avoid touch/VRAM issues and use native Cocos2d MobileUI!
#ifndef GEODE_IS_MOBILE
        Menu::get().init();
#endif
        MobileUI::get().ensureFloatingButton();
        axis::hacks::syncCBFSettings();

        return true;
    }
};

void listenKeyboardShortcuts() {
    geode::KeyboardInputEvent().listen([](geode::KeyboardInputData& data) {
        using Action = geode::KeyboardInputData::Action;

        cocos2d::enumKeyCodes key = data.key;
        bool isKeyDown = data.action != Action::Release;
        bool isKeyRepeat = data.action == Action::Repeat;
        auto& cfg = Config::get();

        // Never intercept gameplay/hack shortcuts while the user is typing in a GD text field
        bool typingInGD = CCIMEDispatcher::sharedDispatcher()->hasDelegate();
        bool menuOpen = isAxisMenuOpen();

        if (isKeyDown && !isKeyRepeat && !typingInGD) {
            int kInt = static_cast<int>(key);

            // Alt Menu Hotkey (primary Tab / Geode keybind is handled by listenForKeybindSettingPresses)
            int altKey = cfg.getInt("home.shortcut.alt", 0);
            if (altKey > 0 && kInt == altKey) {
                    toggleAxisMenu();
                    return ListenerResult::Stop;
                }

            // Icon Kit Hotkey (uses static GJGarageLayer::scene() without leaking a throwaway node)
            int iconKey = cfg.getInt("home.shortcut.iconic", 0);
            if (iconKey > 0 && kInt == iconKey && !menuOpen) {
                if (auto* dir = CCDirector::sharedDirector()) {
                    if (auto* scene = dir->getRunningScene(); scene && !scene->getChildByType<GJGarageLayer>(0)) {
                        if (auto* garageScene = GJGarageLayer::scene()) {
                            dir->replaceScene(CCTransitionFade::create(0.5f, garageScene));
                            return ListenerResult::Stop;
                        }
                    }
                }
            }

            // Frame Stepper keys
            if (cfg.fast().frameStepper && !menuOpen) {
                int stepKey = cfg.getInt("level.frame_stepper.step_key", static_cast<int>(cocos2d::enumKeyCodes::KEY_C));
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
            if (cfg.getBool("level.startpos_switcher", false) && !menuOpen) {
                if (auto* pl = PlayLayer::get(); pl && !pl->m_isPaused) {
                    int leftKey = cfg.getInt("level.startpos_switcher.left_key", static_cast<int>(cocos2d::enumKeyCodes::KEY_Q));
                    int rightKey = cfg.getInt("level.startpos_switcher.right_key", static_cast<int>(cocos2d::enumKeyCodes::KEY_E));
                    if (leftKey > 0 && kInt == leftKey) {
                        axis::hacks::switchStartPosDelta(-1);
                        return ListenerResult::Stop;
                    }
                    if (rightKey > 0 && kInt == rightKey) {
                        axis::hacks::switchStartPosDelta(1);
                        return ListenerResult::Stop;
                    }
                    if (cfg.getBool("level.startpos_switcher.quick_switch", false)) {
                        int qs0 = cfg.getInt("level.startpos_switcher.qs_0", 0);
                        if (qs0 > 0 && kInt == qs0) {
                            axis::hacks::switchStartPosToIndex(-1);
                            return ListenerResult::Stop;
                        }
                        for (int i = 0; i < 15; ++i) {
                            int qsk = cfg.getInt(fmt::format("level.startpos_switcher.qs_{}", i + 1), 0);
                            if (qsk > 0 && kInt == qsk) {
                                axis::hacks::switchStartPosToIndex(i);
                                return ListenerResult::Stop;
                            }
                        }
                    }
                }
            }
        }

        // Main Menu Play keyboard controls (Space / Up / W)
        if (!isKeyRepeat && !typingInGD && !menuOpen &&
            cfg.getBool("universal.main_menu_play", false)) {
            if (key == cocos2d::enumKeyCodes::KEY_Space || key == cocos2d::enumKeyCodes::KEY_Up ||
                key == cocos2d::enumKeyCodes::KEY_ArrowUp || key == cocos2d::enumKeyCodes::KEY_W) {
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
        if (!isKeyRepeat && !typingInGD && !menuOpen) {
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
        if (isKeyDown && !isKeyRepeat && !typingInGD && !menuOpen) {
            KeybindManager::get().onKeyDown(key);
        }

        return ListenerResult::Propagate;
    });
}
