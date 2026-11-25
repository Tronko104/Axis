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

void Menu::drawTopBar(float width, float scale, float alpha) {
    auto& io = ImGui::GetIO();
    float h = std::round(56.0f * scale);
    ImVec2 origin = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddLine(ImVec2(origin.x, origin.y + h), ImVec2(origin.x + width, origin.y + h), withAlpha(kColBorder, alpha));

    float padX = std::round(20.0f * scale);
    float boxH = std::round(36.0f * scale);
    float boxW = std::min(std::round(380.0f * scale), std::max(160.0f * scale, width - 220.0f * scale));
    ImVec2 box(origin.x + padX, origin.y + (h - boxH) * 0.5f);
    dl->AddRectFilled(box, ImVec2(box.x + boxW, box.y + boxH), withAlpha(kColCard, alpha), 10.0f * scale);
    dl->AddRect(box, ImVec2(box.x + boxW, box.y + boxH), withAlpha(kColBorder, alpha), 10.0f * scale);
    drawIcon(dl, IconSearch, ImVec2(box.x + 16.0f * scale, box.y + boxH * 0.5f), 13.0f * scale, withAlpha(kColTextDim, alpha));

    ImGui::SetCursorScreenPos(ImVec2(box.x + 30.0f * scale, box.y + (boxH - ImGui::GetFrameHeight()) * 0.5f));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_Text, col4(kColText));
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, col4(kColTextDim));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, 1.0f));
    ImGui::SetNextItemWidth(boxW - 56.0f * scale);
    auto& searchStr = Config::get().refString("home.search", "");
    if (m_focusSearchNextFrame) {
        ImGui::SetKeyboardFocusHere();
        m_focusSearchNextFrame = false;
    }
    ImGui::InputTextWithHint("##axis_search", "Cerca moduli, opzioni...", &searchStr);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(5);

    if (io.KeyCtrl && !io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_K, false)) {
        m_focusSearchNextFrame = true;
    }

    // Right-side actions
    float btn = std::round(34.0f * scale);
    float gap = std::round(8.0f * scale);
    float x = origin.x + width - padX - btn;
    float y = origin.y + (h - btn) * 0.5f;

    ImGui::SetCursorScreenPos(ImVec2(x, y));
    if (iconButton("##axis_close", IconClose, scale, alpha)) {
        toggle();
    }
    x -= btn + gap;
    ImGui::SetCursorScreenPos(ImVec2(x, y));
    if (iconButton("##axis_settings", IconGear, scale, alpha)) {
        m_showSettings = !m_showSettings;
    }
    x -= btn + gap;
    ImGui::SetCursorScreenPos(ImVec2(x, y));
    if (iconButton("##axis_home", IconHome, scale, alpha)) {
        m_section = Section::Home;
    }

    ImGui::SetCursorPos(ImVec2(0.0f, h));
}

void Menu::drawBottomBar(float width, float scale, float alpha) {
    float h = std::round(34.0f * scale);
    ImGui::SetCursorPos(ImVec2(0.0f, ImGui::GetWindowHeight() - h - ImGui::GetStyle().WindowPadding.y));
    ImVec2 origin = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    dl->AddRectFilled(origin, ImVec2(origin.x + width, origin.y + h), withAlpha(kColSidebar, alpha));
    dl->AddLine(ImVec2(origin.x, origin.y), ImVec2(origin.x + width, origin.y), withAlpha(kColBorder, alpha));

    float textY = origin.y + (h - ImGui::GetTextLineHeight()) * 0.5f;
    float x = origin.x + 16.0f * scale;

    dl->AddCircleFilled(ImVec2(x + 3.0f * scale, origin.y + h * 0.5f), 3.2f * scale, withAlpha(kColSuccess, alpha));
    x += 12.0f * scale;
    dl->AddText(ImVec2(x, textY), withAlpha(kColSuccess, alpha), "Live");
    x += ImGui::CalcTextSize("Live").x + 18.0f * scale;

    std::string fps = fmt::format("FPS {:.0f}", ImGui::GetIO().Framerate);
    dl->AddText(ImVec2(x, textY), withAlpha(kColTextDim, alpha), fps.c_str());
    x += ImGui::CalcTextSize(fps.c_str()).x + 18.0f * scale;

    int activeCheats = static_cast<int>(Config::get().getActiveCheatNames().size());
    std::string cheats = fmt::format("{} cheat attivi", activeCheats);
    dl->AddText(ImVec2(x, textY), withAlpha(kColTextDim, alpha), cheats.c_str());

    std::string version = fmt::format("Axis v{} • Geode", Mod::get()->getVersion().toVString());
    float vx = origin.x + width - 16.0f * scale - ImGui::CalcTextSize(version.c_str()).x;
    dl->AddText(ImVec2(vx, textY), withAlpha(kColTextDim, alpha), version.c_str());
}

void Menu::drawSettingsWindow(float scale) {
    ImGui::SetNextWindowSize(ImVec2(620.0f * scale, 460.0f * scale), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));

    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 14.0f * scale);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f * scale, 12.0f * scale));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, col4(kColBg));
    ImGui::PushStyleColor(ImGuiCol_Border, col4(kColBorder));

    if (ImGui::Begin("Impostazioni Axis", &m_showSettings, ImGuiWindowFlags_NoSavedSettings)) {
        drawAxisWindow();
    }
    ImGui::End();

    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(2);
}

} // namespace axis::ui
