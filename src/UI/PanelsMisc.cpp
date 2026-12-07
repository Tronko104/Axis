#include "Menu.hpp"
#include "DashboardUI.hpp"
#include "Theme.hpp"
#include "../Core/Config.hpp"
#include "../Core/KeybindManager.hpp"
#include "../Core/Localisation.hpp"
#include "../Hacks/Hacks.hpp"

#include <Geode/Geode.hpp>
#include <imgui-cocos.hpp>
#include <imgui_internal.h>
#include <misc/cpp/imgui_stdlib.h>
#include <algorithm>
#include <cmath>

using namespace geode::prelude;
using axis::core::Config;
using axis::core::KeybindManager;
using axis::core::Localisation;

namespace axis::ui {

// 9. Bypass
void Menu::drawBypassWindow() {
    Theme::toggle("Challenge Level", "bypass.challenge", "BYPASS/HACK_CHALLENGE");
    Theme::toggle("Keymaster", "bypass.keymaster", "BYPASS/HACK_KEYMASTER");
    Theme::toggle("Main Levels", "bypass.main_levels", "BYPASS/HACK_MAIN_LEVELS");
    Theme::toggle("Music Customiser", "bypass.music_unlocker", "BYPASS/HACK_MUSIC_UNLOCKER");
    Theme::toggle("Slider Limit", "bypass.slider_limit", "BYPASS/HACK_SLIDER_LIMIT");
    Theme::toggle("Text Length", "bypass.text_length", "BYPASS/HACK_TEXT_LENGTH");
    Theme::toggle("Treasure Room", "bypass.treasure_room", "BYPASS/HACK_TREASURE_ROOM");
    Theme::toggle("Unlock Icons", "bypass.unlock_icons", "BYPASS/HACK_UNLOCK_ICONS");
    Theme::toggle("Unlock Shops", "bypass.unlock_shops", "BYPASS/HACK_UNLOCK_SHOPS");
    Theme::toggle("Unlock Vaults", "bypass.unlock_vaults", "BYPASS/HACK_UNLOCK_VAULTS");
}

// 10. Speedhack
void Menu::drawSpeedhackWindow() {
    Theme::spinnerToggleFloat(
        "Speed", "x", "speedhack.speed", 0.05f, 0.01f, 100.0f, "%.1f",
        "Enabled", "speedhack.enabled", "SPEEDHACK/LAYOUT/HACK_SPEEDHACK"
    );
    Theme::toggle("Speedhack Audio", "speedhack.audio", "SPEEDHACK/HACK_SPEEDHACK_AUDIO");
    Theme::toggle("Gameplay Only", "speedhack.gameplay_only", "SPEEDHACK/HACK_SPEEDHACK_GAMEPLAY_ONLY");
    Theme::toggle("Classic Mode", "speedhack.classic", "SPEEDHACK/HACK_SPEEDHACK_CLASSIC/HACK_SPEEDHACK");
}

// 11. Universal
void Menu::drawUniversalWindow() {
    Theme::toggle("Allow Low Volume", "universal.allow_low_volume", "UNIVERSAL/HACK_ALLOW_LOW_VOLUME");
    Theme::toggle("Compact Lists", "universal.compact_lists", "UNIVERSAL/HACK_COMPACT_LISTS");
    Theme::toggleWithColor("Custom Background", "universal.custom_bg", "universal.custom_bg.color", "UNIVERSAL/CUSTOM_BG/HACK_CUSTOM_BG");
    Theme::toggle("Fast Chests", "universal.fast_chests", "UNIVERSAL/HACK_FAST_CHESTS");
    Theme::toggle("Lock Cursor", "universal.lock_cursor", "UNIVERSAL/HACK_LOCK_CURSOR");
    Theme::toggle("Main Menu Play", "universal.main_menu_play", "UNIVERSAL/HACK_MAIN_MENU_PLAY");
    Theme::toggle("No Music Fade Out", "universal.no_music_fade_out", "UNIVERSAL/HACK_NO_AUDIO_FADE_OUT");
    Theme::toggle("No Transition", "universal.no_transition", "UNIVERSAL/HACK_NO_TRANSITION");
    Theme::toggleWithPopup("Pitch Shifter", "universal.pitch_shifter", "UNIVERSAL/PITCH_SHIFTER/HACK_PITCH_SHIFTER", [] {
        Theme::spinnerFloat("##ps_semi", "Semitones", "", "universal.pitch_shifter.semitones", 0.5f, -12.0f, 12.0f, "%.1f");
    });
    if (Theme::toggleWithPopup("Thread Priority", "universal.thread_priority", "UNIVERSAL/THREAD_PRIORITY/HACK_THREAD_PRIORITY", [] {
        static const char* prios[] = {"Lowest", "Low", "Normal", "High", "Highest"};
        int& p = Config::get().refInt("universal.thread_priority.level", 2);
        for (int i = 0; i < 5; ++i) {
            if (ImGui::RadioButton(prios[i], p == i)) {
                p = i;
                Config::get().markDirty();
                hacks::applyThreadPriority();
            }
        }
    })) {
        hacks::applyThreadPriority();
    }
    Theme::toggleWithPopup("Transition Customiser", "universal.transition_customiser", "UNIVERSAL/TRANSITION_CUSTOMISER/HACK_TRANSITION_CUSTOMISER", [] {
        Theme::spinnerFloat("##tc_dur", "Duration", "s", "universal.transition_customiser.duration", 0.05f, 0.0f, 5.0f, "%.2f");
    });
    Theme::toggle("Transparent Lists", "universal.transparent_lists", "UNIVERSAL/HACK_TRANSPARENT_LISTS");
}

// 12. Cheat Safety
void Menu::drawCheatSafetyWindow() {
    // Per-ruleset cheat filtering is not wired up yet, so the selector is a "coming
    // soon" placeholder instead of four radios that change how Safe Mode reads the
    // registry. Axis keeps flagging every registered cheat until it ships.
    Theme::submenuPopup("Ruleset: Coming Soon", "cs_ruleset", [] {
        ImGui::TextDisabled("Coming soon");
        ImGui::TextWrapped("Choosing which hacks each ruleset counts as cheats is not available yet. "
                           "Axis currently flags every registered cheat.");
    });

    if (Theme::actionButton("Disable Cheats", "CHEAT_SAFETY/DISABLE_CHEATS")) {
        Config::get().disableAllFlaggedCheats();
    }

    Theme::toggle("Auto Safe Mode", "cheat_safety.auto_safe_mode", "CHEAT_SAFETY/HACK_AUTO_SAFE_MODE");
    Theme::toggle("Safe Mode", "cheat_safety.safe_mode", "CHEAT_SAFETY/HACK_SAFE_MODE");
    Theme::toggle("Safe Mode Popup", "cheat_safety.safe_mode_popup", "CHEAT_SAFETY/HACK_SAFE_MODE_POPUP");
}

// 13. Interface
void Menu::drawInterfaceWindow() {
    Theme::toggle("Hide Endscreen Cheats", "interface.hide_endscreen_cheats", "INTERFACE/HACK_HIDE_ENDSCREEN_CHEATS");
    Theme::toggle("Hide Endscreen Extras", "interface.hide_endscreen_extras", "INTERFACE/HACK_HIDE_ENDSCREEN_EXTRAS");
    Theme::toggle("Hide Menu Snow", "interface.hide_menu_snow", "INTERFACE/HACK_HIDE_MENU_SNOW");
    Theme::toggle("Hide Iconic on Pause", "interface.hide_pause_iconic", "INTERFACE/HACK_HIDE_PAUSE_ICONIC");
    Theme::toggle("Hide RobsVault Shortcut", "interface.hide_robsvault", "INTERFACE/HACK_HIDE_ROBSVAULT");
}

// 14. Display
void Menu::drawDisplayWindow() {
    Theme::spinnerToggleInt(
        "", " FPS", "display.fps", 10, 30, 3600,
        "Unlock FPS", "display.unlock_fps", "DISPLAY/FPS/HACK_FPS"
    );
    Theme::spinnerToggleInt(
        "", " Hz", "display.tps", 10, 60, 100000,
        "Physics TPS", "display.physics_tps", "DISPLAY/PHYSICS_BYPASS/HACK_PHYSICS_BYPASS"
    );
    Theme::toggle("Vertical Sync", "display.vsync", "DISPLAY/HACK_VSYNC");
    Theme::splitToggles(
        "Lock Delta", "display.lock_delta", "DISPLAY/DELTA/HACK_LOCK_DELTA",
        "Real Time", "display.real_time", "DISPLAY/DELTA/HACK_REAL_TIME"
    );

    // Fullscreen toggle + Borderless/Exclusive mode selector (50/50 split)
    float totalW = ImGui::GetContentRegionAvail().x;
    float halfW = (totalW - 2.0f) * 0.5f;
    if (Theme::toggle("Fullscreen", "display.fullscreen", "DISPLAY/FULLSCREEN/HACK_FULLSCREEN", halfW)) {
        hacks::applyDisplayFullscreen();
    }
    ImGui::SameLine(0.0f, 2.0f);
    static const char* fsModes[] = {"Exclusive", "Borderless"};
    int fsIdx = std::clamp(Config::get().getInt("display.fullscreen_mode", 1), 0, 1);
    Theme::submenuPopup(fsModes[fsIdx], "display_fs_mode", [] {
        int& m = Config::get().refInt("display.fullscreen_mode", 1);
        for (int i = 0; i < 2; ++i) {
            if (ImGui::RadioButton(fsModes[i], m == i)) {
                m = i;
                Config::get().markDirty();
                hacks::applyDisplayFullscreen();
            }
        }
    }, "", halfW);
}

// 15. Keybinds
void Menu::drawKeybindsWindow() {
    if (Theme::keybindBox("Choose Keybind", "keybinds.chosen_key")) {
        int k = Config::get().getInt("keybinds.chosen_key", 0);
        KeybindManager::get().setPendingKey(static_cast<cocos2d::enumKeyCodes>(k));
    }

    auto curMode = KeybindManager::get().getBindMode();
    if (Theme::radioDotRow("Choose Hack to Set", curMode == axis::core::BindMode::SetHack)) {
        KeybindManager::get().setBindMode(
            curMode == axis::core::BindMode::SetHack ? axis::core::BindMode::None : axis::core::BindMode::SetHack
        );
    }

    Theme::submenuPopup("View Keybinds", "kb_view", [] {
        auto const& binds = KeybindManager::get().getAllKeybinds();
        if (binds.empty()) {
            ImGui::TextDisabled("No active keybinds");
        } else {
            std::string toRemove;
            for (auto const& [id, b] : binds) {
                ImGui::Text("%s: %s", b.displayName.c_str(), KeybindManager::keyToString(b.key).c_str());
                ImGui::SameLine();
                if (ImGui::SmallButton(fmt::format("X##{}", id).c_str())) {
                    toRemove = id;
                }
            }
            if (!toRemove.empty()) {
                KeybindManager::get().removeKeybind(toRemove);
            }
        }
    });

    if (Theme::radioDotRow("Remove Keybinds", curMode == axis::core::BindMode::RemoveHack)) {
        KeybindManager::get().setBindMode(
            curMode == axis::core::BindMode::RemoveHack ? axis::core::BindMode::None : axis::core::BindMode::RemoveHack
        );
    }

    Theme::toggle("Disable in Editor", "keybinds.disable_in_editor", "KEYBINDS/HACK_DISABLE_IN_EDITOR");
}

// 16. Utility
void Menu::drawUtilityWindow() {
    float totalW = ImGui::GetContentRegionAvail().x;
    float halfW = (totalW - 2.0f) * 0.5f;
    float quarterW = (totalW - 6.0f) * 0.25f;

    // Row 1: P1 Click | P2 Click
    Theme::keybindBox("P1 Click", "utility.p1_click", halfW);
    ImGui::SameLine(0.0f, 2.0f);
    Theme::keybindBox("P2 Click", "utility.p2_click", halfW);

    // Row 2: Left | Right | Left | Right
    Theme::keybindBox("Left", "utility.p1_left", quarterW);
    ImGui::SameLine(0.0f, 2.0f);
    Theme::keybindBox("Right", "utility.p1_right", quarterW);
    ImGui::SameLine(0.0f, 2.0f);
    Theme::keybindBox("Left", "utility.p2_left", quarterW);
    ImGui::SameLine(0.0f, 2.0f);
    Theme::keybindBox("Right", "utility.p2_right", quarterW);

    // Row 3..6: Uncomplete Level, Restart Level, Practice Mode, Settings
    if (Theme::actionButton("Uncomplete Level", "UTILITY/UNCOMPLETE_LEVEL")) {
        hacks::uncompleteCurrentLevel();
    }
    if (Theme::actionButton("Restart Level", "UTILITY/RESTART_LEVEL")) {
        hacks::restartCurrentLevel();
    }
    if (Theme::actionButton("Practice Mode", "UTILITY/PRACTICE_MODE")) {
        hacks::togglePracticeMode();
    }
    if (Theme::actionButton("Settings", "UTILITY/SETTINGS")) {
        hacks::openGameSettings();
    }

    // Row 7: Resources | AppData
    Theme::splitButtons(
        "Resources", [] { hacks::openResourcesFolder(); }, "UTILITY/FOLDERS/RESOURCES",
        "AppData", [] { hacks::openAppDataFolder(); }, "UTILITY/FOLDERS/APPDATA"
    );

    // Row 8: Toggle DevTools
    if (Theme::actionButton("Toggle DevTools", "UTILITY/DEV_TOOLS")) {
        hacks::toggleDevTools();
    }

    // Row 9: Crash Game
    if (Theme::actionButton("Crash Game", "UTILITY/CRASH")) {
        m_crashConfirmStep = 1;
        ImGui::OpenPopup("##crash_confirm");
    }

    if (ImGui::BeginPopup("##crash_confirm")) {
        static const char* crashMsgs[] = {
            "",
            "Are you sure you want to crash Geometry Dash? Unsaved data will be lost",
            "You want to CRASH the game. CONFIRM?",
            "CRASH GAME?"
        };
        int step = std::clamp(m_crashConfirmStep, 1, 3);
        ImGui::TextWrapped("%s", crashMsgs[step]);
        if (Theme::actionButton("Yes")) {
            if (m_crashConfirmStep < 3) {
                m_crashConfirmStep++;
            } else {
                std::abort();
            }
        }
        if (Theme::actionButton("Cancel")) {
            m_crashConfirmStep = 0;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

} // namespace axis::ui
