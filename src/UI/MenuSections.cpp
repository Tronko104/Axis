#include "Menu.hpp"
#include "DashboardUI.hpp"
#include "Theme.hpp"
#include "../Core/Config.hpp"
#include "../Hacks/Hacks.hpp"

#include <fmt/format.h>
#include <Geode/Geode.hpp>
#include <imgui.h>
#include <imgui_internal.h>
#include <misc/cpp/imgui_stdlib.h>
#include <algorithm>
#include <array>
#include <vector>

namespace axis::ui {

using core::Config;

namespace {

void drawSectionHeading(const char* text, float scale, float alpha) {
    ImFont* font = ImGui::GetFont();
    float sz = std::max(10.5f, ImGui::GetFontSize() * 0.84f);
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddText(
        font, sz, p, dash::withAlpha(dash::textDimCol(), alpha), text);
    ImGui::Dummy(ImVec2(10.0f, sz + 4.0f * scale));
}

bool quickChipsWrapRow(float maxWidth, float scale, float alpha) {
    struct ChipDef {
        const char* label;
        const char* key;
    };
    static const ChipDef kChips[] = {
        {"Noclip",            "level.noclip"},
        {"Speedhack",         "speedhack.enabled"},
        {"Safe Mode",         "cheat_safety.safe_mode"},
        {"StartPos Switcher", "level.startpos_switcher"},
        {"Hitboxes",          "level.show_hitboxes"},
        {"Practice Music",    "bypass.practice_music"},
        {"Trajectory",        "level.show_trajectory"},
    };

    bool anyClicked = false;
    float x = 0.0f;
    float gap = 8.0f * scale;
    for (int i = 0; i < 7; ++i) {
        float estW = ImGui::CalcTextSize(kChips[i].label).x + 34.0f * scale;
        if (i > 0) {
            if (x + gap + estW <= maxWidth) {
                ImGui::SameLine(0.0f, gap);
                x += gap;
            } else {
                x = 0.0f;
            }
        }
        anyClicked |= dash::quickChip(kChips[i].label, kChips[i].key, scale, alpha);
        x += estW;
    }
    return anyClicked;
}

} // namespace

bool Menu::probePanelMatches(int panelIndex) {
    Theme::setSearchProbe(true);
    drawPanelByIndex(panelIndex);
    int matches = Theme::probeMatchCount();
    Theme::setSearchProbe(false);
    return matches > 0;
}

void Menu::drawSectionBody(float width, float height, float scale, float alpha) {
    float pad = 20.0f * scale;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, pad));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(14.0f * scale, 12.0f * scale));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));

    ImGui::BeginChild("##axis_body", ImVec2(width, height), false,
                      ImGuiWindowFlags_AlwaysUseWindowPadding);

    float innerW = std::max(100.0f, ImGui::GetContentRegionAvail().x);
    float gap = 14.0f * scale;
    float colW = std::max(160.0f, (innerW - gap) * 0.5f);

    std::string searchQuery = Config::get().getString("home.search", "");
    if (!searchQuery.empty()) {
        drawSectionHeading("SEARCH RESULTS", scale, alpha);

        struct SearchPanelMeta {
            int index;
            const char* id;
            const char* title;
            int icon;
        };
        static const SearchPanelMeta kSearchPanels[] = {
            { 4, "##s_level",      "Gameplay & Level",  dash::IconPlay},
            { 3, "##s_speed",      "Speedhack",         dash::IconSpeed},
            { 2, "##s_bypass",     "Bypass",            dash::IconBypass},
            { 6, "##s_cosmetic",   "Cosmetic",          dash::IconCosmetic},
            {12, "##s_status",     "Status HUD",        dash::IconMonitor},
            {13, "##s_replay",     "Replay Bot",        dash::IconReplay},
            { 8, "##s_safety",     "Cheat Safety",      dash::IconShield},
            { 5, "##s_universal",  "Universal",         dash::IconCosmetic},
            { 9, "##s_creator",    "Creator Tools",     dash::IconCreator},
            {10, "##s_interface",  "Interface",         dash::IconInterface},
            {11, "##s_display",    "Display & Physics", dash::IconMonitor},
            {14, "##s_keybinds",   "Keybinds",          dash::IconKeybind},
            {15, "##s_utility",    "Utilities",         dash::IconGear},
            { 1, "##s_screenshot", "Screenshot",        dash::IconCosmetic},
            { 0, "##s_axis",       "Axis Settings",     dash::IconGear},
        };

        std::vector<SearchPanelMeta> matched;
        for (auto const& sp : kSearchPanels) {
            if (probePanelMatches(sp.index)) {
                matched.push_back(sp);
            }
        }

        if (matched.empty()) {
            drawPanelCard("##search_empty", "No Matches", dash::IconSearch, innerW, [&] {
                ImGui::TextColored(dash::col4(dash::textDimCol()),
                                   "No modules or options matched \"%s\".", searchQuery.c_str());
                if (Theme::actionButton("Clear Search")) {
                    Config::get().setString("home.search", "");
                    ImGui::ClearActiveID();
                }
            });
        } else {
            ImGui::BeginGroup();
            for (size_t i = 0; i < matched.size(); i += 2) {
                auto const& sp = matched[i];
                drawPanelCard(sp.id, sp.title, sp.icon, colW, [this, idx = sp.index] {
                    drawPanelByIndex(idx);
                });
            }
            ImGui::EndGroup();

            ImGui::SameLine(0.0f, gap);

            ImGui::BeginGroup();
            for (size_t i = 1; i < matched.size(); i += 2) {
                auto const& sp = matched[i];
                drawPanelCard(sp.id, sp.title, sp.icon, colW, [this, idx = sp.index] {
                    drawPanelByIndex(idx);
                });
            }
            ImGui::EndGroup();
        }
    } else {
        switch (m_section) {
            case Section::Home: {
                drawSectionHeading("QUICK ACCESS", scale, alpha);
                quickChipsWrapRow(innerW, scale, alpha);

                // Row 1: Noclip & Safety | Speed & Physics (HTML 2x2 grid top)
                ImGui::BeginGroup();
                drawPanelCard("##home_safety", "Noclip & Safety", dash::IconShield, colW, [] {
                    Theme::toggle("Noclip", "level.noclip", "LEVEL/NOCLIP");
                    Theme::toggle("Noclip Accuracy", "status.noclip_accuracy", "STATUS/NOCLIP_ACCURACY");
                    Theme::toggle("Safe Mode", "cheat_safety.safe_mode", "CHEAT_SAFETY/SAFE_MODE");
                    Theme::toggle("Auto Safe Mode", "cheat_safety.auto_safe_mode", "CHEAT_SAFETY/AUTO_SAFE_MODE");
                });
                drawPanelCard("##home_visuals", "Visuals", dash::IconCosmetic, colW, [] {
                    Theme::toggle("Show Hitboxes", "level.show_hitboxes", "LEVEL/SHOW_HITBOXES");
                    Theme::toggle("Hitbox Trail", "level.show_hitboxes_trail", "LEVEL/SHOW_HITBOXES_TRAIL");
                    Theme::toggle("Show Trajectory", "level.show_trajectory", "LEVEL/SHOW_TRAJECTORY");
                    Theme::toggle("Hide Particles", "cosmetic.no_particles", "COSMETIC/NO_PARTICLES");
                });
                ImGui::EndGroup();

                ImGui::SameLine(0.0f, gap);

                ImGui::BeginGroup();
                drawPanelCard("##home_speed", "Speed & Physics", dash::IconSpeed, colW, [] {
                    Theme::spinnerToggleFloat(
                        "Speed", "x", "speedhack.speed",
                        0.05f, 0.0f, 1000.0f, "%.2f",
                        "Speedhack", "speedhack.enabled", "SPEEDHACK/ENABLED");
                    Theme::spinnerToggleInt(
                        "Physics TPS", " TPS", "display.tps",
                        10, 1, 2400,
                        "Physics TPS Bypass", "display.tps.enabled", "BYPASS/PHYSICS_BYPASS");
                    Theme::toggle("Frame Stepper", "level.frame_stepper", "LEVEL/FRAME_STEPPER");
                });
                drawPanelCard("##home_hud", "Status HUD", dash::IconMonitor, colW, [] {
                    Theme::toggle("FPS Counter", "status.fps", "STATUS/FPS");
                    Theme::toggle("CPS Counter", "status.cps", "STATUS/CPS");
                    Theme::toggle("Best Run", "status.best_run", "STATUS/BEST_RUN");
                    Theme::toggle("Cheat Indicator", "status.cheat_indicator", "STATUS/CHEAT_INDICATOR");
                });
                ImGui::EndGroup();

                if (!Config::get().getFavorites().empty()) {
                    drawPanelCard("##home_favs", "Pinned Favorites", dash::IconCosmetic, innerW, [this] {
                        drawFavoritesWindow();
                    });
                }
                break;
            }
            case Section::Gameplay: {
                ImGui::BeginGroup();
                drawPanelCard("##gp_level", "Gameplay & Level", dash::IconPlay, colW, [this] {
                    drawLevelWindow();
                });
                ImGui::EndGroup();
                ImGui::SameLine(0.0f, gap);
                ImGui::BeginGroup();
                drawPanelCard("##gp_replay", "Replay Bot", dash::IconReplay, colW, [this] {
                    drawReplayWindow();
                });
                drawPanelCard("##gp_safety", "Cheat Safety", dash::IconShield, colW, [this] {
                    drawCheatSafetyWindow();
                });
                ImGui::EndGroup();
                break;
            }
            case Section::Speedhack: {
                ImGui::BeginGroup();
                drawPanelCard("##sp_speed", "Speedhack", dash::IconSpeed, colW, [this] {
                    drawSpeedhackWindow();
                });
                ImGui::EndGroup();
                ImGui::SameLine(0.0f, gap);
                ImGui::BeginGroup();
                drawPanelCard("##sp_disp", "Display & Physics", dash::IconMonitor, colW, [this] {
                    drawDisplayWindow();
                });
                ImGui::EndGroup();
                break;
            }
            case Section::Cosmetic: {
                ImGui::BeginGroup();
                drawPanelCard("##cos_main", "Cosmetic", dash::IconCosmetic, colW, [this] {
                    drawCosmeticWindow();
                });
                ImGui::EndGroup();
                ImGui::SameLine(0.0f, gap);
                ImGui::BeginGroup();
                drawPanelCard("##cos_shot", "Screenshot Tools", dash::IconMonitor, colW, [this] {
                    drawScreenshotWindow();
                });
                ImGui::EndGroup();
                break;
            }
            case Section::Creator: {
                ImGui::BeginGroup();
                drawPanelCard("##cr_main", "Creator Tools", dash::IconCreator, colW, [this] {
                    drawCreatorWindow();
                });
                ImGui::EndGroup();
                ImGui::SameLine(0.0f, gap);
                ImGui::BeginGroup();
                drawPanelCard("##cr_univ", "Universal", dash::IconCosmetic, colW, [this] {
                    drawUniversalWindow();
                });
                ImGui::EndGroup();
                break;
            }
            case Section::Bypass: {
                ImGui::BeginGroup();
                drawPanelCard("##bp_main", "Bypass", dash::IconBypass, colW, [this] {
                    drawBypassWindow();
                });
                ImGui::EndGroup();
                ImGui::SameLine(0.0f, gap);
                ImGui::BeginGroup();
                drawPanelCard("##bp_safety", "Cheat Safety", dash::IconShield, colW, [this] {
                    drawCheatSafetyWindow();
                });
                drawPanelCard("##bp_axis", "Axis Settings", dash::IconGear, colW, [this] {
                    drawAxisWindow();
                });
                ImGui::EndGroup();
                break;
            }
            case Section::Interface: {
                ImGui::BeginGroup();
                drawPanelCard("##if_status", "Status HUD", dash::IconMonitor, colW, [this] {
                    drawStatusWindow();
                });
                ImGui::EndGroup();
                ImGui::SameLine(0.0f, gap);
                ImGui::BeginGroup();
                drawPanelCard("##if_ui", "Interface", dash::IconInterface, colW, [this] {
                    drawInterfaceWindow();
                });
                drawPanelCard("##if_favs", "Favorites", dash::IconCosmetic, colW, [this] {
                    drawFavoritesWindow();
                });
                ImGui::EndGroup();
                break;
            }
            case Section::Keybinds: {
                ImGui::BeginGroup();
                drawPanelCard("##kb_main", "Keybinds", dash::IconKeybind, colW, [this] {
                    drawKeybindsWindow();
                });
                ImGui::EndGroup();
                ImGui::SameLine(0.0f, gap);
                ImGui::BeginGroup();
                drawPanelCard("##kb_util", "Utilities", dash::IconGear, colW, [this] {
                    drawUtilityWindow();
                });
                ImGui::EndGroup();
                break;
            }
            default:
                break;
        }
    }

    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
}

void Menu::drawPanelByIndex(int panelIndex) {
    switch (panelIndex) {
        case 0:  drawAxisWindow(); break;
        case 1:  drawScreenshotWindow(); break;
        case 2:  drawBypassWindow(); break;
        case 3:  drawSpeedhackWindow(); break;
        case 4:  drawLevelWindow(); break;
        case 5:  drawUniversalWindow(); break;
        case 6:  drawCosmeticWindow(); break;
        case 7:  drawFavoritesWindow(); break;
        case 8:  drawCheatSafetyWindow(); break;
        case 9:  drawCreatorWindow(); break;
        case 10: drawInterfaceWindow(); break;
        case 11: drawDisplayWindow(); break;
        case 12: drawStatusWindow(); break;
        case 13: drawReplayWindow(); break;
        case 14: drawKeybindsWindow(); break;
        case 15: drawUtilityWindow(); break;
        default: break;
    }
}

} // namespace axis::ui
