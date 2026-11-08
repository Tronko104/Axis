#include "Core/Config.hpp"
#include "Core/KeybindManager.hpp"
#include "Core/Localisation.hpp"
#include "Hacks/Hacks.hpp"
#include "UI/Menu.hpp"

#include <Geode/Geode.hpp>
#include <Geode/modify/CCKeyboardDispatcher.hpp>
#include <Geode/modify/MenuLayer.hpp>

using namespace geode::prelude;
using axis::core::Config;
using axis::core::KeybindManager;
using axis::core::Localisation;
using axis::ui::Menu;

$on_mod(Loaded) {
    Config::get().init();
    Localisation::get().init();
    KeybindManager::get().init();
}

class $modify(AxisMenuLayerInit, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        Menu::get().init();
        return true;
    }
};

class $modify(AxisKeyboardDispatcher, CCKeyboardDispatcher) {
    bool dispatchKeyboardMSG(enumKeyCodes key, bool isKeyDown, bool isKeyRepeat, double timestamp) {
        auto& cfg = Config::get();

        if (isKeyDown && !isKeyRepeat) {
            int altKey = cfg.getInt("home.shortcut.alt", 0);
            if (key == enumKeyCodes::KEY_Tab || (altKey != 0 && static_cast<int>(key) == altKey)) {
                Menu::get().toggle();
                return true;
            }

            // Icon Kit Hotkey
            int iconKey = cfg.getInt("home.shortcut.iconic", 0);
            if (iconKey != 0 && static_cast<int>(key) == iconKey) {
                if (auto* scene = CCDirector::sharedDirector()->getRunningScene()) {
                    if (auto* garage = GJGarageLayer::node()) {
                        CCDirector::sharedDirector()->replaceScene(CCTransitionFade::create(0.5f, garage->scene()));
                        return true;
                    }
                }
            }

            // Frame Stepper key
            if (cfg.getBool("level.frame_stepper", false)) {
                int stepKey = cfg.getInt("level.frame_stepper.step_key", static_cast<int>(enumKeyCodes::KEY_C));
                if (static_cast<int>(key) == stepKey) {
                    axis::hacks::getRuntimeState().stepNextFrame = true;
                }
            }
        }

        // Utility custom P1 / P2 keybinds inside PlayLayer
        if (!isKeyRepeat) {
            if (auto* pl = PlayLayer::get(); pl && !pl->m_isPaused) {
                int k = static_cast<int>(key);
                if (k != 0) {
                    if (k == cfg.getInt("utility.p1_click", 0)) pl->handleButton(isKeyDown, 1, true);
                    if (k == cfg.getInt("utility.p1_left", 0))  pl->handleButton(isKeyDown, 2, true);
                    if (k == cfg.getInt("utility.p1_right", 0)) pl->handleButton(isKeyDown, 3, true);
                    if (k == cfg.getInt("utility.p2_click", 0)) pl->handleButton(isKeyDown, 1, false);
                    if (k == cfg.getInt("utility.p2_left", 0))  pl->handleButton(isKeyDown, 2, false);
                    if (k == cfg.getInt("utility.p2_right", 0)) pl->handleButton(isKeyDown, 3, false);
                }
            }
        }

        // Dispatch hack keybinds
        if (isKeyDown && !isKeyRepeat) {
            KeybindManager::get().onKeyDown(key);
        }

        return CCKeyboardDispatcher::dispatchKeyboardMSG(key, isKeyDown, isKeyRepeat, timestamp);
    }
};
