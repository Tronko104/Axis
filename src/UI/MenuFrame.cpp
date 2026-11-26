#include "Menu.hpp"
#include "DashboardUI.hpp"
#include "Theme.hpp"
#include "../Core/Config.hpp"
#include "../Core/KeybindManager.hpp"

#include <fmt/format.h>
#include <Geode/Geode.hpp>
#include <imgui-cocos.hpp>
#include <imgui_internal.h>
#include <algorithm>
#include <cmath>

using namespace geode::prelude;

namespace axis::ui {

using core::Config;

bool Menu::isDarkText() {
    return Config::get().getBool("home.theme.dark_text", false);
}

void Menu::draw() {
    if (!m_initialized) return;

    auto& cfg = Config::get();
    cfg.flushSave(false);

    if (m_clearSearchInput) {
        m_clearSearchInput = false;
        cfg.setString("home.search", "");
        ImGui::ClearActiveID();
    }

    ImGuiIO& io = ImGui::GetIO();
    float dt = std::min(io.DeltaTime, 0.05f);

    float userScale = std::clamp(cfg.getFloat("home.scale", 1.0f), 0.5f, 2.5f);
    float rawResScale = 1.0f;
    if (cfg.getBool("home.auto_scale", false) && io.DisplaySize.y > 100.0f) {
        rawResScale = std::clamp(io.DisplaySize.y / 900.0f, 0.65f, 1.85f);
    }
    float effectiveScale = std::clamp(rawResScale * userScale, 0.45f, 2.5f);

    int animMs = std::clamp(cfg.getInt("home.anim_speed", 250), 0, 2000);
    float speedMul = (animMs <= 10) ? 120.0f : (1000.0f / static_cast<float>(animMs)) * 4.5f;

    float target = m_isOpen ? 1.0f : 0.0f;
    m_animProgress += (target - m_animProgress) * std::clamp(dt * speedMul, 0.0f, 1.0f);
    if (std::abs(target - m_animProgress) < 0.004f) {
        m_animProgress = target;
    }

    if (!m_isOpen && m_animProgress <= 0.001f) {
        ImGuiCocos::get().setInputMode(ImGuiCocos::InputMode::Default);
        return;
    }

    ImGuiCocos::get().setInputMode(
        m_isOpen ? ImGuiCocos::InputMode::Blocking : ImGuiCocos::InputMode::Default);

    // Handle keyboard closing cleanly (Tab / Escape / alt shortcut) with debounce protection
    if (m_justToggled) {
        m_justToggled = false;
    } else if (m_isOpen && !io.WantTextInput) {
        bool altPressed = false;
        int altCode = cfg.getInt("home.shortcut.alt", 0);
        if (altCode != 0) {
            ImGuiKey ik = core::KeybindManager::cocosKeyToImGui(static_cast<cocos2d::enumKeyCodes>(altCode));
            if (ik != ImGuiKey_None && ImGui::IsKeyPressed(ik, false)) {
                altPressed = true;
            }
        }
        bool anyPopup = ImGui::IsPopupOpen(static_cast<const char*>(nullptr), ImGuiPopupFlags_AnyPopup);
        if (ImGui::IsKeyPressed(ImGuiKey_Tab, false) || altPressed ||
            (ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !anyPopup)) {
            toggle();
        }
    } else if (m_isOpen && io.WantTextInput) {
        if (ImGui::IsKeyPressed(ImGuiKey_Tab, false)) {
            toggle();
        } else if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            ImGui::ClearActiveID();
        }
    }

    Theme::applyStyle(effectiveScale);
    dash::applyDashboardStyle(effectiveScale);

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
    float prevFontScale = io.FontGlobalScale;
    if (activeFont) {
        io.FontGlobalScale = std::clamp(targetFontPx / activeFontBaseSz, 0.70f, 1.35f);
        ImGui::PushFont(activeFont);
    } else {
        io.FontGlobalScale = std::clamp(effectiveScale, 0.6f, 1.6f);
    }

    // Draw subtle bottom-right Axis watermark while dashboard is visible
    if (m_watermarkFont && m_animProgress > 0.001f) {
        ImDrawList* bgDl = ImGui::GetBackgroundDrawList();
        std::string wmText = "AXIS";
        float wmFontSize = 44.0f * effectiveScale;
        ImVec2 wmSz = m_watermarkFont->CalcTextSizeA(wmFontSize, FLT_MAX, 0.0f, wmText.c_str());
        ImVec2 wmPos(
            io.DisplaySize.x - wmSz.x - 16.0f * effectiveScale,
            io.DisplaySize.y - wmSz.y - 12.0f * effectiveScale
        );
        float wmAlpha = std::clamp(m_animProgress * 0.34f, 0.0f, 1.0f);
        bgDl->AddText(m_watermarkFont, wmFontSize,
                      ImVec2(wmPos.x + 1.5f * effectiveScale, wmPos.y + 1.5f * effectiveScale),
                      dash::withAlpha(IM_COL32(0, 0, 0, 180), wmAlpha), wmText.c_str());
        bgDl->AddText(m_watermarkFont, wmFontSize, wmPos,
                      dash::withAlpha(dash::accentCol(), wmAlpha), wmText.c_str());
    }

    drawShell(io.DisplaySize, effectiveScale, std::clamp(m_animProgress, 0.0f, 1.0f));

    if (activeFont) {
        ImGui::PopFont();
    }
    io.FontGlobalScale = prevFontScale;
}

void Menu::drawShell(ImVec2 displaySize, float scale, float alpha) {
    float maxW = std::max(540.0f, displaySize.x - 36.0f);
    float maxH = std::max(380.0f, displaySize.y - 36.0f);
    float shellW = std::min(1100.0f * scale, maxW);
    float shellH = std::min(680.0f * scale, maxH);
    float sideW = std::clamp(220.0f * scale, 180.0f, shellW * 0.32f);
    float mainW = shellW - sideW;

    float slideY = (1.0f - alpha) * 12.0f * scale;
    ImVec2 winPos((displaySize.x - shellW) * 0.5f, (displaySize.y - shellH) * 0.5f + slideY);

    // Crisp elevated backdrop + outer glow/shadow
    ImDrawList* bgDl = ImGui::GetBackgroundDrawList();
    bgDl->AddRectFilled(
        ImVec2(winPos.x - 6.0f * scale, winPos.y - 4.0f * scale),
        ImVec2(winPos.x + shellW + 6.0f * scale, winPos.y + shellH + 10.0f * scale),
        dash::withAlpha(IM_COL32(0, 0, 0, 130), alpha), 20.0f * scale);

    ImGui::SetNextWindowPos(winPos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(shellW, shellH), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 16.0f * scale);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, dash::col4(dash::withAlpha(dash::bgCol(), alpha)));
    ImGui::PushStyleColor(ImGuiCol_Border, dash::col4(dash::withAlpha(dash::borderCol(), alpha)));

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                             ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                             ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
                             ImGuiWindowFlags_NoSavedSettings;

    if (ImGui::Begin("##axis_dashboard", nullptr, flags)) {
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));

        // Left sidebar
        ImGui::BeginChild("##axis_sidebar", ImVec2(sideW, shellH), false,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        drawSidebar(sideW, shellH, scale, alpha);
        ImGui::EndChild();

        ImGui::SameLine(0.0f, 0.0f);

        // Right main pane (topbar + content + bottombar)
        ImGui::BeginChild("##axis_main", ImVec2(mainW, shellH), false,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        float topH = 56.0f * scale;
        float botH = 36.0f * scale;
        float bodyH = std::max(80.0f, shellH - topH - botH);

        drawTopBar(mainW, scale, alpha);
        drawSectionBody(mainW, bodyH, scale, alpha);
        drawBottomBar(mainW, scale, alpha);
        ImGui::EndChild();

        ImGui::PopStyleColor();
        ImGui::PopStyleVar();
    }
    ImGui::End();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(3);

    if (m_showSettings) {
        drawSettingsWindow(scale);
    }
}

void Menu::drawSidebar(float width, float height, float scale, float alpha) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();

    // Elevated sidebar fill + right border matching HTML --bg-elevated (#121215) & --border (#2a2a30)
    dl->AddRectFilled(p, ImVec2(p.x + width, p.y + height),
                      dash::withAlpha(dash::sidebarCol(), alpha),
                      16.0f * scale, ImDrawFlags_RoundCornersLeft);
    dl->AddLine(ImVec2(p.x + width - 1.0f, p.y), ImVec2(p.x + width - 1.0f, p.y + height),
                dash::withAlpha(dash::borderCol(), alpha), 1.0f);

    float padX = 12.0f * scale;
    float padY = 16.0f * scale;

    // Logo area (.logo-icon 36x36 #111 rounded 10px border #333 + "Axis.")
    ImVec2 logoPos(p.x + padX + 10.0f * scale, p.y + padY + 6.0f * scale);
    float iconSz = 36.0f * scale;
    ImVec2 icMax(logoPos.x + iconSz, logoPos.y + iconSz);
    dl->AddRectFilled(logoPos, icMax, dash::withAlpha(IM_COL32(17, 17, 17, 255), alpha), 10.0f * scale);
    dl->AddRect(logoPos, icMax, dash::withAlpha(IM_COL32(51, 51, 51, 255), alpha), 10.0f * scale);
    dash::drawIcon(dl, dash::IconLogo, ImVec2(logoPos.x + iconSz * 0.5f, logoPos.y + iconSz * 0.5f),
                   20.0f * scale, dash::withAlpha(dash::accentCol(), alpha));

    ImFont* font = ImGui::GetFont();
    float titleSize = ImGui::GetFontSize() * 1.28f;
    float textX = icMax.x + 10.0f * scale;
    float textY = logoPos.y + (iconSz - titleSize) * 0.5f;
    dl->AddText(font, titleSize, ImVec2(textX, textY), dash::withAlpha(dash::textCol(), alpha), "Axis");
    float axisW = font->CalcTextSizeA(titleSize, FLT_MAX, 0.0f, "Axis").x;
    dl->AddText(font, titleSize, ImVec2(textX + axisW, textY), dash::withAlpha(dash::accentCol(), alpha), ".");

    float divY = icMax.y + 16.0f * scale;
    dl->AddLine(ImVec2(p.x + padX, divY), ImVec2(p.x + width - padX, divY),
                dash::withAlpha(dash::borderCol(), alpha), 1.0f);

    // Navigation items
    struct NavDef {
        Section sec;
        const char* label;
        int icon;
    };
    static const NavDef kNavItems[] = {
        {Section::Home,         "Home",          dash::IconHome},
        {Section::Gameplay,     "Gameplay",      dash::IconPlay},
        {Section::Speedhack,    "Speedhack",     dash::IconSpeed},
        {Section::Cosmetic,     "Cosmetic",      dash::IconCosmetic},
        {Section::Creator,      "Creator",       dash::IconCreator},
        {Section::Bypass,       "Bypass",        dash::IconBypass},
        {Section::Interface,    "Interface",     dash::IconInterface},
        {Section::Keybinds,     "Keybinds",      dash::IconKeybind},
        {Section::FrameCounter, "Frame Counter", dash::IconPrecision},
    };

    float navStartY = divY + 12.0f * scale;
    float itemW = width - padX * 2.0f;
    ImGui::SetCursorScreenPos(ImVec2(p.x + padX, navStartY));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 3.0f * scale));
    for (auto const& nav : kNavItems) {
        ImGui::SetCursorScreenPos(ImVec2(p.x + padX, ImGui::GetCursorScreenPos().y));
        bool active = (m_section == nav.sec) && Config::get().getString("home.search", "").empty();
        if (dash::navItem(nav.label, nav.icon, active, itemW, scale, alpha)) {
            m_section = nav.sec;
            if (!Config::get().getString("home.search", "").empty()) {
                Config::get().setString("home.search", "");
            }
        }
    }
    ImGui::PopStyleVar();

    // Footer status pill (.status-pill)
    float footPad = 14.0f * scale;
    float pillH = 34.0f * scale;
    float sepY = p.y + height - footPad - pillH - 12.0f * scale;
    dl->AddLine(ImVec2(p.x + padX, sepY), ImVec2(p.x + width - padX, sepY),
                dash::withAlpha(dash::borderCol(), alpha), 1.0f);

    auto& cfg = Config::get();
    bool noclipOn = cfg.getBool("level.noclip", false);
    int activeCheats = 0;
    static const char* kFlaggedKeys[] = {
        "level.noclip", "speedhack.enabled", "level.no_spikes", "level.no_hitbox",
        "level.jump_hack", "level.force_platformer", "level.instant_complete",
        "level.hitbox_mult.enabled", "level.gravity.enabled", "bypass.noclip_accuracy"
    };
    for (const char* k : kFlaggedKeys) {
        if (cfg.getBool(k, false)) ++activeCheats;
    }

    std::string pillText;
    ImU32 pillCol;
    if (noclipOn) {
        pillText = (activeCheats > 1) ? fmt::format("Noclip + {} active", activeCheats - 1) : "Noclip active";
        pillCol = dash::kColDanger;
    } else if (activeCheats > 0) {
        pillText = (activeCheats == 1) ? "1 cheat active" : fmt::format("{} cheats active", activeCheats);
        pillCol = dash::kColDanger;
    } else {
        pillText = "No active cheats";
        pillCol = dash::kColSuccess;
    }

    ImVec2 pillMin(p.x + padX, sepY + 12.0f * scale);
    ImVec2 pillMax(p.x + width - padX, pillMin.y + pillH);
    dl->AddRectFilled(pillMin, pillMax, dash::withAlpha(pillCol, 0.11f * alpha), pillH * 0.5f);
    dl->AddRect(pillMin, pillMax, dash::withAlpha(pillCol, 0.28f * alpha), pillH * 0.5f);

    float pulse = (activeCheats > 0) ? (0.4f + 0.6f * (0.5f + 0.5f * std::sin(static_cast<float>(ImGui::GetTime()) * 4.5f))) : 1.0f;
    ImVec2 dotPos(pillMin.x + 15.0f * scale, pillMin.y + pillH * 0.5f);
    dl->AddCircleFilled(dotPos, 3.6f * scale, dash::withAlpha(pillCol, alpha * pulse), 12);
    float pillFontSz = std::max(10.5f, ImGui::GetFontSize() * 0.85f);
    dl->AddText(font, pillFontSz,
                ImVec2(dotPos.x + 9.0f * scale, pillMin.y + (pillH - pillFontSz) * 0.5f),
                dash::withAlpha(pillCol, alpha), pillText.c_str());
}

} // namespace axis::ui
