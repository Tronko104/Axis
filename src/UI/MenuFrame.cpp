#include "Menu.hpp"
#include "CommandPalette.hpp"
#include "DashboardUI.hpp"
#include "Theme.hpp"
#include "../Core/Config.hpp"
#include "../Core/KeybindManager.hpp"
#include "../Hacks/Hacks.hpp"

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

    if (s.count > 0) {
        s.color = dash::kColDanger;
        if (noclipOn && s.count == 1) {
            s.text = "Noclip active";
        } else if (s.count == 1) {
            s.text = "1 cheat active";
        } else {
            s.text = fmt::format("{} cheats active", s.count);
        }
    } else if (cfg.isSafeModeActive()) {
        s.color = dash::kColWarning;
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
        ImGuiCocos::get().setInputMode(ImGuiCocos::InputMode::Default);
        return;
    }

    ImGuiCocos::get().setInputMode(
        m_isOpen ? ImGuiCocos::InputMode::Blocking : ImGuiCocos::InputMode::Default);

    // Handle keyboard closing cleanly (Tab / Escape / alt shortcut) with debounce protection
    if (commands::isOpen()) {
        // The command palette owns the keyboard while it is open: it handles
        // navigation itself and closes on Escape, so the shell must stay put.
    } else if (m_justToggled) {
        m_justToggled = false;
    } else if (m_isOpen && !io.WantTextInput) {
        bool ctrl = io.KeyCtrl || io.KeySuper;
        if (ctrl && ImGui::IsKeyPressed(ImGuiKey_K, false)) {
            commands::open();
            ImGui::ClearActiveID();
        } else if (ctrl && ImGui::IsKeyPressed(ImGuiKey_Z, false)) {
            if (cfg.undoLastChange()) {
                hacks::showQuickToast("Reverted last change", hacks::ToastIcon::Info, 0.55f);
            }
        } else {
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
    drawDetectMacrosPopup(effectiveScale);
    commands::draw(effectiveScale, std::clamp(m_animProgress, 0.0f, 1.0f));

    if (activeFont) {
        ImGui::PopFont();
    }
    io.FontGlobalScale = prevFontScale;
}

void Menu::drawShell(ImVec2 displaySize, float scale, float alpha) {
    float maxW = std::max(540.0f, displaySize.x - 36.0f);
    float maxH = std::max(380.0f, displaySize.y - 36.0f);
    float shellW = std::min(1180.0f * scale, maxW);
    float shellH = std::min(716.0f * scale, maxH);
    float sideMax = std::max(150.0f, shellW * 0.32f);
    float sideW = std::clamp(236.0f * scale, 150.0f, sideMax);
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

        // Right main pane (topbar + content + optional bottombar)
        ImGui::BeginChild("##axis_main", ImVec2(mainW, shellH), false,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        float topH = 54.0f * scale;
        bool showBottom = Config::get().getBool("interface.show_bottom_bar", true);
        float botH = showBottom ? (36.0f * scale) : 0.0f;
        float bodyH = std::max(80.0f, shellH - topH - botH);

        drawTopBar(mainW, scale, alpha);
        drawSectionBody(mainW, bodyH, scale, alpha);
        if (showBottom) {
            drawBottomBar(mainW, scale, alpha);
        }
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
    ImFont* font = ImGui::GetFont();
    auto& cfg = Config::get();

    // Rail surface: one shade above the workspace, with a hairline seam.
    dl->AddRectFilled(p, ImVec2(p.x + width, p.y + height),
                      dash::withAlpha(dash::sidebarCol(), alpha),
                      18.0f * scale, ImDrawFlags_RoundCornersLeft);
    dl->AddLine(ImVec2(p.x + width - 1.0f, p.y + 14.0f * scale),
                ImVec2(p.x + width - 1.0f, p.y + height - 14.0f * scale),
                dash::withAlpha(dash::borderCol(), alpha), 1.0f);

    float padX = 13.0f * scale;
    float iconSz = 36.0f * scale;

    // ---- Brand block ---------------------------------------------------
    ImVec2 logoPos(p.x + padX, p.y + 18.0f * scale);
    ImVec2 logoMax(logoPos.x + iconSz, logoPos.y + iconSz);
    dash::accentHalo(dl, logoPos, logoMax, 11.0f * scale, alpha);
    dash::gradientFill(dl, logoPos, logoMax, 11.0f * scale,
                       dash::accentCol(), dash::accentAltCol(), 0.95f * alpha);
    dash::drawIcon(dl, dash::IconLogo,
                   ImVec2(logoPos.x + iconSz * 0.5f, logoPos.y + iconSz * 0.5f),
                   iconSz * 0.56f, dash::withAlpha(IM_COL32(8, 9, 16, 255), alpha));

    float textX = logoMax.x + 11.0f * scale;
    float titleSize = std::clamp(18.0f * scale, 11.0f, 26.0f);
    float titleY = logoPos.y + 2.0f * scale;
    dl->AddText(font, titleSize, ImVec2(textX, titleY),
                dash::withAlpha(dash::textCol(), alpha), "Axis");
    float axisW = font->CalcTextSizeA(titleSize, FLT_MAX, 0.0f, "Axis").x;
    dl->AddText(font, titleSize, ImVec2(textX + axisW, titleY),
                dash::withAlpha(dash::accentCol(), alpha), ".");
    float subSize = std::clamp(9.5f * scale, 7.0f, 13.0f);
    std::string ver = "v" + geode::Mod::get()->getVersion().toVString();
    dl->AddText(font, subSize, ImVec2(textX, titleY + titleSize + 3.0f * scale),
                dash::withAlpha(dash::textDimCol(), 0.9f * alpha), ver.c_str());

    float divY = logoMax.y + 15.0f * scale;
    dl->AddLine(ImVec2(p.x + padX, divY), ImVec2(p.x + width - padX, divY),
                dash::withAlpha(dash::borderCol(), alpha), 1.0f);

    // ---- Navigation (grouped) -------------------------------------------
    struct NavDef {
        Section sec;
        const char* label;
        int icon;
        const char* group;
    };
    static const NavDef kNav[] = {
        {Section::Home,      "Home",      dash::IconHome,      "WORKSPACE"},
        {Section::Gameplay,  "Gameplay",  dash::IconPlay,      nullptr},
        {Section::Speedhack, "Speedhack", dash::IconSpeed,     nullptr},
        {Section::Bot,       "Bot",       dash::IconBot,       nullptr},
        {Section::Cosmetic,  "Cosmetic",  dash::IconCosmetic,  "LOOK & FEEL"},
        {Section::Creator,   "Creator",   dash::IconCreator,   nullptr},
        {Section::Bypass,    "Bypass",    dash::IconBypass,    nullptr},
        {Section::Interface, "Interface", dash::IconInterface, "SYSTEM"},
        {Section::Keybinds,  "Keybinds",  dash::IconKeybind,   nullptr},
    };
    constexpr int kNavCount = static_cast<int>(sizeof(kNav) / sizeof(kNav[0]));

    float itemW = width - padX * 2.0f;
    float itemH = 33.0f * scale;
    float itemGap = 3.0f * scale;
    float groupGap = 12.0f * scale;
    float groupLabelH = 17.0f * scale;
    float groupSize = std::clamp(9.0f * scale, 7.0f, 11.5f);

    float ys[kNavCount] = {0.0f};
    float cursorY = divY + 12.0f * scale;
    int activeIndex = 0;
    for (int i = 0; i < kNavCount; ++i) {
        if (kNav[i].sec == m_section) activeIndex = i;
        if (kNav[i].group) {
            if (i != 0) cursorY += groupGap;
            dl->AddText(font, groupSize, ImVec2(p.x + padX + 2.0f * scale, cursorY),
                        dash::withAlpha(dash::textDimCol(), 0.62f * alpha), kNav[i].group);
            cursorY += groupLabelH;
        }
        ys[i] = cursorY;
        cursorY += itemH + itemGap;
    }

    // Gliding indicator
    static float s_indicatorIndex = -1.0f;
    if (s_indicatorIndex < 0.0f) s_indicatorIndex = static_cast<float>(activeIndex);
    float animDt = std::min(ImGui::GetIO().DeltaTime, 0.05f);
    s_indicatorIndex += (static_cast<float>(activeIndex) - s_indicatorIndex) *
                        std::clamp(animDt * 16.0f, 0.0f, 1.0f);
    if (std::abs(s_indicatorIndex - static_cast<float>(activeIndex)) < 0.01f) {
        s_indicatorIndex = static_cast<float>(activeIndex);
    }
    int indFloor = std::clamp(static_cast<int>(s_indicatorIndex), 0, kNavCount - 1);
    int indCeil = std::clamp(indFloor + 1, 0, kNavCount - 1);
    float indT = std::clamp(s_indicatorIndex - static_cast<float>(indFloor), 0.0f, 1.0f);
    float indY = ys[indFloor] + (ys[indCeil] - ys[indFloor]) * indT;

    int replayState = cfg.getInt("replay.state", 0);
    bool searching = !cfg.getString("home.search", "").empty();

    if (!searching) {
        ImVec2 indMin(p.x + padX, indY);
        ImVec2 indMax(indMin.x + itemW, indMin.y + itemH);
        dl->AddRectFilled(indMin, indMax, dash::withAlpha(dash::accentCol(), 0.10f * alpha),
                          9.0f * scale);
        dash::gradientFill(dl, ImVec2(indMin.x, indMin.y + 1.0f * scale),
                           ImVec2(indMin.x + 3.0f * scale, indMax.y - 1.0f * scale),
                           1.5f * scale, dash::accentCol(), dash::accentAltCol(), alpha);
    }

    for (int i = 0; i < kNavCount; ++i) {
        auto const& nav = kNav[i];
        ImVec2 itemPos(p.x + padX, ys[i]);
        ImGui::SetCursorScreenPos(itemPos);
        ImGui::PushID(i);
        bool clicked = ImGui::InvisibleButton("##nav", ImVec2(itemW, itemH));
        bool hovered = ImGui::IsItemHovered();
        ImGui::PopID();

        bool active = (m_section == nav.sec) && !searching;
        if (hovered && !active) {
            dl->AddRectFilled(itemPos, ImVec2(itemPos.x + itemW, itemPos.y + itemH),
                              dash::withAlpha(IM_COL32(255, 255, 255, 255), 0.045f * alpha),
                              9.0f * scale);
        }

        ImU32 fg = active ? dash::withAlpha(dash::accentCol(), alpha)
                          : dash::withAlpha(hovered ? dash::textCol() : dash::textDimCol(), alpha);
        dash::drawIcon(dl, nav.icon, ImVec2(itemPos.x + 16.0f * scale, itemPos.y + itemH * 0.5f),
                       15.0f * scale, active ? fg : dash::withAlpha(fg, 0.85f));

        dl->AddText(font, ImGui::GetFontSize(),
                    ImVec2(itemPos.x + 33.0f * scale,
                           itemPos.y + (itemH - ImGui::GetTextLineHeight()) * 0.5f),
                    fg, nav.label);

        if (nav.sec == Section::Bot && replayState != 0) {
            bool rec = (replayState == 1);
            const char* badge = rec ? "REC" : "PLAY";
            ImU32 badgeCol = rec ? dash::kColDanger : dash::accentAltCol();
            float bSz = std::clamp(9.0f * scale, 7.0f, 11.5f);
            float bW = font->CalcTextSizeA(bSz, FLT_MAX, 0.0f, badge).x + 11.0f * scale;
            float bH = bSz + 4.0f * scale;
            ImVec2 bMin(itemPos.x + itemW - bW - 7.0f * scale,
                        itemPos.y + (itemH - bH) * 0.5f);
            dl->AddRectFilled(bMin, ImVec2(bMin.x + bW, bMin.y + bH),
                              dash::withAlpha(badgeCol, 0.18f * alpha), bH * 0.5f);
            dl->AddText(font, bSz, ImVec2(bMin.x + 5.5f * scale, bMin.y + (bH - bSz) * 0.5f),
                        dash::withAlpha(badgeCol, alpha), badge);
        }

        if (clicked) {
            m_section = nav.sec;
            if (searching) {
                cfg.setString("home.search", "");
            }
        }
    }

    // ---- Footer: command launcher + status -------------------------------
    StatusSummary status = computeStatusSummary();
    float cmdH = 32.0f * scale;
    float pillH = 32.0f * scale;
    float gap = 8.0f * scale;
    float cmdTop = p.y + height - 14.0f * scale - cmdH;
    float pillTop = cmdTop - gap - pillH;

    dl->AddLine(ImVec2(p.x + padX, pillTop - 12.0f * scale),
                ImVec2(p.x + width - padX, pillTop - 12.0f * scale),
                dash::withAlpha(dash::borderCol(), alpha), 1.0f);

    // Command launcher button
    ImVec2 cmdMin(p.x + padX, cmdTop);
    ImVec2 cmdMax(p.x + width - padX, cmdTop + cmdH);
    ImGui::SetCursorScreenPos(cmdMin);
    ImGui::PushID("##axis_cmd_btn");
    bool cmdClicked = ImGui::InvisibleButton("##cmd", ImVec2(cmdMax.x - cmdMin.x, cmdH));
    bool cmdHovered = ImGui::IsItemHovered();
    ImGui::PopID();
    dl->AddRectFilled(cmdMin, cmdMax,
                      dash::withAlpha(cmdHovered ? dash::cardHoverCol() : dash::cardCol(), alpha),
                      8.0f * scale);
    dl->AddRect(cmdMin, cmdMax,
                dash::withAlpha(cmdHovered ? dash::accentDimCol() : dash::borderCol(), alpha),
                8.0f * scale);
    dash::drawIcon(dl, dash::IconCommand,
                   ImVec2(cmdMin.x + 16.0f * scale, cmdMin.y + cmdH * 0.5f),
                   12.0f * scale, dash::withAlpha(cmdHovered ? dash::accentCol() : dash::textDimCol(), alpha));
    float cSz = std::max(10.0f, ImGui::GetFontSize() * 0.86f);
    dl->AddText(font, cSz, ImVec2(cmdMin.x + 28.0f * scale, cmdMin.y + (cmdH - cSz) * 0.5f),
                dash::withAlpha(cmdHovered ? dash::textCol() : dash::textCol(), alpha * 0.88f),
                "Commands");
    {
        float kSz = std::max(9.0f, cSz * 0.82f);
        const char* kbd = "K";
        float tw = font->CalcTextSizeA(kSz, FLT_MAX, 0.0f, kbd).x;
        float kw = tw + 12.0f * scale;
        float kh = kSz + 7.0f * scale;
        ImVec2 kMax(cmdMax.x - 7.0f * scale, cmdMin.y + (cmdH + kh) * 0.5f);
        ImVec2 kMin(kMax.x - kw, kMax.y - kh);
        dl->AddRectFilled(kMin, kMax, dash::withAlpha(dash::surfaceHighCol(), 0.9f * alpha), 4.0f * scale);
        dl->AddText(font, kSz, ImVec2(kMin.x + 6.0f * scale, kMin.y + (kh - kSz) * 0.5f),
                    dash::withAlpha(dash::textDimCol(), alpha), kbd);
    }
    if (cmdHovered) {
        ImGui::SetTooltip("Open the command palette (Ctrl K)");
    }
    if (cmdClicked) {
        commands::open();
    }

    // Status pill
    ImVec2 pillMin(p.x + padX, pillTop);
    ImVec2 pillMax(p.x + width - padX, pillTop + pillH);
    dl->AddRectFilled(pillMin, pillMax, dash::withAlpha(status.color, 0.09f * alpha), 8.0f * scale);
    dl->AddRect(pillMin, pillMax, dash::withAlpha(status.color, 0.26f * alpha), 8.0f * scale);

    float pulse = (status.count > 0)
        ? (0.45f + 0.55f * (0.5f + 0.5f * std::sin(static_cast<float>(ImGui::GetTime()) * 4.5f)))
        : 1.0f;
    ImVec2 dotPos(pillMin.x + 14.0f * scale, pillMin.y + pillH * 0.5f);
    dl->AddCircleFilled(dotPos, 3.4f * scale, dash::withAlpha(status.color, alpha * pulse), 12);
    float stSz = std::max(10.0f, ImGui::GetFontSize() * 0.84f);
    dl->AddText(font, stSz,
                ImVec2(dotPos.x + 9.0f * scale, pillMin.y + (pillH - stSz) * 0.5f),
                dash::withAlpha(status.color, alpha), status.text.c_str());

    ImGui::SetCursorScreenPos(pillMin);
    ImGui::PushID("##axis_status_pill");
    bool pillClicked = ImGui::InvisibleButton("##pill", ImVec2(pillMax.x - pillMin.x, pillH));
    bool pillHovered = ImGui::IsItemHovered();
    ImGui::PopID();
    if (pillHovered) {
        dl->AddRect(pillMin, pillMax, dash::withAlpha(status.color, 0.52f * alpha), 8.0f * scale);
    }
    if (pillClicked) {
        ImGui::OpenPopup("##axis_status_popover");
    }

    ImGui::SetNextWindowSize(ImVec2(288.0f * scale, 0.0f), ImGuiCond_Always);
    ImGui::PushStyleColor(ImGuiCol_PopupBg, dash::col4(dash::sidebarCol()));
    ImGui::PushStyleColor(ImGuiCol_Border, dash::col4(dash::borderCol()));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f * scale, 14.0f * scale));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 13.0f * scale);
    if (ImGui::BeginPopup("##axis_status_popover")) {
        ImGui::TextColored(dash::col4(dash::textCol()), "Active modifiers");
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
        if (status.count > 0 && ImGui::Button("Disable all cheats", ImVec2(-1.0f, 0.0f))) {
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
