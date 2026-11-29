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
#include <cmath>

namespace axis::ui {

using core::Config;

void Menu::drawThemeQuickPopup(float scale) {
    static const char* kPresets[] = {
        "Axis Cyan (Default)",
        "Axis Mauve",
        "Axis Rose",
        "Axis Teal",
        "Classic Dark",
        "Crimson",
        "Royal Blue"
    };
    int curPreset = Config::get().getInt("home.theme", 0);
    ImGui::TextColored(dash::col4(dash::accentCol()), "Theme Presets");
    ImGui::Separator();
    for (int i = 0; i < 7; ++i) {
        if (ImGui::RadioButton(kPresets[i], curPreset == i)) {
            Config::get().setInt("home.theme", i);
            switch (i) {
                case 0:
                    Config::get().setColor("home.theme.accent", {0.0f, 0.898f, 1.0f, 1.0f});
                    Config::get().setColor("home.theme.title_accent", {0.0f, 0.898f, 1.0f, 1.0f});
                    Config::get().setColor("home.theme.background", {0.039f, 0.039f, 0.047f, 1.0f});
                    break;
                case 1:
                    Config::get().setColor("home.theme.accent", {0.796f, 0.651f, 0.969f, 1.0f});
                    Config::get().setColor("home.theme.title_accent", {0.796f, 0.651f, 0.969f, 1.0f});
                    Config::get().setColor("home.theme.background", {0.118f, 0.118f, 0.180f, 1.0f});
                    break;
                case 2:
                    Config::get().setColor("home.theme.accent", {0.910f, 0.220f, 0.400f, 1.0f});
                    Config::get().setColor("home.theme.title_accent", {0.910f, 0.220f, 0.400f, 1.0f});
                    Config::get().setColor("home.theme.background", {0.165f, 0.165f, 0.165f, 1.0f});
                    break;
                case 3:
                    Config::get().setColor("home.theme.accent", {0.302f, 0.749f, 0.612f, 1.0f});
                    Config::get().setColor("home.theme.title_accent", {0.302f, 0.749f, 0.612f, 1.0f});
                    Config::get().setColor("home.theme.background", {0.161f, 0.161f, 0.161f, 1.0f});
                    break;
                case 4:
                    Config::get().setColor("home.theme.accent", {0.85f, 0.85f, 0.85f, 1.0f});
                    Config::get().setColor("home.theme.title_accent", {0.22f, 0.22f, 0.22f, 1.0f});
                    Config::get().setColor("home.theme.background", {0.12f, 0.12f, 0.12f, 1.0f});
                    break;
                case 5:
                    Config::get().setColor("home.theme.accent", {0.92f, 0.18f, 0.22f, 1.0f});
                    Config::get().setColor("home.theme.title_accent", {0.92f, 0.18f, 0.22f, 1.0f});
                    Config::get().setColor("home.theme.background", {0.15f, 0.14f, 0.14f, 1.0f});
                    break;
                case 6:
                    Config::get().setColor("home.theme.accent", {0.25f, 0.56f, 0.96f, 1.0f});
                    Config::get().setColor("home.theme.title_accent", {0.25f, 0.56f, 0.96f, 1.0f});
                    Config::get().setColor("home.theme.background", {0.14f, 0.15f, 0.18f, 1.0f});
                    break;
            }
            Config::get().markDirty();
        }
    }
    ImGui::Separator();
    ImGui::SetNextItemWidth(160.0f * scale);
    auto& acc = Config::get().refColor("home.theme.accent", {0.0f, 0.898f, 1.0f, 1.0f});
    if (ImGui::ColorEdit3("Accent", acc.data())) Config::get().markDirty();
    ImGui::SetNextItemWidth(160.0f * scale);
    auto& bg = Config::get().refColor("home.theme.background", {0.039f, 0.039f, 0.047f, 1.0f});
    if (ImGui::ColorEdit3("Background", bg.data())) Config::get().markDirty();
    Theme::toggle("Dark Text", "home.theme.dark_text");
}

void Menu::drawTopBar(float width, float scale, float alpha) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float barH = 56.0f * scale;

    // Topbar divider
    dl->AddLine(ImVec2(p.x, p.y + barH - 1.0f), ImVec2(p.x + width, p.y + barH - 1.0f),
                dash::withAlpha(dash::borderCol(), alpha), 1.0f);

    float padX = 20.0f * scale;
    float btnSz = 34.0f * scale;
    float btnGap = 8.0f * scale;
    float rightActionsW = btnSz * 3.0f + btnGap * 2.0f;

    // Search box (max-width 380px, height 36px, rounded 10px)
    float boxW = std::clamp(380.0f * scale, 180.0f, width - padX * 2.0f - rightActionsW - 16.0f * scale);
    float boxH = 36.0f * scale;
    ImVec2 boxMin(p.x + padX, p.y + (barH - boxH) * 0.5f);
    ImVec2 boxMax(boxMin.x + boxW, boxMin.y + boxH);

    auto& searchStr = Config::get().refString("home.search", "");
    static bool s_searchFocused = false;
    dl->AddRectFilled(boxMin, boxMax, dash::withAlpha(dash::cardCol(), alpha), 10.0f * scale);
    dl->AddRect(boxMin, boxMax,
                dash::withAlpha(s_searchFocused ? dash::accentDimCol() : dash::borderCol(), alpha),
                10.0f * scale);

    dash::drawIcon(dl, dash::IconSearch, ImVec2(boxMin.x + 17.0f * scale, boxMin.y + boxH * 0.5f),
                   14.0f * scale, dash::withAlpha(s_searchFocused ? dash::accentCol() : dash::textDimCol(), alpha));

    ImGuiIO& io = ImGui::GetIO();
    if (io.KeyCtrl && !io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_K, false)) {
        m_focusSearchNextFrame = true;
    }

    float badgeReserve = 58.0f * scale;
    ImGui::SetCursorScreenPos(ImVec2(boxMin.x + 32.0f * scale, boxMin.y + (boxH - ImGui::GetTextLineHeight()) * 0.5f - 1.0f));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, 1.0f));
    ImGui::SetNextItemWidth(std::max(40.0f, boxW - 32.0f * scale - badgeReserve));
    if (m_focusSearchNextFrame) {
        ImGui::SetKeyboardFocusHere();
        m_focusSearchNextFrame = false;
    }
    ImGui::InputTextWithHint("##axis_search", "Search modules, options...", &searchStr);
    s_searchFocused = ImGui::IsItemActive();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);

    // Right-aligned <kbd>Ctrl K</kbd> or clear button inside search box
    if (searchStr.empty()) {
        const char* kbdTxt = "Ctrl K";
        ImFont* font = ImGui::GetFont();
        float kbdSz = std::max(10.0f, ImGui::GetFontSize() * 0.78f);
        ImVec2 tSz = font->CalcTextSizeA(kbdSz, FLT_MAX, 0.0f, kbdTxt);
        float kW = tSz.x + 12.0f * scale;
        float kH = kbdSz + 6.0f * scale;
        ImVec2 kMin(boxMax.x - 10.0f * scale - kW, boxMin.y + (boxH - kH) * 0.5f);
        ImVec2 kMax(kMin.x + kW, kMin.y + kH);
        dl->AddRectFilled(kMin, kMax, dash::withAlpha(IM_COL32(34, 34, 38, 255), alpha), 4.0f * scale);
        dl->AddRect(kMin, kMax, dash::withAlpha(IM_COL32(55, 55, 62, 255), alpha), 4.0f * scale);
        dl->AddText(font, kbdSz, ImVec2(kMin.x + 6.0f * scale, kMin.y + (kH - kbdSz) * 0.5f),
                    dash::withAlpha(dash::textDimCol(), alpha), kbdTxt);
    } else {
        float cSz = 20.0f * scale;
        ImVec2 cPos(boxMax.x - 8.0f * scale - cSz, boxMin.y + (boxH - cSz) * 0.5f);
        ImGui::SetCursorScreenPos(cPos);
        if (ImGui::InvisibleButton("##clear_search", ImVec2(cSz, cSz))) {
            searchStr.clear();
            ImGui::ClearActiveID();
        }
        bool cHover = ImGui::IsItemHovered();
        dl->AddRectFilled(cPos, ImVec2(cPos.x + cSz, cPos.y + cSz),
                          dash::withAlpha(cHover ? dash::cardHoverCol() : IM_COL32(38, 38, 44, 255), alpha),
                          4.0f * scale);
        dash::drawIcon(dl, dash::IconClose, ImVec2(cPos.x + cSz * 0.5f, cPos.y + cSz * 0.5f),
                       10.0f * scale, dash::withAlpha(cHover ? dash::accentCol() : dash::textDimCol(), alpha));
    }

    // Top-right 3 action buttons matching HTML: Sun (Theme), Gear/Profile (Settings), X (Close)
    float rightX = p.x + width - padX - rightActionsW;
    float btnY = p.y + (barH - btnSz) * 0.5f;

    ImGui::SetCursorScreenPos(ImVec2(rightX, btnY));
    bool themeOpen = ImGui::IsPopupOpen("##axis_quick_theme");
    if (dash::iconButton("##top_theme", dash::IconSun, scale, alpha, themeOpen)) {
        ImGui::OpenPopup("##axis_quick_theme");
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Theme & Colors");
    if (ImGui::BeginPopup("##axis_quick_theme")) {
        drawThemeQuickPopup(scale);
        ImGui::EndPopup();
    }

    ImGui::SetCursorScreenPos(ImVec2(rightX + btnSz + btnGap, btnY));
    if (dash::iconButton("##top_settings", dash::IconGear, scale, alpha, m_showSettings)) {
        m_showSettings = !m_showSettings;
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Axis Settings");

    ImGui::SetCursorScreenPos(ImVec2(rightX + (btnSz + btnGap) * 2.0f, btnY));
    if (dash::iconButton("##top_close", dash::IconClose, scale, alpha)) {
        toggle();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Close (Tab)");

    // Advance ImGui cursor deterministically below TopBar
    ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + barH));
    ImGui::Dummy(ImVec2(width, 0.0f));
}

void Menu::drawBottomBar(float width, float scale, float alpha) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float barH = 36.0f * scale;
    ImVec2 p = ImGui::GetCursorScreenPos();

    dl->AddRectFilled(p, ImVec2(p.x + width, p.y + barH),
                      dash::withAlpha(dash::sidebarCol(), alpha),
                      16.0f * scale, ImDrawFlags_RoundCornersBottomRight);
    dl->AddLine(ImVec2(p.x, p.y), ImVec2(p.x + width, p.y),
                dash::withAlpha(dash::borderCol(), alpha), 1.0f);

    ImFont* font = ImGui::GetFont();
    float smallSz = std::max(10.5f, ImGui::GetFontSize() * 0.82f);
    float midY = p.y + (barH - smallSz) * 0.5f;
    float curX = p.x + 20.0f * scale;

    // Green live dot + "Live"
    dl->AddCircleFilled(ImVec2(curX + 3.0f * scale, p.y + barH * 0.5f), 3.0f * scale,
                        dash::withAlpha(dash::kColSuccess, alpha), 10);
    curX += 11.0f * scale;
    dl->AddText(font, smallSz, ImVec2(curX, midY), dash::withAlpha(dash::textDimCol(), alpha), "Live");
    curX += font->CalcTextSizeA(smallSz, FLT_MAX, 0.0f, "Live").x + 14.0f * scale;

    auto drawStatPair = [&](const char* lbl, const std::string& val) {
        dl->AddText(font, smallSz, ImVec2(curX, midY), dash::withAlpha(dash::textDimCol(), alpha), lbl);
        curX += font->CalcTextSizeA(smallSz, FLT_MAX, 0.0f, lbl).x + 4.0f * scale;
        dl->AddText(font, smallSz, ImVec2(curX, midY), dash::withAlpha(dash::textCol(), alpha), val.c_str());
        curX += font->CalcTextSizeA(smallSz, FLT_MAX, 0.0f, val.c_str()).x + 14.0f * scale;
    };

    float fps = hacks::getMeasuredFPS();
    if (fps < 1.0f) fps = ImGui::GetIO().Framerate;
    int cps = hacks::getCurrentCPS();
    auto const& rt = hacks::getRuntimeState();

    drawStatPair("FPS", fmt::format("{:.0f}", fps));
    drawStatPair("CPS", fmt::format("{}", cps));
    drawStatPair("Best", fmt::format("{:.0f}%", rt.bestRunEnd));

    if (rt.trippedSafeMode) {
        dl->AddText(font, smallSz, ImVec2(curX, midY), dash::withAlpha(dash::kColWarning, alpha), "Safe Mode Active");
    }

    // Right side version string ("Axis v1.1.0 • Geode")
    std::string verNum = geode::Mod::get()->getVersion().toVString();
    std::string prefix = "Axis ";
    std::string suffix = " • Geode";
    float w1 = font->CalcTextSizeA(smallSz, FLT_MAX, 0.0f, prefix.c_str()).x;
    float w2 = font->CalcTextSizeA(smallSz, FLT_MAX, 0.0f, verNum.c_str()).x;
    float w3 = font->CalcTextSizeA(smallSz, FLT_MAX, 0.0f, suffix.c_str()).x;
    float rightStart = p.x + width - 20.0f * scale - (w1 + w2 + w3);
    dl->AddText(font, smallSz, ImVec2(rightStart, midY), dash::withAlpha(dash::textDimCol(), alpha), prefix.c_str());
    dl->AddText(font, smallSz, ImVec2(rightStart + w1, midY), dash::withAlpha(dash::accentCol(), alpha), verNum.c_str());
    dl->AddText(font, smallSz, ImVec2(rightStart + w1 + w2, midY), dash::withAlpha(dash::textDimCol(), alpha), suffix.c_str());

    ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + barH));
    ImGui::Dummy(ImVec2(width, 0.0f));
}

void Menu::drawSettingsWindow(float scale) {
    ImGui::SetNextWindowSize(ImVec2(400.0f * scale, 520.0f * scale), ImGuiCond_FirstUseEver);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 12.0f * scale);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, dash::col4(dash::sidebarCol()));
    ImGui::PushStyleColor(ImGuiCol_Border, dash::col4(dash::borderCol()));

    if (ImGui::Begin("Axis Settings", &m_showSettings, ImGuiWindowFlags_NoSavedSettings)) {
        drawAxisWindow();
    }
    ImGui::End();

    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(2);
}

} // namespace axis::ui
