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
#include <string>
#include <vector>

using namespace geode::prelude;

namespace axis::ui {

using core::Config;

namespace {

struct StatusSummary {
    std::string text;
    ImU32 color = dash::kColSuccess;
    int count = 0;
};

StatusSummary computeStatusSummary() {
    auto& cfg = Config::get();
    auto names = cfg.getActiveCheatNames();
    StatusSummary s;
    s.count = static_cast<int>(names.size());
    bool noclipOn = cfg.getBool("level.noclip", false);
    bool safe = cfg.isSafeModeActive();

    if (s.count > 0) {
        // Safe Mode on top of a cheat is a warning, not a clean red: progress is
        // protected, but the session is still modified.
        s.color = safe ? dash::kColWarning : dash::kColDanger;
        if (safe) {
            s.text = (s.count == 1)
                ? "Safe Mode + 1 cheat"
                : fmt::format("Safe Mode + {} cheats", s.count);
        } else if (noclipOn && s.count == 1) {
            s.text = "Noclip active";
        } else if (s.count == 1) {
            s.text = "1 cheat active";
        } else {
            s.text = fmt::format("{} cheats active", s.count);
        }
    } else if (safe) {
        s.color = dash::kColSuccess;
        s.text = "Safe Mode";
    } else {
        s.color = dash::kColSuccess;
        s.text = "Legit";
    }
    return s;
}

} // namespace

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
        m_sheet = 0;
        m_sheetNext = 0;
        m_sheetAnim = 0.0f;
        ImGuiCocos::get().setInputMode(ImGuiCocos::InputMode::Default);
        return;
    }

    // Android-style slide-over sheet and tab content transitions.
    if (m_sheetNext != 0 && m_sheet != m_sheetNext) {
        m_sheet = m_sheetNext;
        m_sheetAnim = 0.0f;
    }
    float sheetTarget = (m_sheetNext != 0) ? 1.0f : 0.0f;
    m_sheetAnim += (sheetTarget - m_sheetAnim) * std::clamp(dt * 13.0f, 0.0f, 1.0f);
    if (std::abs(sheetTarget - m_sheetAnim) < 0.005f) m_sheetAnim = sheetTarget;
    if (m_sheetNext == 0 && m_sheetAnim <= 0.005f) {
        m_sheetAnim = 0.0f;
    }
    m_contentAnim += (1.0f - m_contentAnim) * std::clamp(dt * 12.0f, 0.0f, 1.0f);
    if (1.0f - m_contentAnim < 0.005f) m_contentAnim = 1.0f;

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
        bool sheetOpen = (m_sheet != 0 || m_sheetNext != 0);
        if (sheetOpen && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            closeSheet();
        } else if (ImGui::IsKeyPressed(ImGuiKey_Tab, false) || altPressed ||
            (ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !anyPopup)) {
            toggle();
        }
    } else if (m_isOpen && io.WantTextInput) {
        if (ImGui::IsKeyPressed(ImGuiKey_Tab, false)) {
            toggle();
        } else if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            if (m_sheet != 0 || m_sheetNext != 0) {
                closeSheet();
            }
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
    drawDetectMacrosPopup(effectiveScale);

    if (activeFont) {
        ImGui::PopFont();
    }
    io.FontGlobalScale = prevFontScale;
}

void Menu::drawShell(ImVec2 displaySize, float scale, float alpha) {
    // Fill the game window like the Android dashboard instead of drawing a
    // small floating box. The shell is a percentage of the viewport with a
    // readable minimum and a hard maximum that always leaves a safe margin.
    float margin = std::max(12.0f, 14.0f * scale);
    // The maximum always follows the real viewport. A fixed floor here would
    // let the shell grow past a small window and leave the safe margin behind.
    float maxW = std::max(1.0f, displaySize.x - margin);
    float maxH = std::max(1.0f, displaySize.y - margin);
    float preferredW = std::max(960.0f, displaySize.x * 0.94f);
    float preferredH = std::max(620.0f, displaySize.y * 0.94f);
    float shellW = std::min(preferredW, maxW);
    float shellH = std::min(preferredH, maxH);
    // Slim Android-style icon rail (about 9% of the shell), widened only when
    // the interface scale makes the labels larger.
    float sideMax = std::max(76.0f, shellW * 0.16f);
    float sideW = std::clamp(92.0f * scale, 76.0f, sideMax);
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
    float panelOpacity = std::clamp(Config::get().getFloat("interface.panel_opacity", 0.98f), 0.70f, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 16.0f * scale);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, dash::col4(dash::withAlpha(dash::bgCol(), alpha * panelOpacity)));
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
        drawAndroidSidebar(sideW, shellH, scale, alpha);
        ImGui::EndChild();

        ImGui::SameLine(0.0f, 0.0f);

        // Right main pane (topbar + content + optional bottombar)
        ImGui::BeginChild("##axis_main", ImVec2(mainW, shellH), false,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        bool showBottom = Config::get().getBool("interface.show_bottom_bar", true);
        float botH = showBottom ? (34.0f * scale) : 0.0f;
        float gap = showBottom ? ImGui::GetStyle().ItemSpacing.y : 0.0f;

        drawAndroidTopBar(ImGui::GetContentRegionAvail().x, scale, alpha);
        // The body takes whatever height the topbar leaves over, minus the
        // optional telemetry strip. It is never a fixed height, so the child
        // scrolls as soon as its card list is taller than this area.
        float bodyH = std::max(60.0f, ImGui::GetContentRegionAvail().y - botH - gap);
        drawSectionBody(ImGui::GetContentRegionAvail().x, bodyH, scale, alpha);
        if (showBottom) {
            drawAndroidBottomBar(ImGui::GetContentRegionAvail().x, scale, alpha);
        }
        ImGui::EndChild();

        if (m_sheetNext != 0 && !ImGui::IsPopupOpen("##axis_sheet_modal")) {
            ImGui::OpenPopup("##axis_sheet_modal");
        }
        drawSheet(winPos, ImVec2(shellW, shellH), scale, alpha);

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
    ImFont* font = ImGui::GetFont();

    // Elevated sidebar fill + right border (HTML --bg-elevated / --border)
    dl->AddRectFilled(p, ImVec2(p.x + width, p.y + height),
                      dash::withAlpha(dash::sidebarCol(), alpha),
                      16.0f * scale, ImDrawFlags_RoundCornersLeft);
    dl->AddLine(ImVec2(p.x + width - 1.0f, p.y), ImVec2(p.x + width - 1.0f, p.y + height),
                dash::withAlpha(dash::borderCol(), alpha), 1.0f);

    float padX = 11.0f * scale;
    float iconSz = 34.0f * scale;

    // ---- Logo area -----------------------------------------------------
    ImVec2 logoPos(p.x + padX + 8.0f * scale, p.y + 17.0f * scale);
    ImVec2 icMax(logoPos.x + iconSz, logoPos.y + iconSz);
    dl->AddRectFilled(logoPos, icMax, dash::withAlpha(IM_COL32(13, 13, 17, 255), alpha), 10.0f * scale);
    dl->AddRect(logoPos, icMax, dash::withAlpha(dash::accentCol(), 0.34f * alpha), 10.0f * scale);
    dash::drawIcon(dl, dash::IconLogo, ImVec2(logoPos.x + iconSz * 0.5f, logoPos.y + iconSz * 0.5f),
                   iconSz * 0.58f, dash::withAlpha(dash::accentCol(), alpha));

    float textX = icMax.x + 10.0f * scale;
    float titleSize = std::clamp(17.5f * scale, 11.0f, 26.0f);
    float titleY = logoPos.y + 1.0f * scale;
    dl->AddText(font, titleSize, ImVec2(textX, titleY),
                dash::withAlpha(dash::textCol(), alpha), "Axis");
    float axisW = font->CalcTextSizeA(titleSize, FLT_MAX, 0.0f, "Axis").x;
    dl->AddText(font, titleSize, ImVec2(textX + axisW, titleY),
                dash::withAlpha(dash::accentCol(), alpha), ".");
    float subSize = std::clamp(9.5f * scale, 7.0f, 13.0f);
    dl->AddText(font, subSize, ImVec2(textX, titleY + titleSize + 2.0f * scale),
                dash::withAlpha(dash::textDimCol(), 0.9f * alpha), "WINDOWS \xE2\x80\xA2 GEODE");

    float divY = icMax.y + 13.0f * scale;
    dl->AddLine(ImVec2(p.x + padX, divY), ImVec2(p.x + width - padX, divY),
                dash::withAlpha(dash::borderCol(), alpha), 1.0f);

    // ---- Navigation ----------------------------------------------------
    struct NavDef {
        Section sec;
        const char* label;
        int icon;
    };
    static const NavDef kNavItems[] = {
        {Section::Home,      "Home",      dash::IconHome},
        {Section::Gameplay,  "Gameplay",  dash::IconPlay},
        {Section::Speedhack, "Speedhack", dash::IconSpeed},
        {Section::Bot,       "Bot",       dash::IconBot},
        {Section::Cosmetic,  "Cosmetic",  dash::IconCosmetic},
        {Section::Creator,   "Creator",   dash::IconCreator},
        {Section::Bypass,    "Bypass",    dash::IconBypass},
        {Section::Interface, "Interface", dash::IconInterface},
        {Section::Keybinds,  "Keybinds",  dash::IconKeybind},
    };
    constexpr int kNavCount = static_cast<int>(sizeof(kNavItems) / sizeof(kNavItems[0]));

    float navStartY = divY + 10.0f * scale;
    float itemW = width - padX * 2.0f;
    float itemH = 36.0f * scale;
    float itemGap = 2.0f * scale;
    float step = itemH + itemGap;

    int activeIndex = 0;
    for (int i = 0; i < kNavCount; ++i) {
        if (kNavItems[i].sec == m_section) {
            activeIndex = i;
            break;
        }
    }

    // Gliding vertical accent indicator
    static float s_indicatorIndex = -1.0f;
    if (s_indicatorIndex < 0.0f) s_indicatorIndex = static_cast<float>(activeIndex);
    float animDt = std::min(ImGui::GetIO().DeltaTime, 0.05f);
    s_indicatorIndex += (static_cast<float>(activeIndex) - s_indicatorIndex) *
                        std::clamp(animDt * 14.0f, 0.0f, 1.0f);
    if (std::abs(s_indicatorIndex - static_cast<float>(activeIndex)) < 0.01f) {
        s_indicatorIndex = static_cast<float>(activeIndex);
    }

    ImVec2 indMin(p.x + padX, navStartY + s_indicatorIndex * step);
    ImVec2 indMax(indMin.x + itemW, indMin.y + itemH);
    dl->AddRectFilled(indMin, indMax, dash::withAlpha(dash::accentCol(), 0.11f * alpha), 8.0f * scale);
    dl->AddRect(indMin, indMax, dash::withAlpha(dash::accentCol(), 0.24f * alpha), 8.0f * scale);
    dl->AddRectFilled(
        ImVec2(indMin.x - 1.0f * scale, indMin.y + 7.0f * scale),
        ImVec2(indMin.x + 2.0f * scale, indMax.y - 7.0f * scale),
        dash::withAlpha(dash::accentCol(), alpha), 2.0f * scale);

    auto& cfg = Config::get();
    int replayState = cfg.getInt("replay.state", 0);

    for (int i = 0; i < kNavCount; ++i) {
        auto const& nav = kNavItems[i];
        ImVec2 itemPos(p.x + padX, navStartY + static_cast<float>(i) * step);
        ImGui::SetCursorScreenPos(itemPos);
        ImGui::PushID(i);
        bool clicked = ImGui::InvisibleButton("##nav", ImVec2(itemW, itemH));
        bool hovered = ImGui::IsItemHovered();
        ImGui::PopID();

        bool active = (m_section == nav.sec) && cfg.getString("home.search", "").empty();
        if (hovered && !active) {
            dl->AddRectFilled(itemPos, ImVec2(itemPos.x + itemW, itemPos.y + itemH),
                              dash::withAlpha(IM_COL32(255, 255, 255, 255), 0.04f * alpha), 8.0f * scale);
        }

        ImU32 fg = active ? dash::withAlpha(dash::accentCol(), alpha)
                          : dash::withAlpha(hovered ? dash::textCol() : dash::textDimCol(), alpha);
        dash::drawIcon(dl, nav.icon, ImVec2(itemPos.x + 17.0f * scale, itemPos.y + itemH * 0.5f),
                       15.0f * scale, active ? fg : dash::withAlpha(fg, 0.82f));
        dl->AddText(font, ImGui::GetFontSize(),
                    ImVec2(itemPos.x + 34.0f * scale, itemPos.y + (itemH - ImGui::GetTextLineHeight()) * 0.5f),
                    fg, nav.label);

        // Live recording / playback badge on the Bot entry
        if (nav.sec == Section::Bot && replayState != 0) {
            bool rec = (replayState == 1);
            const char* badge = rec ? "REC" : "PLAY";
            ImU32 badgeCol = rec ? dash::kColDanger : dash::accentCol();
            float bSz = std::clamp(9.5f * scale, 7.0f, 12.0f);
            float bW = font->CalcTextSizeA(bSz, FLT_MAX, 0.0f, badge).x + 12.0f * scale;
            float bH = bSz + 5.0f * scale;
            ImVec2 bMin(itemPos.x + itemW - bW - 6.0f * scale,
                        itemPos.y + (itemH - bH) * 0.5f);
            dl->AddRectFilled(bMin, ImVec2(bMin.x + bW, bMin.y + bH),
                              dash::withAlpha(badgeCol, 0.16f * alpha), bH * 0.5f);
            dl->AddRect(bMin, ImVec2(bMin.x + bW, bMin.y + bH),
                        dash::withAlpha(badgeCol, 0.4f * alpha), bH * 0.5f);
            dl->AddText(font, bSz, ImVec2(bMin.x + 6.0f * scale, bMin.y + (bH - bSz) * 0.5f),
                        dash::withAlpha(badgeCol, alpha), badge);
        }

        if (clicked) {
            m_section = nav.sec;
            if (!cfg.getString("home.search", "").empty()) {
                cfg.setString("home.search", "");
            }
        }
    }

    // ---- Footer status pill -------------------------------------------
    StatusSummary status = computeStatusSummary();
    float footPad = padX;
    float pillH = 34.0f * scale;
    float pillTop = p.y + height - 12.0f * scale - pillH;
    float sepY = pillTop - 10.0f * scale;
    dl->AddLine(ImVec2(p.x + padX, sepY), ImVec2(p.x + width - padX, sepY),
                dash::withAlpha(dash::borderCol(), alpha), 1.0f);

    ImVec2 pillMin(p.x + footPad, pillTop);
    ImVec2 pillMax(p.x + width - footPad, pillTop + pillH);
    dl->AddRectFilled(pillMin, pillMax, dash::withAlpha(status.color, 0.10f * alpha), 8.0f * scale);
    dl->AddRect(pillMin, pillMax, dash::withAlpha(status.color, 0.30f * alpha), 8.0f * scale);

    float pulse = (status.count > 0)
        ? (0.45f + 0.55f * (0.5f + 0.5f * std::sin(static_cast<float>(ImGui::GetTime()) * 4.5f)))
        : 1.0f;
    ImVec2 dotPos(pillMin.x + 15.0f * scale, pillMin.y + pillH * 0.5f);
    dl->AddCircleFilled(dotPos, 3.6f * scale, dash::withAlpha(status.color, alpha * pulse), 12);
    dl->AddText(font, std::max(10.5f, ImGui::GetFontSize() * 0.86f),
                ImVec2(dotPos.x + 9.0f * scale, pillMin.y + (pillH - ImGui::GetFontSize() * 0.86f) * 0.5f),
                dash::withAlpha(status.color, alpha), status.text.c_str());

    ImVec2 chevCenter(pillMax.x - 13.0f * scale, pillMin.y + pillH * 0.5f);
    dash::drawIcon(dl, dash::IconChevron, chevCenter, 12.0f * scale,
                   dash::withAlpha(status.color, 0.85f * alpha));

    ImGui::SetCursorScreenPos(pillMin);
    ImGui::PushID("##axis_status_pill");
    bool pillClicked = ImGui::InvisibleButton("##pill", ImVec2(pillMax.x - pillMin.x, pillH));
    bool pillHovered = ImGui::IsItemHovered();
    ImGui::PopID();
    if (pillHovered) {
        dl->AddRect(pillMin, pillMax, dash::withAlpha(status.color, 0.55f * alpha), 8.0f * scale);
    }
    if (pillClicked) {
        ImGui::OpenPopup("##axis_status_popover");
    }

    ImGui::SetNextWindowSize(ImVec2(288.0f * scale, 0.0f), ImGuiCond_Always);
    ImGui::PushStyleColor(ImGuiCol_PopupBg, dash::col4(dash::sidebarCol()));
    ImGui::PushStyleColor(ImGuiCol_Border, dash::col4(IM_COL32(53, 53, 67, 255)));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f * scale, 14.0f * scale));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 13.0f * scale);
    if (ImGui::BeginPopup("##axis_status_popover")) {
        ImGui::TextColored(dash::col4(dash::textCol()), "Active Modifiers");
        ImGui::SameLine();
        ImGui::TextDisabled("%d", status.count);
        ImGui::Separator();
        if (status.count == 0) {
            ImGui::TextDisabled("No active modifiers.");
        } else {
            auto names = cfg.getActiveCheatNames();
            int shown = 0;
            for (auto const& name : names) {
                if (shown++ >= 10) {
                    ImGui::TextDisabled("+ %d more", static_cast<int>(names.size()) - 10);
                    break;
                }
                ImGui::BulletText("%s", name.c_str());
            }
        }
        ImGui::Separator();
        if (status.count > 0 && ImGui::Button("Disable All Cheats", ImVec2(-1.0f, 0.0f))) {
            cfg.disableAllFlaggedCheats();
            ImGui::CloseCurrentPopup();
        }
        if (ImGui::Button("Close", ImVec2(-1.0f, 0.0f))) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
}

} // namespace axis::ui
