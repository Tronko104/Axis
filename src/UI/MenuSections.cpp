#include "Menu.hpp"
#include "DashboardUI.hpp"
#include "Theme.hpp"
#include "../Core/Config.hpp"
#include "../Core/KeybindManager.hpp"

#include <Geode/Geode.hpp>
#include <imgui-cocos.hpp>
#include <imgui_internal.h>
#include <misc/cpp/imgui_stdlib.h>
#include <algorithm>
#include <cmath>
#include <filesystem>

using namespace geode::prelude;
using axis::core::Config;
using axis::core::KeybindManager;
using namespace axis::ui::dashboard;

namespace axis::ui {

void Menu::drawSectionBody(float width, float height, float scale, float alpha) {
    float padX = std::round(20.0f * scale);
    float innerW = width - padX * 2.0f;
    float colGap = std::round(14.0f * scale);

    ImGui::BeginChild("##axis_body", ImVec2(width, height), false, ImGuiWindowFlags_NoScrollbar);

    float y = std::round(16.0f * scale);

    if (m_section == Section::Home) {
        ImGui::SetCursorPos(ImVec2(padX, y));
        ImGui::TextColored(col4(kColTextDim), "QUICK ACCESS");
        y += ImGui::GetTextLineHeight() + std::round(8.0f * scale);

        struct Chip { const char* label; const char* key; };
        static const Chip chips[] = {
            {"Noclip", "level.noclip"},
            {"Speedhack", "speedhack.enabled"},
            {"Safe Mode", "cheat_safety.safe_mode"},
            {"StartPos Switcher", "level.startpos_switcher"},
            {"Hitboxes", "level.show_hitboxes"},
            {"Practice Music", "level.practice_music"},
            {"Trajectory", "level.show_trajectory"},
        };

        float rowStartY = y;
        float x = padX;
        for (auto const& chip : chips) {
            float w = std::round(ImGui::CalcTextSize(chip.label).x + 34.0f * scale);
            if (x > padX && x + w > padX + innerW) {
                x = padX;
                y += std::round(32.0f * scale);
            }
            ImGui::SetCursorPos(ImVec2(x, y));
            quickChip(chip.label, chip.key, scale, alpha);
            x += w + std::round(8.0f * scale);
        }
        y = std::max(y, rowStartY) + std::round(30.0f * scale);
    } else {
        static const char* titles[] = {
            "Home", "Gameplay", "Speedhack", "Cosmetic", "Creator", "Bypass", "Interface", "Keybinds"
        };
        ImGui::SetCursorPos(ImVec2(padX, y));
        ImGui::TextColored(col4(kColTextDim), "%s", titles[static_cast<int>(m_section)]);
        y += ImGui::GetTextLineHeight() + std::round(10.0f * scale);
    }

    float restH = height - y;
    if (restH < 40.0f * scale) {
        restH = 40.0f * scale;
    }

    auto drawColumn = [&](const char* id, float w, const int* panels, const char* const* names, const char* const* titles, int count) {
        ImGui::BeginChild(id, ImVec2(w, restH), false, ImGuiWindowFlags_None);
        float cardW = ImGui::GetContentRegionAvail().x;
        for (int i = 0; i < count; ++i) {
            drawPanelCard(panels[i], names[i], titles[i], cardW, scale, alpha);
        }
        ImGui::EndChild();
    };

    static const int homeA[]      = {9, 3};
    static const int homeB[]      = {7, 15};
    static const char* homeAn[]   = {"cheat_safety", "speedhack"};
    static const char* homeBn[]   = {"status", "favorites"};
    static const char* homeAt[]   = {"Noclip & Safety", "Speed & Physics"};
    static const char* homeBt[]   = {"Status HUD", "Favorites"};

    static const int gameplayA[]  = {6};
    static const int gameplayB[]  = {8, 14};
    static const char* gameplayAn[] = {"level"};
    static const char* gameplayBn[] = {"universal", "replay"};
    static const char* gameplayAt[] = {"Level"};
    static const char* gameplayBt[] = {"Universal", "Replay"};

    static const int cosmeticA[]  = {5};
    static const int cosmeticB[]  = {11};
    static const char* cosmeticAn[] = {"cosmetic"};
    static const char* cosmeticBn[] = {"display"};
    static const char* cosmeticAt[] = {"Cosmetic"};
    static const char* cosmeticBt[] = {"Display"};

    static const int interfaceA[] = {10, 7};
    static const int interfaceB[] = {13, 1};
    static const char* interfaceAn[] = {"interface", "status"};
    static const char* interfaceBn[] = {"utility", "screenshot"};
    static const char* interfaceAt[] = {"Interface", "Status HUD"};
    static const char* interfaceBt[] = {"Utility", "Screenshot"};

    static const int single[] = {3};
    static const char* singleN[] = {"speedhack"};
    static const char* singleT[] = {"Speedhack"};

    ImGui::SetCursorPos(ImVec2(padX, y));

    switch (m_section) {
        case Section::Home: {
            float colW = (innerW - colGap) * 0.5f;
            drawColumn("##home_colA", colW, homeA, homeAn, homeAt, 2);
            ImGui::SameLine(0.0f, colGap);
            drawColumn("##home_colB", colW, homeB, homeBn, homeBt, 2);
            break;
        }
        case Section::Gameplay: {
            float colW = (innerW - colGap) * 0.5f;
            drawColumn("##gp_colA", colW, gameplayA, gameplayAn, gameplayAt, 1);
            ImGui::SameLine(0.0f, colGap);
            drawColumn("##gp_colB", colW, gameplayB, gameplayBn, gameplayBt, 2);
            break;
        }
        case Section::Speedhack: {
            drawColumn("##sh_col", innerW, single, singleN, singleT, 1);
            break;
        }
        case Section::Cosmetic: {
            float colW = (innerW - colGap) * 0.5f;
            drawColumn("##cos_colA", colW, cosmeticA, cosmeticAn, cosmeticAt, 1);
            ImGui::SameLine(0.0f, colGap);
            drawColumn("##cos_colB", colW, cosmeticB, cosmeticBn, cosmeticBt, 1);
            break;
        }
        case Section::Creator: {
            static const int p[] = {4};
            static const char* n[] = {"creator"};
            static const char* t[] = {"Creator"};
            drawColumn("##cr_col", innerW, p, n, t, 1);
            break;
        }
        case Section::Bypass: {
            static const int p[] = {2};
            static const char* n[] = {"bypass"};
            static const char* t[] = {"Bypass"};
            drawColumn("##by_col", innerW, p, n, t, 1);
            break;
        }
        case Section::Interface: {
            float colW = (innerW - colGap) * 0.5f;
            drawColumn("##if_colA", colW, interfaceA, interfaceAn, interfaceAt, 2);
            ImGui::SameLine(0.0f, colGap);
            drawColumn("##if_colB", colW, interfaceB, interfaceBn, interfaceBt, 2);
            break;
        }
        case Section::Keybinds: {
            static const int p[] = {12};
            static const char* n[] = {"keybinds"};
            static const char* t[] = {"Keybinds"};
            drawColumn("##kb_col", innerW, p, n, t, 1);
            break;
        }
        default:
            break;
    }

    ImGui::EndChild();
}

void Menu::drawPanelByIndex(int panelIndex) {
    switch (panelIndex) {
        case 0:  drawAxisWindow(); break;
        case 1:  drawScreenshotWindow(); break;
        case 2:  drawBypassWindow(); break;
        case 3:  drawSpeedhackWindow(); break;
        case 4:  drawCreatorWindow(); break;
        case 5:  drawCosmeticWindow(); break;
        case 6:  drawLevelWindow(); break;
        case 7:  drawStatusWindow(); break;
        case 8:  drawUniversalWindow(); break;
        case 9:  drawCheatSafetyWindow(); break;
        case 10: drawInterfaceWindow(); break;
        case 11: drawDisplayWindow(); break;
        case 12: drawKeybindsWindow(); break;
        case 13: drawUtilityWindow(); break;
        case 14: drawReplayWindow(); break;
        case 15: drawFavoritesWindow(); break;
        default: break;
    }
}

} // namespace axis::ui
