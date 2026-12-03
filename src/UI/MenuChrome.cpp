#include "Menu.hpp"
#include "CommandPalette.hpp"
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
#include <string>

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
    ImGui::SameLine();
    ImGui::TextDisabled("Live");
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
    ImGui::SetNextItemWidth(180.0f * scale);
    auto& acc = Config::get().refColor("home.theme.accent", {0.0f, 0.898f, 1.0f, 1.0f});
    if (ImGui::ColorEdit3("Accent", acc.data())) Config::get().markDirty();
    ImGui::SetNextItemWidth(180.0f * scale);
    auto& bg = Config::get().refColor("home.theme.background", {0.039f, 0.039f, 0.047f, 1.0f});
    if (ImGui::ColorEdit3("Background", bg.data())) Config::get().markDirty();
    Theme::toggle("Dark Text", "home.theme.dark_text");
}

void Menu::drawTopBar(float width, float scale, float alpha) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float barH = 56.0f * scale;
    ImFont* font = ImGui::GetFont();
    auto& cfg = Config::get();

    dl->AddLine(ImVec2(p.x, p.y + barH - 1.0f), ImVec2(p.x + width, p.y + barH - 1.0f),
                dash::withAlpha(dash::borderCol(), alpha), 1.0f);

    static const char* kSectionNames[] = {
        "Home", "Gameplay", "Speedhack", "Bot", "Cosmetic",
        "Creator", "Bypass", "Interface", "Keybinds"
    };
    int secIdx = std::clamp(static_cast<int>(m_section), 0, 8);

    float padX = 20.0f * scale;
    float btnSz = 32.0f * scale;
    float btnGap = 7.0f * scale;
    constexpr int kBtnCount = 4; // undo, theme, profiles, close
    float actionsW = btnSz * kBtnCount + btnGap * (kBtnCount - 1);

    // ---- Breadcrumb -------------------------------------------------------
    float microSz = std::max(10.0f, ImGui::GetFontSize() * 0.82f);
    float nameSz = ImGui::GetFontSize();
    std::string crumbRoot = "Axis";
    const char* crumbLeaf = kSectionNames[secIdx];
    float rootW = font->CalcTextSizeA(microSz, FLT_MAX, 0.0f, crumbRoot.c_str()).x;
    float leafW = font->CalcTextSizeA(nameSz, FLT_MAX, 0.0f, crumbLeaf).x;
    float crumbW = rootW + leafW + 26.0f * scale;

    float crumbX = p.x + padX;
    bool showCrumb = width > 560.0f * scale;
    if (showCrumb) {
        float midY = p.y + barH * 0.5f;
        dl->AddText(font, microSz, ImVec2(crumbX, midY - microSz * 0.5f),
                    dash::withAlpha(dash::textDimCol(), 0.85f * alpha), crumbRoot.c_str());
        float slashX = crumbX + rootW + 8.0f * scale;
        dl->AddLine(ImVec2(slashX + 3.0f * scale, midY - 6.0f * scale),
                    ImVec2(slashX - 2.0f * scale, midY + 6.0f * scale),
                    dash::withAlpha(dash::borderCol(), alpha), 1.2f);
        dl->AddText(font, nameSz, ImVec2(crumbX + rootW + 18.0f * scale, midY - nameSz * 0.5f),
                    dash::withAlpha(dash::textCol(), alpha), crumbLeaf);
    }

    // ---- Search field -----------------------------------------------------
    float searchStart = showCrumb ? crumbX + crumbW + 14.0f * scale : p.x + padX;
    float rightX = p.x + width - padX - actionsW;
    float searchMax = rightX - searchStart - 14.0f * scale;
    float boxH = 34.0f * scale;
    float searchW = std::clamp(searchMax, 120.0f, 420.0f * scale);
    ImVec2 boxMin(searchStart, p.y + (barH - boxH) * 0.5f);
    ImVec2 boxMax(boxMin.x + searchW, boxMin.y + boxH);

    auto& searchStr = cfg.refString("home.search", "");
    static bool s_searchFocused = false;
    dl->AddRectFilled(boxMin, boxMax, dash::withAlpha(dash::cardCol(), alpha), 10.0f * scale);
    dl->AddRect(boxMin, boxMax,
                dash::withAlpha(s_searchFocused ? dash::accentDimCol() : dash::borderCol(), alpha),
                10.0f * scale);

    dash::drawIcon(dl, dash::IconSearch, ImVec2(boxMin.x + 16.0f * scale, boxMin.y + boxH * 0.5f),
                   13.0f * scale,
                   dash::withAlpha(s_searchFocused ? dash::accentCol() : dash::textDimCol(), alpha));

    ImGuiIO& io = ImGui::GetIO();
    float badgeReserve = 56.0f * scale;
    ImGui::SetCursorScreenPos(ImVec2(boxMin.x + 30.0f * scale,
                                     boxMin.y + (boxH - ImGui::GetTextLineHeight()) * 0.5f - 1.0f));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, 1.0f));
    ImGui::SetNextItemWidth(std::max(40.0f, searchW - 30.0f * scale - badgeReserve));
    if (m_focusSearchNextFrame) {
        ImGui::SetKeyboardFocusHere();
        m_focusSearchNextFrame = false;
    }
    ImGui::InputTextWithHint("##axis_search", "Filter this view...", &searchStr);
    s_searchFocused = ImGui::IsItemActive();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);

    if (searchStr.empty()) {
        const char* kbdTxt = "Ctrl K";
        float kbdSz = std::max(9.5f, ImGui::GetFontSize() * 0.74f);
        ImVec2 tSz = font->CalcTextSizeA(kbdSz, FLT_MAX, 0.0f, kbdTxt);
        float kW = tSz.x + 12.0f * scale;
        float kH = kbdSz + 6.0f * scale;
        ImVec2 kMin(boxMax.x - 8.0f * scale - kW, boxMin.y + (boxH - kH) * 0.5f);
        ImVec2 kMax(kMin.x + kW, kMin.y + kH);
        dl->AddRectFilled(kMin, kMax, dash::withAlpha(dash::surfaceHighCol(), 0.85f * alpha), 5.0f * scale);
        dl->AddText(font, kbdSz, ImVec2(kMin.x + 6.0f * scale, kMin.y + (kH - kbdSz) * 0.5f),
                    dash::withAlpha(dash::textDimCol(), alpha), kbdTxt);
    } else {
        float cSz = 20.0f * scale;
        ImVec2 cPos(boxMax.x - 7.0f * scale - cSz, boxMin.y + (boxH - cSz) * 0.5f);
        ImGui::SetCursorScreenPos(cPos);
        if (ImGui::InvisibleButton("##clear_search", ImVec2(cSz, cSz))) {
            searchStr.clear();
            ImGui::ClearActiveID();
        }
        bool cHover = ImGui::IsItemHovered();
        dl->AddRectFilled(cPos, ImVec2(cPos.x + cSz, cPos.y + cSz),
                          dash::withAlpha(cHover ? dash::cardHoverCol() : dash::surfaceHighCol(), alpha),
                          5.0f * scale);
        dash::drawIcon(dl, dash::IconClose, ImVec2(cPos.x + cSz * 0.5f, cPos.y + cSz * 0.5f),
                       9.0f * scale, dash::withAlpha(cHover ? dash::accentCol() : dash::textDimCol(), alpha));
    }

    // ---- Actions ----------------------------------------------------------
    float btnY = p.y + (barH - btnSz) * 0.5f;

    // Undo (with a live count of journaled changes)
    ImGui::SetCursorScreenPos(ImVec2(rightX, btnY));
    bool undoOpen = ImGui::IsPopupOpen("##axis_history_popover");
    if (dash::iconButton("##top_undo", dash::IconUndo, scale, alpha, undoOpen)) {
        ImGui::OpenPopup("##axis_history_popover");
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Recent changes (Ctrl Z to undo)");
    {
        auto const& journal = cfg.journal();
        if (!journal.empty()) {
            float r = 8.0f * scale;
            ImVec2 c(rightX + btnSz - 5.0f * scale, btnY + 5.0f * scale);
            dl->AddCircleFilled(c, r, dash::withAlpha(dash::accentAltCol(), alpha), 14);
            std::string n = std::to_string(journal.size());
            float ns = std::max(8.5f, ImGui::GetFontSize() * 0.62f);
            float nw = font->CalcTextSizeA(ns, FLT_MAX, 0.0f, n.c_str()).x;
            dl->AddText(font, ns, ImVec2(c.x - nw * 0.5f, c.y - ns * 0.5f),
                        dash::withAlpha(IM_COL32(12, 10, 22, 255), alpha), n.c_str());
        }
    }

    ImGui::PushStyleColor(ImGuiCol_PopupBg, dash::col4(dash::sidebarCol()));
    ImGui::PushStyleColor(ImGuiCol_Border, dash::col4(dash::borderCol()));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f * scale, 14.0f * scale));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 13.0f * scale);
    ImGui::SetNextWindowSize(ImVec2(330.0f * scale, 0.0f), ImGuiCond_Always);
    if (ImGui::BeginPopup("##axis_history_popover")) {
        ImGui::TextColored(dash::col4(dash::textCol()), "Recent changes");
        ImGui::SameLine();
        ImGui::TextDisabled("%d", static_cast<int>(cfg.journal().size()));
        ImGui::Separator();
        auto const& journal = cfg.journal();
        if (journal.empty()) {
            ImGui::TextDisabled("Nothing changed in this session yet.");
        } else {
            int shown = 0;
            for (int i = static_cast<int>(journal.size()) - 1; i >= 0 && shown < 8; --i, ++shown) {
                auto const& rec = journal[static_cast<size_t>(i)];
                std::string label = rec.key;
                auto dot = label.rfind('.');
                if (dot != std::string::npos) label = label.substr(dot + 1);
                for (char& ch : label) {
                    if (ch == '_') ch = ' ';
                }
                if (label.size() > 26) label = label.substr(0, 24) + "...";
                ImGui::PushID(i);
                ImGui::TextUnformatted(label.c_str());
                ImGui::SameLine();
                ImGui::TextDisabled("%s", rec.after ? "on" : "off");
                ImGui::SameLine();
                if (ImGui::SmallButton("undo")) {
                    cfg.revertChange(static_cast<size_t>(i));
                    ImGui::PopID();
                    break;
                }
                ImGui::PopID();
            }
            ImGui::Separator();
            if (ImGui::Button("Undo last (Ctrl Z)", ImVec2(-1.0f, 0.0f))) {
                cfg.undoLastChange();
            }
            if (ImGui::Button("Open command palette", ImVec2(-1.0f, 0.0f))) {
                ImGui::CloseCurrentPopup();
                commands::open();
            }
        }
        ImGui::EndPopup();
    }

    // Theme
    ImGui::SetCursorScreenPos(ImVec2(rightX + (btnSz + btnGap), btnY));
    bool themeOpen = ImGui::IsPopupOpen("##axis_quick_theme");
    if (dash::iconButton("##top_theme", dash::IconSun, scale, alpha, themeOpen)) {
        ImGui::OpenPopup("##axis_quick_theme");
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Quick theme");

    if (ImGui::BeginPopup("##axis_quick_theme")) {
        drawThemeQuickPopup(scale);
        ImGui::EndPopup();
    }

    // Profiles
    ImGui::SetCursorScreenPos(ImVec2(rightX + (btnSz + btnGap) * 2.0f, btnY));
    bool profilesOpen = ImGui::IsPopupOpen("##axis_profiles_popover");
    if (dash::iconButton("##top_profiles", dash::IconUser, scale, alpha, profilesOpen)) {
        ImGui::OpenPopup("##axis_profiles_popover");
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Profiles");

    ImGui::SetNextWindowSize(ImVec2(300.0f * scale, 0.0f), ImGuiCond_Always);
    if (ImGui::BeginPopup("##axis_profiles_popover")) {
        ImGui::TextColored(dash::col4(dash::textCol()), "Profiles");
        ImGui::SameLine();
        ImGui::TextDisabled("1");
        ImGui::Separator();
        ImGui::TextColored(dash::col4(dash::accentCol()), "Default");
        ImGui::TextDisabled("Active configuration");
        ImGui::Spacing();
        if (ImGui::Button("Open Axis settings", ImVec2(-1.0f, 0.0f))) {
            m_showSettings = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    // Close
    ImGui::SetCursorScreenPos(ImVec2(rightX + (btnSz + btnGap) * 3.0f, btnY));
    if (dash::iconButton("##top_close", dash::IconClose, scale, alpha)) {
        toggle();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Close (Tab)");
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);

    // Advance the ImGui cursor deterministically below the top bar
    ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + barH));
    ImGui::Dummy(ImVec2(width, 0.0f));
}

void Menu::drawBottomBar(float width, float scale, float alpha) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float barH = 34.0f * scale;
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImFont* font = ImGui::GetFont();
    auto& cfg = Config::get();

    dl->AddLine(ImVec2(p.x, p.y), ImVec2(p.x + width, p.y),
                dash::withAlpha(dash::borderCol(), alpha), 1.0f);

    float smallSz = std::max(10.0f, ImGui::GetFontSize() * 0.78f);
    float midY = p.y + (barH - smallSz) * 0.5f;
    float curX = p.x + 20.0f * scale;

    auto names = cfg.getActiveCheatNames();
    ImU32 statusCol = dash::kColSuccess;
    std::string statusText = "Legit";
    if (!names.empty()) {
        statusCol = dash::kColDanger;
        statusText = (names.size() == 1) ? "1 cheat" : fmt::format("{} cheats", names.size());
    } else if (cfg.isSafeModeActive()) {
        statusCol = dash::kColWarning;
        statusText = "Safe";
    }

    dl->AddCircleFilled(ImVec2(curX + 3.0f * scale, p.y + barH * 0.5f), 3.0f * scale,
                        dash::withAlpha(statusCol, alpha), 10);
    curX += 11.0f * scale;
    dl->AddText(font, smallSz, ImVec2(curX, midY), dash::withAlpha(statusCol, alpha), statusText.c_str());
    curX += font->CalcTextSizeA(smallSz, FLT_MAX, 0.0f, statusText.c_str()).x + 16.0f * scale;

    auto drawStat = [&](const char* lbl) {
        dl->AddText(font, smallSz, ImVec2(curX, midY), dash::withAlpha(dash::textDimCol(), alpha), lbl);
        curX += font->CalcTextSizeA(smallSz, FLT_MAX, 0.0f, lbl).x + 16.0f * scale;
    };

    float fps = hacks::getMeasuredFPS();
    if (fps < 1.0f) fps = ImGui::GetIO().Framerate;
    drawStat(fmt::format("FPS {:.0f}", fps).c_str());
    drawStat(fmt::format("TPS {}", cfg.getInt("display.tps", 240)).c_str());
    drawStat(fmt::format("Speed {:.2f}x", cfg.getFloat("speedhack.speed", 1.0f)).c_str());

    int replayState = cfg.getInt("replay.state", 0);
    if (replayState != 0) {
        bool rec = (replayState == 1);
        const char* tag = rec ? "REC" : "PLAY";
        ImU32 tagCol = rec ? dash::kColDanger : dash::accentAltCol();
        float tagSz = std::max(9.5f, ImGui::GetFontSize() * 0.72f);
        float tagW = font->CalcTextSizeA(tagSz, FLT_MAX, 0.0f, tag).x + 14.0f * scale;
        float tagH = tagSz + 6.0f * scale;
        ImVec2 tMin(curX, p.y + (barH - tagH) * 0.5f);
        dl->AddRectFilled(tMin, ImVec2(tMin.x + tagW, tMin.y + tagH),
                          dash::withAlpha(tagCol, 0.14f * alpha), 5.0f * scale);
        dl->AddText(font, tagSz, ImVec2(tMin.x + 7.0f * scale, tMin.y + (tagH - tagSz) * 0.5f),
                    dash::withAlpha(tagCol, alpha), tag);
    }

    // Right: shortcut hints + build tag
    float rightCursor = 0.0f;
    auto drawKbdHint = [&](const char* kbd, const char* label) {
        float kSz = std::max(9.0f, smallSz * 0.86f);
        float kw = font->CalcTextSizeA(kSz, FLT_MAX, 0.0f, kbd).x + 10.0f * scale;
        float kh = kSz + 6.0f * scale;
        float lw = font->CalcTextSizeA(smallSz, FLT_MAX, 0.0f, label).x;
        float total = kw + 5.0f * scale + lw + 16.0f * scale;
        float x = rightCursor - total;
        ImVec2 kMin(x, p.y + (barH - kh) * 0.5f);
        dl->AddRectFilled(kMin, ImVec2(kMin.x + kw, kMin.y + kh),
                          dash::withAlpha(dash::surfaceHighCol(), 0.8f * alpha), 4.0f * scale);
        dl->AddText(font, kSz, ImVec2(kMin.x + 5.0f * scale, kMin.y + (kh - kSz) * 0.5f),
                    dash::withAlpha(dash::textDimCol(), alpha), kbd);
        dl->AddText(font, smallSz, ImVec2(x + kw + 5.0f * scale, midY),
                    dash::withAlpha(dash::textDimCol(), 0.8f * alpha), label);
        rightCursor = x;
    };

    std::string verNum = geode::Mod::get()->getVersion().toVString();
    std::string right = fmt::format("Axis {}", verNum);
    float rightW = font->CalcTextSizeA(smallSz, FLT_MAX, 0.0f, right.c_str()).x;
    rightCursor = p.x + width - 20.0f * scale - rightW;
    dl->AddText(font, smallSz, ImVec2(rightCursor, midY),
                dash::withAlpha(dash::textDimCol(), 0.75f * alpha), right.c_str());
    rightCursor -= 18.0f * scale;

    if (width > 720.0f * scale) {
        drawKbdHint("Ctrl Z", "undo");
        drawKbdHint("Ctrl K", "commands");
    }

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
