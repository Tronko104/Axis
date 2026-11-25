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

// 1. Axis settings
void Menu::drawAxisWindow() {
    float totalW = ImGui::GetContentRegionAvail().x;
    float leftW = totalW * 0.48f;
    float rightW = totalW - leftW - 2.0f;

    // Row 1: Search + Auto-Select
    ImGui::PushItemWidth(leftW);
    auto& searchStr = Config::get().refString("home.search", "");
    if (m_focusSearchNextFrame) {
        ImGui::SetKeyboardFocusHere();
        m_focusSearchNextFrame = false;
    }
    ImGui::InputTextWithHint("##search", "Search", &searchStr);
    ImGui::PopItemWidth();
    ImGui::SameLine(0.0f, 2.0f);
    Theme::toggle("Auto-Select", "home.auto_select", "HOME/SEARCH/AUTO_SELECT", rightW);

    // Row 2: Auto-Update
    Theme::toggle("Auto-Update", "home.auto_update", "HOME/AUTO_UPDATE");

    // Row 3: Language: en-GB
    std::string curLang = Config::get().getString("home.language", "en-GB");
    std::string langLabel = fmt::format("Language: {}", curLang);
    Theme::submenuPopup(langLabel.c_str(), "home_lang", [] {
        static const char* langs[] = {"en-GB", "en-US", "it-IT", "es-ES", "fr-FR", "de-DE", "pt-BR", "ru-RU", "pl-PL", "tr-TR", "vi-VN", "ja-JP", "ko-KR", "zh-CN"};
        for (const char* l : langs) {
            bool sel = (Config::get().getString("home.language", "en-GB") == l);
            if (ImGui::Selectable(l, sel)) {
                Config::get().setString("home.language", l);
                if (!Localisation::get().loadLanguage(l)) {
                    Localisation::get().loadLanguage("en-GB");
                }
                Config::get().markDirty();
            }
        }
    });

    // Row 4: Contribute Translations
    if (Theme::actionButton("Contribute Translations", "HOME/MISC/CONTRIBUTE_TRANSLATIONS")) {
        geode::utils::web::openLinkInBrowser("https://github.com/Tronko104/Axis");
    }

    // Row 5: Theme
    Theme::submenuPopup("Theme", "home_theme", [] {
        static const char* presets[] = {
            "Axis Mauve (Default)",
            "Axis Rose",
            "Axis Teal",
            "Classic Dark",
            "Crimson",
            "Royal Blue"
        };
        int curPreset = Config::get().getInt("home.theme", 0);
        for (int i = 0; i < 6; ++i) {
            if (ImGui::RadioButton(presets[i], curPreset == i)) {
                Config::get().setInt("home.theme", i);
                switch (i) {
                    case 0: // Axis Mauve (#cba6f7 / #1e1e2e)
                        Config::get().setColor("home.theme.accent", {0.796f, 0.651f, 0.969f, 1.0f});
                        Config::get().setColor("home.theme.title_accent", {0.796f, 0.651f, 0.969f, 1.0f});
                        Config::get().setColor("home.theme.background", {0.118f, 0.118f, 0.180f, 1.0f});
                        break;
                    case 1: // Axis Rose (#e83866 / #2a2a2a)
                        Config::get().setColor("home.theme.accent", {0.910f, 0.220f, 0.400f, 1.0f});
                        Config::get().setColor("home.theme.title_accent", {0.910f, 0.220f, 0.400f, 1.0f});
                        Config::get().setColor("home.theme.background", {0.165f, 0.165f, 0.165f, 1.0f});
                        break;
                    case 2: // Axis Teal (#4dbf9c)
                        Config::get().setColor("home.theme.accent", {0.302f, 0.749f, 0.612f, 1.0f});
                        Config::get().setColor("home.theme.title_accent", {0.302f, 0.749f, 0.612f, 1.0f});
                        Config::get().setColor("home.theme.background", {0.161f, 0.161f, 0.161f, 1.0f});
                        break;
                    case 3: // Classic Dark
                        Config::get().setColor("home.theme.accent", {0.85f, 0.85f, 0.85f, 1.0f});
                        Config::get().setColor("home.theme.title_accent", {0.22f, 0.22f, 0.22f, 1.0f});
                        Config::get().setColor("home.theme.background", {0.12f, 0.12f, 0.12f, 1.0f});
                        break;
                    case 4: // Crimson
                        Config::get().setColor("home.theme.accent", {0.92f, 0.18f, 0.22f, 1.0f});
                        Config::get().setColor("home.theme.title_accent", {0.92f, 0.18f, 0.22f, 1.0f});
                        Config::get().setColor("home.theme.background", {0.15f, 0.14f, 0.14f, 1.0f});
                        break;
                    case 5: // Royal Blue
                        Config::get().setColor("home.theme.accent", {0.25f, 0.56f, 0.96f, 1.0f});
                        Config::get().setColor("home.theme.title_accent", {0.25f, 0.56f, 0.96f, 1.0f});
                        Config::get().setColor("home.theme.background", {0.14f, 0.15f, 0.18f, 1.0f});
                        break;
                }
                Config::get().markDirty();
            }
        }
        ImGui::Separator();
        ImGui::Text("Advanced");
        auto& acc = Config::get().refColor("home.theme.accent", {0.796f, 0.651f, 0.969f, 1.0f});
        if (ImGui::ColorEdit3("Accent", acc.data())) Config::get().markDirty();
        auto& tAcc = Config::get().refColor("home.theme.title_accent", {0.796f, 0.651f, 0.969f, 1.0f});
        if (ImGui::ColorEdit3("Title Accent", tAcc.data())) Config::get().markDirty();
        auto& bg = Config::get().refColor("home.theme.background", {0.118f, 0.118f, 0.180f, 1.0f});
        if (ImGui::ColorEdit3("Background", bg.data())) Config::get().markDirty();
        Theme::toggle("Dark Text", "home.theme.dark_text");
    });

    // Row 6: Rulesets
    Theme::submenuPopup("Rulesets", "home_rulesets", [] {
        static const char* rules[] = {"Axis", "Demon List", "Leaderboards", "None"};
        int& r = Config::get().refInt("cheat_safety.ruleset", 0);
        for (int i = 0; i < 4; ++i) {
            if (ImGui::RadioButton(rules[i], r == i)) {
                r = i;
                Config::get().markDirty();
            }
        }
        ImGui::Separator();
        Theme::toggle("Safe Mode", "cheat_safety.safe_mode", "CHEAT_SAFETY/HACK_SAFE_MODE");
    });

    // Row 7: Alt Hotkey | Icon Hotkey
    float halfW = (totalW - 2.0f) * 0.5f;
    Theme::keybindBox("Alt Hotkey", "home.shortcut.alt", halfW);
    ImGui::SameLine(0.0f, 2.0f);
    Theme::keybindBox("Icon Hotkey", "home.shortcut.iconic", halfW);

    // Row 8: Interface Scale 1x
    Theme::spinnerFloat("##home_scale", "Interface Scale", "x", "home.scale", 0.05f, 0.5f, 2.5f, "%.1f");

    // Row 9: Animations 250ms
    Theme::spinnerInt("##home_anim", "Animations", "ms", "home.anim_speed", 10, 0, 2000);

    // Row 10: Sort Interface
    if (Theme::actionButton("Sort Interface", "HOME/SORT_TABS")) {
        sortInterface();
    }

    // Row 11: Miscellaneous
    Theme::submenuPopup("Miscellaneous", "home_misc", [] {
        Theme::toggle("Indicator Dot", "home.indicator_dot", "HOME/DOT");
        Theme::toggle("Auto Scale", "home.auto_scale", "HOME/SCALE/AUTO");
        if (Theme::toggle("Floating Button", "home.floating_button")) {
            MobileUI::get().refreshFloatingButton();
        }
        if (Theme::actionButton("Licenses")) {
            FLAlertLayer::create("Axis Licenses", "Axis Mod Menu\nUses Geode SDK, Dear ImGui, gd-imgui-cocos, and Poppins Font (SIL OFL 1.1).", "OK")->show();
        }
        if (Theme::actionButton("Load Language")) {
            Localisation::get().loadLanguage(Config::get().getString("home.language", "en-GB"));
        }
        if (Theme::actionButton("Reload Config")) {
            Config::get().load();
        }
    });
}

// 2. Screenshot
void Menu::drawScreenshotWindow() {
    if (Theme::actionButton("Screenshot", "SCREENSHOT/SCREENSHOT")) {
        hacks::takeScreenshot();
    }

    static const char* modes[] = {"Save & copy", "Copy to clipboard", "Save to file"};
    int modeIdx = std::clamp(Config::get().getInt("screenshot.mode", 0), 0, 2);
    std::string modeLabel = fmt::format("Mode: {}", modes[modeIdx]);
    Theme::submenuPopup(modeLabel.c_str(), "screenshot_mode", [] {
        int& m = Config::get().refInt("screenshot.mode", 0);
        for (int i = 0; i < 3; ++i) {
            if (ImGui::RadioButton(modes[i], m == i)) {
                m = i;
                Config::get().markDirty();
            }
        }
    });
}

// 3. Creator
void Menu::drawCreatorWindow() {
    Theme::toggle("Copy Hack", "creator.copy_hack", "CREATOR/HACK_COPY_HACK");
    Theme::toggle("Custom Object Bypass", "creator.custom_object_bypass", "CREATOR/HACK_CUSTOM_OBJECT_BYPASS");
    Theme::toggle("Default Song Bypass", "creator.default_song_bypass", "CREATOR/HACK_DEFAULT_SONG_BYPASS");
    Theme::toggle("Free Scroll", "creator.free_scroll", "CREATOR/HACK_FREE_SCROLL");
    Theme::toggle("Hide Grid", "creator.hide_grid", "CREATOR/HACK_HIDE_GRID");
    Theme::toggle("Hide UI", "creator.hide_ui", "CREATOR/HACK_HIDE_UI");
    Theme::toggle("Level Edit", "creator.level_edit", "CREATOR/HACK_LEVEL_EDIT");
    Theme::toggle("No Copy Mark", "creator.no_c_mark", "CREATOR/HACK_NO_C_MARK");
    Theme::toggle("Smooth Editor Trail", "creator.smooth_editor_trail", "CREATOR/HACK_SMOOTH_EDITOR_TRAIL");
    Theme::toggle("Toolbox Button Bypass", "creator.toolbox_button_bypass", "CREATOR/HACK_TOOLBOX_BUTTON_BYPASS");
    Theme::toggle("Verify Hack", "creator.verify_hack", "CREATOR/HACK_VERIFY_HACK");
}

} // namespace axis::ui
