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

// ===========================================================================
//  Frame
// ===========================================================================
void Menu::draw() {
    auto& io = ImGui::GetIO();
    float dt = std::clamp(io.DeltaTime, 0.0f, 0.1f);

    if (m_clearSearchInput) {
        m_clearSearchInput = false;
        Config::get().setString("home.search", "");
        ImGui::ClearActiveID();
    }

    // Flush any debounced config edits safely on the main thread
    Config::get().flushSave(false);

    float userScale = Config::get().getFloat("home.scale", 1.0f);
    if (Config::get().getBool("home.auto_scale", false)) {
        userScale = 1.0f;
    }
    float rawResScale = (io.DisplaySize.x > 0.0f) ? (io.DisplaySize.x / 1920.0f) : 1.0f;
    float effectiveScale = std::clamp(rawResScale * userScale, 0.45f, 2.5f);

    float target = m_isOpen ? 1.0f : 0.0f;
    m_animProgress += (target - m_animProgress) * std::clamp(dt * 18.0f, 0.0f, 1.0f);
    if (std::abs(target - m_animProgress) < 0.004f) {
        m_animProgress = target;
    }

    if (!m_isOpen && m_animProgress <= 0.0f) {
        ImGuiCocos::get().setInputMode(ImGuiCocos::InputMode::Default);
        return;
    }

    ImGuiCocos::get().setInputMode(
        m_isOpen ? ImGuiCocos::InputMode::Blocking : ImGuiCocos::InputMode::Default);

    // Handle Tab, Escape, and custom Alt shortcut key while ImGui has input focus
    if (m_justToggled) {
        m_justToggled = false;
    } else if (m_isOpen && !io.WantTextInput) {
        int altKey = Config::get().getInt("home.shortcut.alt", 0);
        bool altPressed = false;
        if (altKey > 0 && altKey < 512) {
            ImGuiKey ik = KeybindManager::cocosKeyToImGui(static_cast<cocos2d::enumKeyCodes>(altKey));
            if (ik != ImGuiKey_None && ImGui::IsKeyPressed(ik, false)) {
                altPressed = true;
            }
        }
        bool anyPopup = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId);
        if (ImGui::IsKeyPressed(ImGuiKey_Tab, false) || altPressed ||
            (ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !anyPopup)) {
            toggle();
        }
    } else if (m_isOpen && io.WantTextInput) {
        // Allow Tab to close menu cleanly even while search box has focus
        if (ImGui::IsKeyPressed(ImGuiKey_Tab, false)) {
            toggle();
        }
    }

    Theme::applyStyle(effectiveScale);
    applyDashboardStyle(effectiveScale);

    // Select crisp native font closest to target pixel height (14.2px at 1080p for sleek compact rows)
    float targetFontPx = 14.2f * effectiveScale;
    ImFont* activeFont = m_font;
    float activeFontBaseSz = 18.0f;
    if (!m_sizedFonts.empty()) {
        float bestDiff = 1e9f;
        for (auto const& [sz, f] : m_sizedFonts) {
            float diff = std::abs(sz - targetFontPx);
            if (diff < bestDiff) {
                bestDiff = diff;
                activeFont = f;
                activeFontBaseSz = sz;
            }
        }
    }
    if (activeFont) {
        io.FontGlobalScale = std::clamp(targetFontPx / activeFontBaseSz, 0.70f, 1.35f);
        ImGui::PushFont(activeFont);
    } else {
        io.FontGlobalScale = std::clamp(effectiveScale, 0.6f, 1.6f);
    }

    // Draw Axis watermark at bottom-right of screen while the dashboard is visible
    if (m_watermarkFont && m_animProgress > 0.001f) {
        auto* bgDl = ImGui::GetBackgroundDrawList();
        float wmFontSize = 46.0f * effectiveScale;
        std::string wmText = fmt::format("Axis {}", Mod::get()->getVersion().toVString());
        ImVec2 wmSz = m_watermarkFont->CalcTextSizeA(wmFontSize, FLT_MAX, 0.0f, wmText.c_str());
        ImVec2 wmPos(
            io.DisplaySize.x - wmSz.x - 14.0f * effectiveScale,
            io.DisplaySize.y - wmSz.y - 12.0f * effectiveScale
        );
        float wmAlpha = std::clamp(m_animProgress * 0.38f, 0.0f, 1.0f);
        ImU32 shadowCol = ImGui::ColorConvertFloat4ToU32(ImVec4(0.0f, 0.0f, 0.0f, wmAlpha * 0.9f));
        ImU32 wmCol = ImGui::ColorConvertFloat4ToU32(ImVec4(0.96f, 0.96f, 0.98f, wmAlpha));
        bgDl->AddText(m_watermarkFont, wmFontSize, ImVec2(wmPos.x + 1.5f * effectiveScale, wmPos.y + 1.5f * effectiveScale), shadowCol, wmText.c_str());
        bgDl->AddText(m_watermarkFont, wmFontSize, wmPos, wmCol, wmText.c_str());
    }

    m_lastDisplaySize = io.DisplaySize;
    drawShell(io.DisplaySize, effectiveScale, std::clamp(m_animProgress, 0.0f, 1.0f));

    if (activeFont) {
        ImGui::PopFont();
    }
}

// ===========================================================================
//  Shell: sidebar + top bar + content + status bar
// ===========================================================================
void Menu::drawShell(ImVec2 displaySize, float scale, float alpha) {
    float winW = std::min(std::round(1100.0f * scale), displaySize.x * 0.96f);
    float winH = std::min(std::round(680.0f * scale), displaySize.y * 0.94f);

    ImGui::SetNextWindowSize(ImVec2(winW, winH), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(
        ImVec2((displaySize.x - winW) * 0.5f, (displaySize.y - winH) * 0.5f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints(
        ImVec2(760.0f * scale, 440.0f * scale), ImVec2(displaySize.x, displaySize.y));

    ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoTitleBar |
        ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoScrollWithMouse;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 16.0f * scale);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, alpha);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, col4(kColBg));
    ImGui::PushStyleColor(ImGuiCol_Border, col4(kColBorder));

    if (ImGui::Begin("##axis_dashboard", nullptr, flags)) {
        float fullH = ImGui::GetContentRegionAvail().y;
        float sidebarW = std::round(220.0f * scale);

        ImGui::PushStyleColor(ImGuiCol_ChildBg, col4(kColSidebar));
        ImGui::BeginChild("##axis_sidebar", ImVec2(sidebarW, fullH), false, ImGuiWindowFlags_NoScrollbar);
        ImGui::PopStyleColor();
        drawSidebar(sidebarW, fullH, scale, alpha);
        ImGui::EndChild();

        ImGui::SameLine(0.0f, 0.0f);

        ImGui::BeginChild("##axis_main", ImVec2(0.0f, fullH), false, ImGuiWindowFlags_NoScrollbar);
        float topH = std::round(56.0f * scale);
        float barH = std::round(34.0f * scale);
        float mainW = ImGui::GetContentRegionAvail().x;
        drawTopBar(mainW, scale, alpha);
        drawSectionBody(mainW, fullH - topH - barH, scale, alpha);
        drawBottomBar(mainW, scale, alpha);
        ImGui::EndChild();
    }
    ImGui::End();

    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(4);

    if (m_showSettings) {
        drawSettingsWindow(scale);
    }
}

void Menu::drawSidebar(float width, float height, float scale, float alpha) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 origin = ImGui::GetWindowPos();
    dl->AddLine(
        ImVec2(origin.x + width - 1.0f, origin.y),
        ImVec2(origin.x + width - 1.0f, origin.y + height),
        withAlpha(kColBorder, alpha), 1.0f);

    float padX = std::round(14.0f * scale);
    float y = std::round(16.0f * scale);

    // Logo
    float box = std::round(34.0f * scale);
    ImVec2 logo(origin.x + padX, origin.y + y);
    dl->AddRectFilled(logo, ImVec2(logo.x + box, logo.y + box), withAlpha(IM_COL32(17, 17, 17, 255), alpha), 10.0f * scale);
    dl->AddRect(logo, ImVec2(logo.x + box, logo.y + box), withAlpha(IM_COL32(51, 51, 51, 255), alpha), 10.0f * scale);
    drawIcon(dl, IconLogo, ImVec2(logo.x + box * 0.5f, logo.y + box * 0.5f), box * 0.6f, withAlpha(kColAccent, alpha));

    float textY = logo.y + (box - ImGui::GetTextLineHeight()) * 0.5f;
    ImVec2 namePos(logo.x + box + 10.0f * scale, textY);
    dl->AddText(namePos, withAlpha(kColText, alpha), "Axis");
    dl->AddText(ImVec2(namePos.x + ImGui::CalcTextSize("Axis").x + 1.0f, textY), withAlpha(kColAccent, alpha), ".");

    // Separator under the logo
    float sepY = logo.y + box + 14.0f * scale;
    dl->AddLine(ImVec2(origin.x + padX, sepY), ImVec2(origin.x + width - padX, sepY), withAlpha(kColBorder, alpha));

    // Navigation
    float itemW = width - padX * 2.0f;
    ImGui::SetCursorPos(ImVec2(padX, sepY - origin.y + 10.0f * scale));

    static const char* labels[] = {"Home", "Gameplay", "Speedhack", "Cosmetic", "Creator", "Bypass", "Interface", "Keybinds"};
    static const int icons[] = {IconHome, IconPlay, IconBolt, IconSparkle, IconWrench, IconShield, IconSliders, IconKey};

    for (int i = 0; i < static_cast<int>(Section::Count); ++i) {
        bool active = (static_cast<int>(m_section) == i);
        if (navItem(labels[i], icons[i], active, itemW, scale, alpha)) {
            m_section = static_cast<Section>(i);
        }
        ImGui::Dummy(ImVec2(0.0f, 2.0f * scale));
    }

    // Footer status pill
    int activeCheats = static_cast<int>(Config::get().getActiveCheatNames().size());
    bool danger = activeCheats > 0;
    std::string pill = danger
        ? fmt::format("{} cheat attivi", activeCheats)
        : std::string("Nessun cheat");
    ImU32 pillCol = danger ? kColDanger : kColSuccess;

    float pillH = std::round(28.0f * scale);
    ImVec2 pillPos(origin.x + padX, origin.y + height - pillH - 14.0f * scale);
    dl->AddLine(
        ImVec2(origin.x + padX, pillPos.y - 8.0f * scale),
        ImVec2(origin.x + width - padX, pillPos.y - 8.0f * scale),
        withAlpha(kColBorder, alpha));
    dl->AddRectFilled(
        pillPos, ImVec2(pillPos.x + itemW, pillPos.y + pillH),
        withAlpha(danger ? IM_COL32(255, 59, 92, 26) : IM_COL32(0, 230, 118, 24), alpha), pillH * 0.5f);
    dl->AddRect(
        pillPos, ImVec2(pillPos.x + itemW, pillPos.y + pillH),
        withAlpha(pillCol, alpha * 0.45f), pillH * 0.5f);
    dl->AddCircleFilled(
        ImVec2(pillPos.x + 14.0f * scale, pillPos.y + pillH * 0.5f), 3.2f * scale,
        withAlpha(pillCol, alpha));
    dl->AddText(
        ImVec2(pillPos.x + 24.0f * scale, pillPos.y + (pillH - ImGui::GetTextLineHeight()) * 0.5f),
        withAlpha(pillCol, alpha), pill.c_str());
}

} // namespace axis::ui
