#include "Menu.hpp"
#include "MobileUI.hpp"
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
#include <array>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <random>

using namespace geode::prelude;
using axis::core::Config;
using axis::core::KeybindManager;
using axis::core::Localisation;

namespace axis::ui {

namespace {

inline double easeInOutQuad(double t) {
    return t < 0.5 ? (2.0 * t * t) : (1.0 - std::pow(-2.0 * t + 2.0, 2.0) / 2.0);
}

std::mt19937& getRng() {
    static std::mt19937 rng(std::random_device{}());
    return rng;
}

float randomFloat(float minVal, float maxVal) {
    if (maxVal <= minVal) return minVal;
    std::uniform_real_distribution<float> dist(minVal, maxVal);
    return dist(getRng());
}

} // namespace

ImVec2 MoveAction::evaluate(double dt) {
    if (duration <= 0.0) {
        totalTime = duration;
        return end;
    }
    if (isFinished()) {
        return end;
    }
    totalTime += std::max(0.0, dt);
    if (totalTime >= duration) {
        totalTime = duration;
        return end;
    }
    double t = std::clamp(totalTime / duration, 0.0, 1.0);
    float eased = static_cast<float>(easeInOutQuad(t));
    return ImVec2(start.x + delta.x * eased, start.y + delta.y * eased);
}

bool MoveAction::isFinished() const {
    return totalTime >= duration;
}

double MoveAction::getProgress() const {
    if (duration <= 0.0) return 1.0;
    return std::clamp(totalTime / duration, 0.0, 1.0);
}

Menu& Menu::get() {
    static Menu instance;
    return instance;
}

void Menu::init() {
    if (m_initialized) return;

    setupWindows();

    ImGuiCocos::get()
        .setup([this] {
            auto& io = ImGui::GetIO();
            io.IniFilename = nullptr;
            std::error_code ec;
            auto resDir = std::filesystem::path(Mod::get()->getResourcesDir().native());
            auto fontPath = resDir / "Poppins.ttf";
            if (!std::filesystem::exists(fontPath, ec)) {
                fontPath = resDir / "fonts" / "Poppins.ttf";
            }
            if (std::filesystem::exists(fontPath, ec)) {
                m_sizedFonts.clear();
                // 4 strategic sizes keep atlas compact (<2048px) on Android while staying razor-sharp from 576p to 4K
                static const float kSizes[] = {11.0f, 14.0f, 18.0f, 24.0f};
                for (float sz : kSizes) {
                    ImFontConfig fontCfg;
                    fontCfg.OversampleH = 2;
                    fontCfg.OversampleV = 2;
                    fontCfg.PixelSnapH = true;
                    if (ImFont* f = io.Fonts->AddFontFromFileTTF(fontPath.string().c_str(), sz, &fontCfg)) {
                        m_sizedFonts.emplace_back(sz, f);
                        if (std::abs(sz - 18.0f) < 0.1f) {
                            m_font = f;
                        }
                    }
                }
                if (!m_font && !m_sizedFonts.empty()) {
                    m_font = m_sizedFonts.back().second;
                }
                if (m_font) {
                    io.FontDefault = m_font;
                }

                ImFontConfig wmCfg;
                wmCfg.OversampleH = 1;
                wmCfg.OversampleV = 1;
                wmCfg.PixelSnapH = true;
                m_watermarkFont = io.Fonts->AddFontFromFileTTF(fontPath.string().c_str(), 44.0f, &wmCfg);
            }
        })
        .draw([this] {
            this->draw();
        });

    m_initialized = true;
}

ImVec2 Menu::randomWindowPosition(const ImVec2& screenSize, const ImVec2& windowSize) {
    float w = windowSize.x > 10.0f ? windowSize.x : 200.0f;
    float h = windowSize.y > 10.0f ? windowSize.y : 200.0f;

    // Pick a random side of the screen (0: top, 1: bottom, 2: left, 3: right) matching Eclipse mod menu
    std::uniform_int_distribution<int> sideDist(0, 3);
    switch (sideDist(getRng())) {
        case 0: // Top
            return ImVec2(randomFloat(0.0f, std::max(0.0f, screenSize.x - w)), -h - 40.0f);
        case 1: // Bottom
            return ImVec2(randomFloat(0.0f, std::max(0.0f, screenSize.x - w)), screenSize.y + 40.0f);
        case 2: // Left
            return ImVec2(-w - 40.0f, randomFloat(0.0f, std::max(0.0f, screenSize.y - h)));
        default: // Right
            return ImVec2(screenSize.x + 40.0f, randomFloat(0.0f, std::max(0.0f, screenSize.y - h)));
    }
}

void Menu::updateWindowLayout(ImVec2 displaySize, float effectiveScale) {
    constexpr int NUM_COLS = 10;
    float margin = std::max(2.0f, std::round(3.5f * effectiveScale));
    float topMargin = margin;
    float maxFitColWidth = (displaySize.x - margin * (NUM_COLS + 1)) / static_cast<float>(NUM_COLS);
    float colWidth = std::min(std::round(184.0f * effectiveScale), maxFitColWidth);
    colWidth = std::max(82.0f * effectiveScale, colWidth);

    std::array<float, NUM_COLS> colY{};
    colY.fill(topMargin);
    float frameH = ImGui::GetFrameHeight();
    for (auto& win : m_windows) {
        int c = std::clamp(win.column, 0, NUM_COLS - 1);
        win.pos = ImVec2(margin + c * (colWidth + margin), colY[c]);
        float estimatedH = win.collapsed ? frameH : (win.size.y > 14.0f ? win.size.y : 140.0f * effectiveScale);
        colY[c] += estimatedH + margin;
    }
}

void Menu::triggerWindowAnimations(bool state, ImVec2 displaySize, float effectiveScale) {
    m_actions.clear();
    double duration = static_cast<double>(std::clamp(Config::get().getInt("home.anim_speed", 250), 0, 2000)) / 1000.0;
    if (displaySize.x <= 0.0f || displaySize.y <= 0.0f) {
        displaySize = ImVec2(1920.0f, 1080.0f);
    }

    if (!m_hasMeasuredSizes) {
        updateWindowLayout(displaySize, effectiveScale);
    }

    m_actions.reserve(m_windows.size());
    for (size_t i = 0; i < m_windows.size(); ++i) {
        auto& win = m_windows[i];
        ImVec2 offscreen = randomWindowPosition(displaySize, win.size);
        ImVec2 target = state ? win.pos : offscreen;

        if (state && m_animProgress <= 0.01f) {
            win.drawPos = offscreen;
        }

        MoveAction action;
        action.windowIndex = i;
        action.start = win.drawPos;
        action.end = target;
        action.delta = ImVec2(target.x - win.drawPos.x, target.y - win.drawPos.y);
        action.duration = duration;
        action.totalTime = 0.0;
        m_actions.push_back(action);
    }
}

void Menu::toggle() {
    auto now = std::chrono::steady_clock::now();
    if (m_lastToggleTime.time_since_epoch().count() != 0) {
        double elapsedMs = std::chrono::duration<double, std::milli>(now - m_lastToggleTime).count();
        // Prevent mechanical switch chatter / micro double-click on Tab from opening and instantly closing
        if (m_isOpen && elapsedMs < 250.0) {
            return;
        }
        if (!m_isOpen && elapsedMs < 150.0) {
            return;
        }
    }
    m_lastToggleTime = now;

    m_isOpen = !m_isOpen;
    m_justToggled = true;
    m_pendingToggleAnim = true;

    // Always clear previous search query when closing or opening the menu
    Config::get().setString("home.search", "");
    m_clearSearchInput = true;

    if (m_isOpen && Config::get().getBool("home.auto_select", false)) {
        m_focusSearchNextFrame = true;
    }
    if (!m_isOpen) {
        Config::get().save();
    }

#ifdef GEODE_IS_DESKTOP
    if (auto* glv = cocos2d::CCEGLView::sharedOpenGLView()) {
        if (m_isOpen) {
            glv->showCursor(true);
        } else {
            bool canShowInLevel = true;
            if (auto* pl = PlayLayer::get()) {
                canShowInLevel = pl->m_hasCompletedLevel ||
                                 pl->m_isPaused ||
                                 GameManager::sharedState()->getGameVariable("0024");
            }
            glv->showCursor(canShowInLevel);
        }
    }
#endif
}

void Menu::sortInterface() {
    m_sortFrames = 3;
    m_actions.clear();
}

void Menu::setupWindows() {
    m_windows.clear();
    // 10-column balanced Axis desktop window layout
    m_windows = {
        {"Axis",         0, 0, {0, 0}, {0, 0}, {0, 0}, false, false, [this] { drawAxisWindow(); }},
        {"Keybinds",     0, 1, {0, 0}, {0, 0}, {0, 0}, false, false, [this] { drawKeybindsWindow(); }},
        {"Bypass",       1, 0, {0, 0}, {0, 0}, {0, 0}, false, false, [this] { drawBypassWindow(); }},
        {"Favorites",    1, 1, {0, 0}, {0, 0}, {0, 0}, false, true,  [this] { drawFavoritesWindow(); }},
        {"Creator",      2, 0, {0, 0}, {0, 0}, {0, 0}, false, false, [this] { drawCreatorWindow(); }},
        {"Cosmetic",     3, 0, {0, 0}, {0, 0}, {0, 0}, false, true,  [this] { drawCosmeticWindow(); }},
        {"Level",        4, 0, {0, 0}, {0, 0}, {0, 0}, false, true,  [this] { drawLevelWindow(); }},
        {"Status",       5, 0, {0, 0}, {0, 0}, {0, 0}, false, false, [this] { drawStatusWindow(); }},
        {"Universal",    6, 0, {0, 0}, {0, 0}, {0, 0}, false, false, [this] { drawUniversalWindow(); }},
        {"Display",      7, 0, {0, 0}, {0, 0}, {0, 0}, false, false, [this] { drawDisplayWindow(); }},
        {"Interface",    7, 1, {0, 0}, {0, 0}, {0, 0}, false, false, [this] { drawInterfaceWindow(); }},
        {"Utility",      8, 0, {0, 0}, {0, 0}, {0, 0}, false, false, [this] { drawUtilityWindow(); }},
        {"Cheat Safety", 8, 1, {0, 0}, {0, 0}, {0, 0}, false, false, [this] { drawCheatSafetyWindow(); }},
        {"Replay",       9, 0, {0, 0}, {0, 0}, {0, 0}, false, false, [this] { drawReplayWindow(); }},
        {"Screenshot",   9, 1, {0, 0}, {0, 0}, {0, 0}, false, false, [this] { drawScreenshotWindow(); }},
        {"Speedhack",    9, 2, {0, 0}, {0, 0}, {0, 0}, false, false, [this] { drawSpeedhackWindow(); }}
    };
}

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

    // Trigger pending open/close animations safely INSIDE an ImGui frame
    if (m_pendingToggleAnim) {
        m_pendingToggleAnim = false;
        Theme::applyStyle(effectiveScale);
        triggerWindowAnimations(m_isOpen, io.DisplaySize, effectiveScale);
    }

    // Update MoveActions safely by window index
    for (auto& action : m_actions) {
        ImVec2 nextPos = action.evaluate(dt);
        if (action.windowIndex < m_windows.size()) {
            m_windows[action.windowIndex].drawPos = nextPos;
        }
    }
    std::erase_if(m_actions, [](const MoveAction& a) {
        return a.isFinished();
    });

    bool isAnimating = !m_actions.empty();
    if (!m_isOpen && !isAnimating) {
        m_animProgress = 0.0f;
        ImGuiCocos::get().setInputMode(ImGuiCocos::InputMode::Default);
        return;
    }

    if (m_isOpen) {
        ImGuiCocos::get().setInputMode(ImGuiCocos::InputMode::Blocking);
    } else {
        ImGuiCocos::get().setInputMode(ImGuiCocos::InputMode::Default);
    }

    // Animation progress for watermark / opacity
    if (isAnimating) {
        double avgProg = 0.0;
        for (const auto& a : m_actions) {
            avgProg += a.getProgress();
        }
        avgProg /= static_cast<double>(m_actions.size());
        m_animProgress = m_isOpen ? static_cast<float>(avgProg) : (1.0f - static_cast<float>(avgProg));
    } else {
        m_animProgress = m_isOpen ? 1.0f : 0.0f;
    }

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

    // Draw Axis watermark at bottom-right of screen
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

    if (io.DisplaySize.x != m_lastDisplaySize.x || io.DisplaySize.y != m_lastDisplaySize.y) {
        m_lastDisplaySize = io.DisplaySize;
        m_sortFrames = 3;
    }

    if (m_sortFrames > 0) {
        updateWindowLayout(io.DisplaySize, effectiveScale);
        if (!isAnimating) {
            for (auto& win : m_windows) {
                win.drawPos = win.pos;
            }
        } else {
            // Keep opening animation targets aligned with freshly measured layout positions
            for (auto& act : m_actions) {
                if (m_isOpen && act.windowIndex < m_windows.size()) {
                    act.end = m_windows[act.windowIndex].pos;
                    act.delta = ImVec2(act.end.x - act.start.x, act.end.y - act.start.y);
                }
            }
        }
    }

    constexpr int NUM_COLS = 10;
    float margin = std::max(2.0f, std::round(3.5f * effectiveScale));
    float maxFitColWidth = (io.DisplaySize.x - margin * (NUM_COLS + 1)) / static_cast<float>(NUM_COLS);
    float colWidth = std::min(std::round(184.0f * effectiveScale), maxFitColWidth);
    colWidth = std::max(82.0f * effectiveScale, colWidth);

    float colAlpha = std::clamp(m_animProgress * 1.5f, 0.0f, 1.0f);
    bool darkText = Config::get().getBool("home.theme.dark_text", false);

    for (auto& win : m_windows) {
        ImGui::SetNextWindowPos(win.drawPos, ImGuiCond_Always);

        float headerH = ImGui::GetFrameHeight();
        if (win.collapsed) {
            ImGui::SetNextWindowSizeConstraints(ImVec2(colWidth, headerH), ImVec2(colWidth, headerH));
        } else {
            float maxWinH = std::max(headerH, io.DisplaySize.y - win.pos.y - 10.0f * effectiveScale);
            ImGui::SetNextWindowSizeConstraints(
                ImVec2(colWidth, headerH),
                ImVec2(colWidth, maxWinH)
            );
        }

        ImGuiWindowFlags flags =
            ImGuiWindowFlags_AlwaysAutoResize |
            ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoTitleBar |
            ImGuiWindowFlags_NoScrollbar |
            ImGuiWindowFlags_NoScrollWithMouse;

        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, colAlpha);
        ImGui::PushID(win.title.c_str());
        if (ImGui::Begin(win.title.c_str(), nullptr, flags)) {
            // Draw Axis custom header bar with '-' collapse icon on left
            ImVec2 winPos = ImGui::GetWindowPos();
            float winW = ImGui::GetWindowWidth();
            auto cTitle = Config::get().getColor("home.theme.title_accent", {0.796f, 0.651f, 0.969f, 1.0f});
            ImU32 headerCol = ImGui::ColorConvertFloat4ToU32(ImVec4(cTitle[0], cTitle[1], cTitle[2], colAlpha));
            ImU32 headerBottomLine = ImGui::ColorConvertFloat4ToU32(ImVec4(cTitle[0] * 0.55f, cTitle[1] * 0.55f, cTitle[2] * 0.55f, colAlpha));
            ImU32 titleTextCol = darkText
                ? ImGui::ColorConvertFloat4ToU32(ImVec4(0.10f, 0.10f, 0.14f, colAlpha))
                : ImGui::ColorConvertFloat4ToU32(ImVec4(1.0f, 1.0f, 1.0f, colAlpha));

            auto* dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(winPos, ImVec2(winPos.x + winW, winPos.y + headerH), headerCol);
            dl->AddLine(ImVec2(winPos.x, winPos.y + headerH), ImVec2(winPos.x + winW, winPos.y + headerH), headerBottomLine, 1.0f);

            // Minus '-' (or '+' when collapsed) icon on the left side of the header bar
            float minusY = std::round(winPos.y + headerH * 0.5f);
            float iconLeft = winPos.x + 5.0f * effectiveScale;
            float iconRight = winPos.x + 11.0f * effectiveScale;
            float iconThick = std::max(1.2f, 1.7f * effectiveScale);
            dl->AddLine(ImVec2(iconLeft, minusY), ImVec2(iconRight, minusY), titleTextCol, iconThick);
            if (win.collapsed) {
                float iconMidX = std::round((iconLeft + iconRight) * 0.5f);
                float halfH = 3.0f * effectiveScale;
                dl->AddLine(ImVec2(iconMidX, minusY - halfH), ImVec2(iconMidX, minusY + halfH), titleTextCol, iconThick);
            }

            // Centered window title
            ImVec2 textSz = ImGui::CalcTextSize(win.title.c_str());
            dl->AddText(
                ImVec2(std::round(winPos.x + (winW - textSz.x) * 0.5f), std::round(winPos.y + (headerH - textSz.y) * 0.5f)),
                titleTextCol,
                win.title.c_str()
            );

            // Invisible button over header for collapsing and dragging
            ImGui::SetCursorScreenPos(winPos);
            if (ImGui::InvisibleButton("##header_btn", ImVec2(winW, headerH))) {
                if (!ImGui::IsMouseDragging(0, 3.0f)) {
                    win.collapsed = !win.collapsed;
                }
            }
            if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0, 2.0f)) {
                win.pos.x = std::clamp(win.pos.x + io.MouseDelta.x, 0.0f, std::max(0.0f, io.DisplaySize.x - winW));
                win.pos.y = std::clamp(win.pos.y + io.MouseDelta.y, 0.0f, std::max(0.0f, io.DisplaySize.y - headerH));
                win.drawPos = win.pos;
                m_actions.clear();
                ImGui::SetWindowPos(win.drawPos);
            }

            if (!win.collapsed && win.drawContent) {
                ImGui::SetCursorScreenPos(ImVec2(
                    winPos.x + ImGui::GetStyle().WindowPadding.x,
                    winPos.y + headerH + ImGui::GetStyle().WindowPadding.y
                ));
                if (win.scrollable) {
                    float maxBodyH = std::max(
                        40.0f * effectiveScale,
                        io.DisplaySize.y - win.pos.y - headerH - 14.0f * effectiveScale
                    );
                    ImGui::SetNextWindowSizeConstraints(ImVec2(0.0f, 0.0f), ImVec2(FLT_MAX, maxBodyH));
                    if (ImGui::BeginChild("##scroll_body", ImVec2(0.0f, 0.0f), ImGuiChildFlags_AutoResizeY, ImGuiWindowFlags_None)) {
                        win.drawContent();
                    }
                    ImGui::EndChild();
                } else {
                    win.drawContent();
                }
            }

            // Save measured window size for clean layout stacking
            win.size = ImGui::GetWindowSize();
        }
        ImGui::End();
        ImGui::PopID();
        ImGui::PopStyleVar();
    }

    drawDetectMacrosPopup(effectiveScale);

    if (activeFont) {
        ImGui::PopFont();
    }

    m_hasMeasuredSizes = true;
    if (m_sortFrames > 0 && m_isOpen && m_animProgress >= 0.999f) {
        m_sortFrames--;
    }
}

// ============================================================================
// 1. Axis Window
// ============================================================================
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

// ============================================================================
// 2. Screenshot Window
// ============================================================================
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

// ============================================================================
// 3. Bypass Window
// ============================================================================
void Menu::drawBypassWindow() {
    Theme::toggle("Challenge Level", "bypass.challenge", "BYPASS/HACK_CHALLENGE");
    Theme::toggle("Keymaster", "bypass.keymaster", "BYPASS/HACK_KEYMASTER");
    Theme::toggle("Main Levels", "bypass.main_levels", "BYPASS/HACK_MAIN_LEVELS");
    Theme::toggle("Music Customiser", "bypass.music_unlocker", "BYPASS/HACK_MUSIC_UNLOCKER");
    Theme::toggle("Slider Limit", "bypass.slider_limit", "BYPASS/HACK_SLIDER_LIMIT");
    Theme::toggle("Text Length", "bypass.text_length", "BYPASS/HACK_TEXT_LENGTH");
    Theme::toggle("Treasure Room", "bypass.treasure_room", "BYPASS/HACK_TREASURE_ROOM");
    Theme::toggle("Unlock Icons", "bypass.unlock_icons", "BYPASS/HACK_UNLOCK_ICONS");
    Theme::toggle("Unlock Shops", "bypass.unlock_shops", "BYPASS/HACK_UNLOCK_SHOPS");
    Theme::toggle("Unlock Vaults", "bypass.unlock_vaults", "BYPASS/HACK_UNLOCK_VAULTS");
}

// ============================================================================
// 4. Speedhack Window
// ============================================================================
void Menu::drawSpeedhackWindow() {
    Theme::spinnerToggleFloat(
        "Speed", "x", "speedhack.speed", 0.05f, 0.01f, 100.0f, "%.1f",
        "Enabled", "speedhack.enabled", "SPEEDHACK/LAYOUT/HACK_SPEEDHACK"
    );
    Theme::toggle("Gameplay Only", "speedhack.gameplay_only", "SPEEDHACK/HACK_SPEEDHACK_GAMEPLAY_ONLY");
    Theme::toggle("Speedhack Audio", "speedhack.audio", "SPEEDHACK/HACK_SPEEDHACK_AUDIO");
    Theme::toggle("Classic Mode", "speedhack.classic", "SPEEDHACK/HACK_SPEEDHACK_CLASSIC/HACK_SPEEDHACK");
}

// ============================================================================
// 5. Creator Window
// ============================================================================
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

// ============================================================================
// 6. Cosmetic Window
// ============================================================================
void Menu::drawCosmeticWindow() {
    Theme::toggleWithPopup("Accurate Percentage", "cosmetic.accurate_percentage", "COSMETIC/ACCURATE_PERCENTAGE/HACK_ACCURATE_PERCENTAGE", [] {
        Theme::toggle("Better Calculation", "cosmetic.accurate_percentage.better_calc", "COSMETIC/ACCURATE_PERCENTAGE/DROPDOWN/BETTER_CALCULATION");
        Theme::spinnerInt("##acc_dec", "Decimals", "", "cosmetic.accurate_percentage.decimals", 1, 0, 8);
    });
    Theme::toggle("Hide Pause Button", "cosmetic.hide_pause_button", "COSMETIC/HACK_HIDE_PAUSE_BUTTON");
    Theme::toggle("Hide Pause Menu", "cosmetic.hide_pause_menu", "COSMETIC/HACK_HIDE_PAUSE_MENU");
    Theme::toggle("Hide Player", "cosmetic.hide_player", "COSMETIC/HACK_HIDE_PLAYER");
    Theme::toggle("No Camera", "cosmetic.no_camera", "COSMETIC/HACK_NO_CAMERA");
    Theme::toggle("No Camera Zoom", "cosmetic.no_camera_zoom", "COSMETIC/HACK_NO_CAMERA_ZOOM");
    Theme::toggle("No Circle Effect", "cosmetic.no_circle_effect", "COSMETIC/HACK_NO_CIRCLES");
    Theme::toggle("No Dash Fire", "cosmetic.no_dash_fire", "COSMETIC/HACK_NO_DASH_FIRE");
    Theme::toggle("No Death Effect", "cosmetic.no_death_effect", "COSMETIC/HACK_NO_DEATH_EFFECT");
    Theme::toggle("No End Shake", "cosmetic.no_end_shake", "COSMETIC/HACK_NO_END_SHAKE");
    Theme::toggle("No Ghost Trail", "cosmetic.no_ghost_trail", "COSMETIC/HACK_NO_GHOST_TRAIL");
    Theme::toggle("No Glow", "cosmetic.no_glow", "COSMETIC/HACK_NO_GLOW");
    Theme::toggle("No Mirror", "cosmetic.no_mirror", "COSMETIC/HACK_NO_MIRROR");
    Theme::toggle("No New Best Popup", "cosmetic.no_new_best_popup", "COSMETIC/HACK_NO_NEW_BEST_POPUP");
    Theme::toggle("No Orb Ring", "cosmetic.no_orb_ring", "COSMETIC/HACK_NO_ORB_RING");
    Theme::toggle("No Particles", "cosmetic.no_particles", "COSMETIC/NO_PARTICLES/HACK_NO_PARTICLES");
    Theme::toggle("No Particles Classic", "cosmetic.no_particles_classic", "COSMETIC/HACK_NO_PARTICLES_CLASSIC");
    Theme::toggle("No Portal Circle", "cosmetic.no_portal_circle", "COSMETIC/HACK_NO_PORTAL_CIRCLE");
    Theme::toggle("No Portal Lightning", "cosmetic.no_portal_lightning", "COSMETIC/HACK_NO_PORTAL_LIGHTNING");
    Theme::toggle("No Pulse", "cosmetic.no_pulse", "COSMETIC/HACK_NO_PULSE");
    Theme::toggle("No Respawn Flash", "cosmetic.no_respawn_flash", "COSMETIC/HACK_NO_RESPAWN_FLASH");
    Theme::toggle("No Robot Fire", "cosmetic.no_robot_fire", "COSMETIC/HACK_NO_ROBOT_FIRE");
    Theme::toggle("No Shaders", "cosmetic.no_shaders", "COSMETIC/HACK_NO_SHADERS");
    Theme::toggle("No Shake", "cosmetic.no_shake", "COSMETIC/HACK_NO_SHAKE");
    Theme::toggle("No Spider Dash", "cosmetic.no_spider_dash", "COSMETIC/HACK_NO_SPIDER_DASH");
    Theme::toggle("No Swing Fire", "cosmetic.no_swing_fire", "COSMETIC/HACK_NO_SWING_FIRE");
    Theme::toggle("No Trail", "cosmetic.no_trail", "COSMETIC/HACK_NO_TRAIL");
    Theme::toggle("No Wave Pulse", "cosmetic.no_wave_pulse", "COSMETIC/HACK_NO_WAVE_PULSE");
    Theme::toggle("No Wave Trail", "cosmetic.no_wave_trail", "COSMETIC/HACK_NO_WAVE_TRAIL");
    Theme::toggle("No Trail Behind Wave", "cosmetic.no_trail_behind_wave", "COSMETIC/HACK_NO_WAVE_TRAIL_BEHIND");
    Theme::toggle("Player 1 on Top", "cosmetic.player_1_on_top", "COSMETIC/HACK_PLAYER_1_ON_TOP");
    Theme::toggle("Player on Top", "cosmetic.player_on_top", "COSMETIC/HACK_PLAYER_ON_TOP");
    Theme::toggle("Show Total Attempts", "cosmetic.show_total_attempts", "COSMETIC/HACK_SHOW_TOTAL_ATTEMPTS");
    Theme::toggle("Solid Wave Trail", "cosmetic.solid_wave_trail", "COSMETIC/HACK_SOLID_WAVE_TRAIL");
    Theme::toggle("StartPos Reset Camera", "cosmetic.startpos_reset_camera", "COSMETIC/HACK_STARTPOS_RESET_CAMERA");
    Theme::toggle("Stop Triggers on Death", "cosmetic.stop_triggers_on_death", "COSMETIC/HACK_STOP_TRIGGERS_ON_DEATH");
    Theme::toggle("Trail Always On", "cosmetic.trail_always_on", "COSMETIC/HACK_TRAIL_ALWAYS_ON");
    Theme::toggleWithPopup("Trail Cutting", "cosmetic.trail_cutting", "COSMETIC/TRAIL_CUTTING/HACK_TRAIL_CUTTING", [] {
        Theme::spinnerFloat("##tc_rate", "Rate", "x", "cosmetic.trail_cutting.rate", 0.1f, 0.1f, 10.0f, "%.1f");
    });
    Theme::toggleWithPopup("Wave Pulse Size", "cosmetic.wave_pulse_size", "COSMETIC/WAVE_PULSE_SIZE/HACK_WAVE_PULSE_SIZE", [] {
        Theme::spinnerFloat("##wps_mult", "Wave Pulse Multiplier", "x", "cosmetic.wave_pulse_size.mult", 0.1f, 0.0f, 10.0f, "%.1f");
    });
}

// ============================================================================
// 7. Level Window
// ============================================================================
void Menu::drawLevelWindow() {
    Theme::toggle("0% Practice Complete", "level.0_practice_complete", "LEVEL/HACK_0_PRACTICE_COMPLETE");
    Theme::toggle("Allow Pause Buffering", "level.allow_pause_buffering", "LEVEL/HACK_ALLOW_PAUSE_BUFFERING");
    Theme::toggle("All Modes Platformer", "level.all_modes_platformer", "LEVEL/HACK_ALL_MODES_PLATFORMER");
    Theme::toggleWithPopup("Auto Clicker", "level.auto_clicker", "LEVEL/AUTO_CLICKER/HACK_AUTO_CLICKER", [] {
        Theme::spinnerInt("##ac_hold", "Hold", " frames", "level.auto_clicker.hold", 1, 1, 1000);
        Theme::spinnerInt("##ac_rel", "Release", " frames", "level.auto_clicker.release", 1, 1, 1000);
        Theme::spinnerInt("##ac_off", "Offset", " frames", "level.auto_clicker.offset", 1, 0, 1000);
        static const char* acModes[] = {"Both Players", "Player 1", "Player 2"};
        int& m = Config::get().refInt("level.auto_clicker.mode", 0);
        for (int i = 0; i < 3; ++i) {
            if (ImGui::RadioButton(acModes[i], m == i)) { m = i; Config::get().markDirty(); }
        }
    });
    Theme::toggleWithPopup("Auto Kill", "level.auto_kill", "LEVEL/AUTO_KILL/HACK_AUTO_KILL", [] {
        Theme::spinnerFloat("##ak_cl", "Classic", "%", "level.auto_kill.classic_pct", 1.0f, 0.0f, 100.0f, "%.1f");
        Theme::spinnerFloat("##ak_pl", "Platformer", "s", "level.auto_kill.plat_time", 1.0f, 0.1f, 3600.0f, "%.1f");
    });
    Theme::toggle("Auto Pickup Coins", "level.auto_pickup_coins", "LEVEL/AUTO_PICKUP_COINS/HACK_AUTO_PICKUP_COINS");
    Theme::toggle("Auto Song Download", "level.auto_song_download", "LEVEL/HACK_AUTO_SONG_DOWNLOAD");
    if (Theme::toggleWithPopup("Click Between Frames", "level.cbf", "LEVEL/CBF/HACK_CBF", [] {
        if (Theme::toggle("Click on Steps", "level.cbf.click_on_steps", "LEVEL/CBF/DROPDOWN/CLICK_ON_STEPS")) {
            hacks::syncCBFSettings();
        }
    })) {
        hacks::syncCBFSettings();
    }
    Theme::toggle("Checkpoint Limit Bypass", "level.checkpoint_limit_bypass", "LEVEL/HACK_CHECKPOINT_LIMIT_BYPASS");
    Theme::toggle("Collect Coins In Practice", "level.collect_coins_practice", "LEVEL/HACK_COLLECT_COINS_IN_PRACTICE");
    Theme::toggle("Confirm Exit", "level.confirm_exit", "LEVEL/HACK_CONFIRM_EXIT");
    Theme::toggle("Confirm Full Reset", "level.confirm_full_reset", "LEVEL/HACK_CONFIRM_FULL_RESET");
    Theme::toggle("Confirm Normal", "level.confirm_normal", "LEVEL/HACK_CONFIRM_NORMAL");
    Theme::toggle("Confirm Practice", "level.confirm_practice", "LEVEL/HACK_CONFIRM_PRACTICE");
    Theme::toggle("Confirm Reset", "level.confirm_reset", "LEVEL/HACK_CONFIRM_RESET");
    Theme::toggleWithPopup("Force Ice", "level.force_ice", "LEVEL/FORCE_ICE/HACK_FORCE_ICE", [] {
        Theme::toggle("Disable Ice", "level.force_ice.disable");
    });
    Theme::toggle("Force Platformer", "level.force_platformer", "LEVEL/HACK_FORCE_PLATFORMER");
    Theme::toggleWithPopup("Frame Stepper", "level.frame_stepper", "LEVEL/FRAME_STEPPER/HACK_FRAME_STEPPER", [] {
        Theme::keybindBox("Step", "level.frame_stepper.step_key");
        Theme::keybindBox("Pause", "level.frame_stepper.pause_key");
    });
    Theme::toggleWithPopup("Hitbox Multiplier", "level.hitbox_multiplier", "LEVEL/HITBOX_MULTIPLIER/HACK_HITBOX_MULTIPLIER", [] {
        Theme::spinnerToggleFloat("Multiplier", "x", "level.hitbox_mult.hazards_val", 0.05f, 0.01f, 10.0f, "%.2f", "Hazards", "level.hitbox_mult.hazards");
        Theme::spinnerToggleFloat("Multiplier", "x", "level.hitbox_mult.saws_val", 0.05f, 0.01f, 10.0f, "%.2f", "Saws", "level.hitbox_mult.saws");
        Theme::spinnerToggleFloat("Multiplier", "x", "level.hitbox_mult.solids_val", 0.05f, 0.01f, 10.0f, "%.2f", "Solids", "level.hitbox_mult.solids");
    });
    Theme::toggle("Instant Complete", "level.instant_complete", "LEVEL/HACK_INSTANT_COMPLETE");
    Theme::toggle("Jump Hack", "level.jump_hack", "LEVEL/HACK_JUMP_HACK");
    Theme::toggleWithPopup("Noclip", "level.noclip", "LEVEL/NOCLIP/HACK_NOCLIP", [] {
        Theme::toggle("Player 1", "level.noclip.p1");
        Theme::toggle("Player 2", "level.noclip.p2");
        Theme::toggle("Complete on 0 Deaths", "level.noclip.complete_on_0_deaths");
        Theme::toggleWithColor("Tint", "level.noclip.tint", "level.noclip.tint_color");
        Theme::toggle("Passable Platformer", "level.noclip.passable_plat", "LEVEL/NOCLIP/DROPDOWN/PLATFORMER_WALLS");
    });
    Theme::toggleWithPopup("Noclip Limits", "level.noclip_limits", "LEVEL/NOCLIP_LIMITS/HACK_NOCLIP_LIMITS", [] {
        Theme::spinnerToggleFloat("", "%", "level.noclip_limits.acc_limit", 0.1f, 1.0f, 100.0f, "%.2f", "Accuracy Limit", "level.noclip_limits.acc_on");
        Theme::spinnerToggleInt("", " Deaths", "level.noclip_limits.deaths_limit", 1, 1, 1000, "Death Limit", "level.noclip_limits.deaths_on");
    });
    Theme::toggleWithPopup("No Collision", "level.no_collision", "LEVEL/NO_COLLISION/HACK_NO_COLLISION", [] {
        Theme::toggle("Hazards", "level.no_collision.hazards");
        Theme::toggle("Slopes", "level.no_collision.slopes");
        Theme::toggle("Solids", "level.no_collision.solids");
        Theme::toggle("Specials", "level.no_collision.specials");
    });
    Theme::toggle("Pause During Complete", "level.pause_during_complete", "LEVEL/HACK_PAUSE_DURING_COMPLETE");
    Theme::toggle("Practice Music", "level.practice_music", "LEVEL/HACK_PRACTICE_MUSIC");
#ifndef GEODE_IS_WINDOWS
    Theme::toggleWithPopup("Random Seed", "level.random_seed", "LEVEL/RANDOM_SEED/HACK_RANDOM_SEED", [] {
        Theme::spinnerInt("##rs_seed", "Seed", "", "level.random_seed.seed", 1, 0, 9999999);
        Theme::toggle("Lock Variance", "level.random_seed.lock_variance", "LEVEL/RANDOM_SEED/DROPDOWN/HACK_LOCK_VARIANCE");
    });
#endif
    Theme::toggle("Replay Last Checkpoint", "level.replay_last_checkpoint", "LEVEL/HACK_REPLAY_LAST_CHECKPOINT");
    Theme::toggleWithPopup("Respawn Time", "level.respawn_time", "LEVEL/RESPAWN_TIME/HACK_RESPAWN_TIME", [] {
        Theme::spinnerInt("##rt_ms", "Time", "ms", "level.respawn_time.ms", 25, 0, 5000);
        Theme::toggle("Ignore Speedhack", "level.respawn_time.ignore_speedhack");
    });
    Theme::toggle("Shipcopter", "level.shipcopter", "LEVEL/HACK_SHIPCOPTER");
    Theme::toggleWithPopup("Show Hitboxes", "level.show_hitboxes", "LEVEL/SHOW_HITBOXES/HACK_SHOW_HITBOXES", [] {
        Theme::toggle("Player", "level.show_hitboxes.player");
        Theme::toggle("Player Rotated", "level.show_hitboxes.player_rot");
        Theme::toggle("Player Collision Block", "level.show_hitboxes.player_col");
        Theme::toggleWithColor("Solids", "level.show_hitboxes.solids", "level.show_hitboxes.solids_color");
        Theme::toggleWithColor("Hazards", "level.show_hitboxes.hazards", "level.show_hitboxes.hazards_color");
        Theme::toggleWithColor("Passable", "level.show_hitboxes.passable", "level.show_hitboxes.passable_color");
        Theme::toggleWithColor("Specials", "level.show_hitboxes.specials", "level.show_hitboxes.specials_color");
        Theme::toggle("Fill Hitboxes", "level.show_hitboxes.fill");
        Theme::toggle("Axis-Aligned Only", "level.show_hitboxes.axis_aligned");
        Theme::toggle("Hide Used Objects", "level.show_hitboxes.hide_used");
        Theme::spinnerFloat("##sh_op", "Opacity", "%", "level.show_hitboxes.opacity", 1.0f, 0.0f, 100.0f, "%.0f");
        Theme::spinnerFloat("##sh_st", "Stroke Size", "", "level.show_hitboxes.stroke", 0.25f, 0.25f, 5.0f, "%.2f");
    });
    Theme::toggleWithPopup("Show Hitboxes on Death", "level.show_hitboxes_on_death", "LEVEL/SHOW_HITBOXES_ON_DEATH/HACK_SHOW_HITBOXES_ON_DEATH", [] {
        Theme::toggle("Show with Noclip", "level.show_hitboxes_on_death.noclip");
        Theme::toggle("Show Death Object", "level.show_hitboxes_on_death.death_obj");
        Theme::toggle("Allow Hitbox Trail", "level.show_hitboxes_on_death.trail");
    });
    Theme::toggleWithPopup("Show Hitboxes Trail", "level.show_hitboxes_trail", "LEVEL/SHOW_HITBOXES_TRAIL/HACK_SHOW_HITBOXES_TRAIL", [] {
        Theme::spinnerInt("##sht_len", "Draw Length", " frames", "level.show_hitboxes_trail.max_draw", 10, 10, 2400);
        Theme::spinnerFloat("##sht_op", "Trail Opacity", "%", "level.show_hitboxes_trail.opacity", 1.0f, 0.0f, 100.0f, "%.0f");
        Theme::toggle("Always Show in Editor", "level.show_hitboxes_trail.always_in_editor");
        Theme::toggle("Require Show Hitboxes", "level.show_hitboxes_trail.require_hitboxes");
        Theme::toggle("Uncapped Editor Length", "level.show_hitboxes_trail.uncapped_editor");
        Theme::toggle("Highlight Half-ticks", "level.show_hitboxes_trail.highlight_halfticks");
    });
    Theme::toggleWithPopup("Show Layout", "level.show_layout", "LEVEL/SHOW_LAYOUT/HACK_SHOW_LAYOUT", [] {
        Theme::toggleWithColor("Background", "level.show_layout.bg", "level.show_layout.bg_color");
        Theme::toggleWithColor("Ground", "level.show_layout.ground", "level.show_layout.ground_color");
        Theme::toggleWithColor("Middle Ground", "level.show_layout.mg", "level.show_layout.mg_color");
        Theme::toggleWithColor("Objects", "level.show_layout.obj", "level.show_layout.obj_color");
    });
    Theme::toggleWithPopup("Show Trajectory", "level.show_trajectory", "LEVEL/SHOW_TRAJECTORY/HACK_SHOW_TRAJECTORY", [] {
        Theme::spinnerInt("##st_iter", "Iterations", "", "level.show_trajectory.iterations", 10, 10, 1200);
        Theme::spinnerFloat("##st_th", "Thickness", "x", "level.show_trajectory.thickness", 0.1f, 0.5f, 5.0f, "%.1f");
        Theme::toggle("Player 1", "level.show_trajectory.p1");
        Theme::toggle("Player 2", "level.show_trajectory.p2");
        Theme::toggle("End Hitbox", "level.show_trajectory.hitbox");
        auto& holdCol = Config::get().refColor("level.show_trajectory.hold_color", {0.0f, 1.0f, 0.25f, 1.0f});
        if (ImGui::ColorEdit3("Hold Color", holdCol.data())) Config::get().markDirty();
        auto& relCol = Config::get().refColor("level.show_trajectory.release_color", {1.0f, 0.2f, 0.2f, 1.0f});
        if (ImGui::ColorEdit3("Release Color", relCol.data())) Config::get().markDirty();
    });
    Theme::toggle("Show Triggers", "level.show_triggers", "LEVEL/HACK_SHOW_TRIGGERS");
    Theme::toggleWithPopup("Smart StartPos", "level.smart_startpos", "LEVEL/SMART_STARTPOS/HACK_SMART_STARTPOS", [] {
        Theme::toggle("Gamemode Portals", "level.smart_startpos.gamemode");
        Theme::toggle("Speed Portals", "level.smart_startpos.speed");
        Theme::toggle("Size Portals", "level.smart_startpos.size");
        Theme::toggle("Mirror Portals", "level.smart_startpos.mirror");
    });
    Theme::toggleWithPopup("StartPos Switcher", "level.startpos_switcher", "LEVEL/STARTPOS_SWITCHER/HACK_STARTPOS_SWITCHER", [] {
        Theme::keybindBox("Left", "level.startpos_switcher.left_key");
        Theme::keybindBox("Right", "level.startpos_switcher.right_key");
        Theme::toggle("Classic Interface", "level.startpos_switcher.classic_ui", "LEVEL/STARTPOS_SWITCHER/DROPDOWN/CLASSIC_INTERFACE");
        Theme::toggle("Hide Classic Interface", "level.startpos_switcher.hide_ui", "LEVEL/STARTPOS_SWITCHER/DROPDOWN/HIDE_INTERFACE");
        Theme::toggle("Allow in Rated Levels", "level.startpos_switcher.allow_rated");
        Theme::toggle("Disable in Practice", "level.startpos_switcher.disable_practice");
        Theme::spinnerFloat("##sps_sc", "Interface Scale", "x", "level.startpos_switcher.ui_scale", 0.05f, 0.25f, 3.0f, "%.2f");
        Theme::toggle("Switch After Death", "level.startpos_switcher.switch_after_death");
        Theme::toggleWithPopup("Quick Switch", "level.startpos_switcher.quick_switch", "", [] {
            Theme::keybindBox("Level Start", "level.startpos_switcher.qs_0");
            static const char* qsLabels[] = {
                "1st StartPos", "2nd StartPos", "3rd StartPos", "4th StartPos", "5th StartPos",
                "6th StartPos", "7th StartPos", "8th StartPos", "9th StartPos", "10th StartPos",
                "11th StartPos", "12th StartPos", "13th StartPos", "14th StartPos", "15th StartPos"
            };
            for (int i = 0; i < 15; ++i) {
                Theme::keybindBox(qsLabels[i], fmt::format("level.startpos_switcher.qs_{}", i + 1));
            }
        });
    });
}

// ============================================================================
// 8. Status Window
// ============================================================================
void Menu::drawStatusWindow() {
    Theme::submenuPopup("Field Formatting", "status_fields", [] {
        for (int i = 1; i <= 24; ++i) {
            auto& lineStr = Config::get().refString(fmt::format("status.field.{}", i), "");
            if (ImGui::InputText(fmt::format("Status Line {}", i).c_str(), &lineStr)) {
                Config::get().markDirty();
            }
        }
    });

    static const char* fonts[] = {"Big Font", "Chat Font", "Gold Font"};
    int fIdx = std::clamp(Config::get().getInt("status.font", 0), 0, 2);
    std::string fontLabel = fmt::format("Font: {}", fonts[fIdx]);
    Theme::submenuPopup(fontLabel.c_str(), "status_font", [] {
        int& f = Config::get().refInt("status.font", 0);
        for (int i = 0; i < 3; ++i) {
            if (ImGui::RadioButton(fonts[i], f == i)) { f = i; Config::get().markDirty(); }
        }
    });

    float totalW = ImGui::GetContentRegionAvail().x;
    float halfW = (totalW - 2.0f) * 0.5f;
    Theme::spinnerFloat("##st_scale", "Scale", "x", "status.scale", 0.05f, 0.2f, 3.0f, "%.2f", halfW);
    ImGui::SameLine(0.0f, 2.0f);
    Theme::spinnerFloat("##st_opac", "Opacity", "x", "status.opacity", 0.05f, 0.05f, 1.0f, "%.2f", halfW);

    Theme::toggle("Hide Status", "status.hide");
    Theme::toggle("Hide Recording Label", "status.hide_recording_label");

    auto statusItem = [](const char* label, const std::string& key, std::function<void()> extra = nullptr, bool hasUnits = true) {
        Theme::toggleWithPopup(label, key, "", [key, extra, hasUnits] {
            static const char* positions[] = {
                "Top-left", "Top-right", "Bottom-left", "Bottom-right",
                "Top-centre", "Bottom-centre", "Center-left", "Center-right", "Centre"
            };
            static constexpr int kGridPos[9] = {0, 4, 1, 6, 8, 7, 2, 5, 3};
            static const char* kShort[9] = {"TL", "TC", "TR", "CL", "C", "CR", "BL", "BC", "BR"};
            int& pos = Config::get().refInt(key + ".pos", 0);
            if (pos < 0 || pos > 8) pos = 0;

            ImGui::TextDisabled("Position: %s", positions[pos]);
            for (int r = 0; r < 3; ++r) {
                for (int c = 0; c < 3; ++c) {
                    int idx = r * 3 + c;
                    int target = kGridPos[idx];
                    bool active = (pos == target);
                    if (active) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_CheckMark));
                    if (ImGui::Button(fmt::format("{}##{}_{}", kShort[idx], key, target).c_str(), ImVec2(42.0f, 0.0f))) {
                        pos = target;
                        Config::get().markDirty();
                    }
                    if (active) ImGui::PopStyleColor();
                    if (c < 2) ImGui::SameLine(0.0f, 3.0f);
                }
            }

            int& ord = Config::get().refInt(key + ".order", 0);
            if (ImGui::Button(fmt::format("Up##ord_up_{}", key).c_str(), ImVec2(46.0f, 0.0f))) {
                ord = std::clamp(ord - 1, -50, 50);
                Config::get().markDirty();
            }
            ImGui::SameLine(0.0f, 4.0f);
            ImGui::Text("#%d", ord);
            ImGui::SameLine(0.0f, 4.0f);
            if (ImGui::Button(fmt::format("Down##ord_dn_{}", key).c_str(), ImVec2(46.0f, 0.0f))) {
                ord = std::clamp(ord + 1, -50, 50);
                Config::get().markDirty();
            }

            static const char* aligns[] = {"Auto", "Left", "Center", "Right"};
            int& alignMode = Config::get().refInt(key + ".align", 0);
            if (alignMode < 0 || alignMode > 3) alignMode = 0;
            Theme::submenuPopup(fmt::format("Text Align: {}", aligns[alignMode]).c_str(), fmt::format("aln_{}", key).c_str(), [&alignMode] {
                for (int i = 0; i < 4; ++i) {
                    if (ImGui::Selectable(aligns[i], alignMode == i)) {
                        alignMode = i;
                        Config::get().markDirty();
                    }
                }
            });

            if (hasUnits) {
                Theme::toggle("Show Units", key + ".units");
            }
            if (extra) {
                extra();
            }
        });
    };

    statusItem("Message", "status.message", [] {
        auto& msg = Config::get().refString("status.message.text", "Axis");
        if (ImGui::InputText("Message", &msg)) {
            Config::get().markDirty();
        }
    }, false);
    statusItem("Testmode", "status.testmode", nullptr, false);
    statusItem("Cheat Indicator", "status.cheat_indicator", [] {
        Theme::toggle("Hide when Legit", "status.cheat_indicator.hide_legit");
    }, false);
    statusItem("FPS Counter", "status.fps");
    statusItem("CPS Counter", "status.cps", [] {
        Theme::toggle("Show max", "status.cps.max");
        Theme::toggle("Show total", "status.cps.total");
    });
    statusItem("Best Run", "status.best_run", [] {
        Theme::toggle("Accurate Percentage", "status.best_run.accurate");
        Theme::toggle("Only from Current %", "status.best_run.only_current");
    });
    statusItem("Noclip Accuracy", "status.noclip_accuracy", [] {
        Theme::toggle("Only in Noclip", "status.noclip_accuracy.noclip_only");
        Theme::toggle("Show prefix", "status.noclip_accuracy.prefix");
    });
    statusItem("Noclip Deaths", "status.noclip_deaths", [] {
        Theme::toggle("Only in Noclip", "status.noclip_deaths.noclip_only");
    });
    statusItem("Attempts", "status.attempts");
    statusItem("Jumps", "status.jumps");
    statusItem("Percentage", "status.percentage");
    statusItem("Level Time", "status.level_time");
    statusItem("Session Time", "status.session_time", nullptr, false);
    statusItem("Clock", "status.clock", [] {
        Theme::toggle("12-hour", "status.clock.twelve_hour");
    }, false);
    statusItem("Frame Counter", "status.frame");
    statusItem("Position", "status.position", nullptr, false);
    statusItem("Velocity", "status.velocity", nullptr, false);
    statusItem("Dead", "status.dead", nullptr, false);
    statusItem("Replay State", "status.replay_state", nullptr, false);
}

// ============================================================================
// 9. Universal Window
// ============================================================================
void Menu::drawUniversalWindow() {
    Theme::toggle("Allow Low Volume", "universal.allow_low_volume", "UNIVERSAL/HACK_ALLOW_LOW_VOLUME");
    Theme::toggle("Compact Lists", "universal.compact_lists", "UNIVERSAL/HACK_COMPACT_LISTS");
    Theme::toggleWithColor("Custom Background", "universal.custom_bg", "universal.custom_bg.color", "UNIVERSAL/CUSTOM_BG/HACK_CUSTOM_BG");
    Theme::toggle("Fast Chests", "universal.fast_chests", "UNIVERSAL/HACK_FAST_CHESTS");
    Theme::toggle("Lock Cursor", "universal.lock_cursor", "UNIVERSAL/HACK_LOCK_CURSOR");
    Theme::toggle("Main Menu Play", "universal.main_menu_play", "UNIVERSAL/HACK_MAIN_MENU_PLAY");
    Theme::toggle("No Music Fade Out", "universal.no_music_fade_out", "UNIVERSAL/HACK_NO_AUDIO_FADE_OUT");
    Theme::toggle("No Transition", "universal.no_transition", "UNIVERSAL/HACK_NO_TRANSITION");
    Theme::toggleWithPopup("Pitch Shifter", "universal.pitch_shifter", "UNIVERSAL/PITCH_SHIFTER/HACK_PITCH_SHIFTER", [] {
        Theme::spinnerFloat("##ps_semi", "Semitones", "", "universal.pitch_shifter.semitones", 0.5f, -12.0f, 12.0f, "%.1f");
    });
    if (Theme::toggleWithPopup("Thread Priority", "universal.thread_priority", "UNIVERSAL/THREAD_PRIORITY/HACK_THREAD_PRIORITY", [] {
        static const char* prios[] = {"Lowest", "Low", "Normal", "High", "Highest"};
        int& p = Config::get().refInt("universal.thread_priority.level", 2);
        for (int i = 0; i < 5; ++i) {
            if (ImGui::RadioButton(prios[i], p == i)) {
                p = i;
                Config::get().markDirty();
                hacks::applyThreadPriority();
            }
        }
    })) {
        hacks::applyThreadPriority();
    }
    Theme::toggleWithPopup("Transition Customiser", "universal.transition_customiser", "UNIVERSAL/TRANSITION_CUSTOMISER/HACK_TRANSITION_CUSTOMISER", [] {
        Theme::spinnerFloat("##tc_dur", "Duration", "s", "universal.transition_customiser.duration", 0.05f, 0.0f, 5.0f, "%.2f");
    });
    Theme::toggle("Transparent Lists", "universal.transparent_lists", "UNIVERSAL/HACK_TRANSPARENT_LISTS");
}

// ============================================================================
// 10. Cheat Safety Window
// ============================================================================
void Menu::drawCheatSafetyWindow() {
    static const char* rules[] = {"Axis", "Demon List", "Leaderboards", "None"};
    int rIdx = std::clamp(Config::get().getInt("cheat_safety.ruleset", 0), 0, 3);
    std::string ruleLabel = fmt::format("Ruleset: {}", rules[rIdx]);
    Theme::submenuPopup(ruleLabel.c_str(), "cs_ruleset", [] {
        int& r = Config::get().refInt("cheat_safety.ruleset", 0);
        for (int i = 0; i < 4; ++i) {
            if (ImGui::RadioButton(rules[i], r == i)) { r = i; Config::get().markDirty(); }
        }
    });

    if (Theme::actionButton("Disable Cheats", "CHEAT_SAFETY/DISABLE_CHEATS")) {
        Config::get().disableAllFlaggedCheats();
    }

    Theme::toggle("Auto Safe Mode", "cheat_safety.auto_safe_mode", "CHEAT_SAFETY/HACK_AUTO_SAFE_MODE");
    Theme::toggle("Safe Mode", "cheat_safety.safe_mode", "CHEAT_SAFETY/HACK_SAFE_MODE");
    Theme::toggle("Safe Mode Popup", "cheat_safety.safe_mode_popup", "CHEAT_SAFETY/HACK_SAFE_MODE_POPUP");
}

// ============================================================================
// 11. Interface Window
// ============================================================================
void Menu::drawInterfaceWindow() {
    Theme::toggle("Hide Endscreen Cheats", "interface.hide_endscreen_cheats", "INTERFACE/HACK_HIDE_ENDSCREEN_CHEATS");
    Theme::toggle("Hide Endscreen Extras", "interface.hide_endscreen_extras", "INTERFACE/HACK_HIDE_ENDSCREEN_EXTRAS");
    Theme::toggle("Hide Menu Snow", "interface.hide_menu_snow", "INTERFACE/HACK_HIDE_MENU_SNOW");
    Theme::toggle("Hide Iconic on Pause", "interface.hide_pause_iconic", "INTERFACE/HACK_HIDE_PAUSE_ICONIC");
    Theme::toggle("Hide RobsVault Shortcut", "interface.hide_robsvault", "INTERFACE/HACK_HIDE_ROBSVAULT");
}

// ============================================================================
// 12. Display Window
// ============================================================================
void Menu::drawDisplayWindow() {
    Theme::spinnerToggleInt(
        "", " FPS", "display.fps", 10, 30, 3600,
        "Unlock FPS", "display.unlock_fps", "DISPLAY/FPS/HACK_FPS"
    );
    Theme::spinnerToggleInt(
        "", " Hz", "display.tps", 10, 60, 3600,
        "Physics TPS", "display.physics_tps", "DISPLAY/PHYSICS_BYPASS/HACK_PHYSICS_BYPASS"
    );
    Theme::toggle("Vertical Sync", "display.vsync", "DISPLAY/HACK_VSYNC");
    Theme::splitToggles(
        "Lock Delta", "display.lock_delta", "DISPLAY/DELTA/HACK_LOCK_DELTA",
        "Real Time", "display.real_time", "DISPLAY/DELTA/HACK_REAL_TIME"
    );

    // Fullscreen toggle + Borderless/Exclusive mode selector (50/50 split)
    float totalW = ImGui::GetContentRegionAvail().x;
    float halfW = (totalW - 2.0f) * 0.5f;
    if (Theme::toggle("Fullscreen", "display.fullscreen", "DISPLAY/FULLSCREEN/HACK_FULLSCREEN", halfW)) {
        hacks::applyDisplayFullscreen();
    }
    ImGui::SameLine(0.0f, 2.0f);
    static const char* fsModes[] = {"Exclusive", "Borderless"};
    int fsIdx = std::clamp(Config::get().getInt("display.fullscreen_mode", 1), 0, 1);
    Theme::submenuPopup(fsModes[fsIdx], "display_fs_mode", [] {
        int& m = Config::get().refInt("display.fullscreen_mode", 1);
        for (int i = 0; i < 2; ++i) {
            if (ImGui::RadioButton(fsModes[i], m == i)) {
                m = i;
                Config::get().markDirty();
                hacks::applyDisplayFullscreen();
            }
        }
    }, "", halfW);
}

// ============================================================================
// 13. Keybinds Window
// ============================================================================
void Menu::drawKeybindsWindow() {
    if (Theme::keybindBox("Choose Keybind", "keybinds.chosen_key")) {
        int k = Config::get().getInt("keybinds.chosen_key", 0);
        KeybindManager::get().setPendingKey(static_cast<cocos2d::enumKeyCodes>(k));
    }

    auto curMode = KeybindManager::get().getBindMode();
    if (Theme::radioDotRow("Choose Hack to Set", curMode == axis::core::BindMode::SetHack)) {
        KeybindManager::get().setBindMode(
            curMode == axis::core::BindMode::SetHack ? axis::core::BindMode::None : axis::core::BindMode::SetHack
        );
    }

    Theme::submenuPopup("View Keybinds", "kb_view", [] {
        auto const& binds = KeybindManager::get().getAllKeybinds();
        if (binds.empty()) {
            ImGui::TextDisabled("No active keybinds");
        } else {
            std::string toRemove;
            for (auto const& [id, b] : binds) {
                ImGui::Text("%s: %s", b.displayName.c_str(), KeybindManager::keyToString(b.key).c_str());
                ImGui::SameLine();
                if (ImGui::SmallButton(fmt::format("X##{}", id).c_str())) {
                    toRemove = id;
                }
            }
            if (!toRemove.empty()) {
                KeybindManager::get().removeKeybind(toRemove);
            }
        }
    });

    if (Theme::radioDotRow("Remove Keybinds", curMode == axis::core::BindMode::RemoveHack)) {
        KeybindManager::get().setBindMode(
            curMode == axis::core::BindMode::RemoveHack ? axis::core::BindMode::None : axis::core::BindMode::RemoveHack
        );
    }

    Theme::toggle("Disable in Editor", "keybinds.disable_in_editor", "KEYBINDS/HACK_DISABLE_IN_EDITOR");
}

// ============================================================================
// 14. Utility Window
// ============================================================================
void Menu::drawUtilityWindow() {
    float totalW = ImGui::GetContentRegionAvail().x;
    float halfW = (totalW - 2.0f) * 0.5f;
    float quarterW = (totalW - 6.0f) * 0.25f;

    // Row 1: P1 Click | P2 Click
    Theme::keybindBox("P1 Click", "utility.p1_click", halfW);
    ImGui::SameLine(0.0f, 2.0f);
    Theme::keybindBox("P2 Click", "utility.p2_click", halfW);

    // Row 2: Left | Right | Left | Right
    Theme::keybindBox("Left", "utility.p1_left", quarterW);
    ImGui::SameLine(0.0f, 2.0f);
    Theme::keybindBox("Right", "utility.p1_right", quarterW);
    ImGui::SameLine(0.0f, 2.0f);
    Theme::keybindBox("Left", "utility.p2_left", quarterW);
    ImGui::SameLine(0.0f, 2.0f);
    Theme::keybindBox("Right", "utility.p2_right", quarterW);

    // Row 3..6: Uncomplete Level, Restart Level, Practice Mode, Settings
    if (Theme::actionButton("Uncomplete Level", "UTILITY/UNCOMPLETE_LEVEL")) {
        hacks::uncompleteCurrentLevel();
    }
    if (Theme::actionButton("Restart Level", "UTILITY/RESTART_LEVEL")) {
        hacks::restartCurrentLevel();
    }
    if (Theme::actionButton("Practice Mode", "UTILITY/PRACTICE_MODE")) {
        hacks::togglePracticeMode();
    }
    if (Theme::actionButton("Settings", "UTILITY/SETTINGS")) {
        hacks::openGameSettings();
    }

    // Row 7: Resources | AppData
    Theme::splitButtons(
        "Resources", [] { hacks::openResourcesFolder(); }, "UTILITY/FOLDERS/RESOURCES",
        "AppData", [] { hacks::openAppDataFolder(); }, "UTILITY/FOLDERS/APPDATA"
    );

    // Row 8: Toggle DevTools
    if (Theme::actionButton("Toggle DevTools", "UTILITY/DEV_TOOLS")) {
        hacks::toggleDevTools();
    }

    // Row 9: Crash Game
    if (Theme::actionButton("Crash Game", "UTILITY/CRASH")) {
        m_crashConfirmStep = 1;
        ImGui::OpenPopup("##crash_confirm");
    }

    if (ImGui::BeginPopup("##crash_confirm")) {
        static const char* crashMsgs[] = {
            "",
            "Are you sure you want to crash Geometry Dash? Unsaved data will be lost",
            "You want to CRASH the game. CONFIRM?",
            "CRASH GAME?"
        };
        int step = std::clamp(m_crashConfirmStep, 1, 3);
        ImGui::TextWrapped("%s", crashMsgs[step]);
        if (Theme::actionButton("Yes")) {
            if (m_crashConfirmStep < 3) {
                m_crashConfirmStep++;
            } else {
                std::abort();
            }
        }
        if (Theme::actionButton("Cancel")) {
            m_crashConfirmStep = 0;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

// ============================================================================
// 15. Replay Window
// ============================================================================
void Menu::drawReplayWindow() {
    int& state = Config::get().refInt("replay.state", 0);
    Theme::splitRadioDots(
        "Record", state == 1, [&state] { state = (state == 1) ? 0 : 1; Config::get().markDirty(); },
        "Play",   state == 2, [&state] { state = (state == 2) ? 0 : 2; Config::get().markDirty(); }
    );

    auto& fname = Config::get().refString("replay.filename", "");
    ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x);
    if (ImGui::InputTextWithHint("##rep_fn", "Filename", &fname)) {
        Config::get().markDirty();
    }
    ImGui::PopItemWidth();

    Theme::submenuPopup("Load Saved", "rep_load", [] {
        auto files = hacks::listReplays();
        if (files.empty()) {
            ImGui::TextDisabled("No saved macros");
        } else {
            for (auto const& f : files) {
                if (ImGui::Selectable(f.c_str(), Config::get().getString("replay.filename", "") == f)) {
                    Config::get().setString("replay.filename", f);
                    hacks::loadReplay(f);
                    Config::get().markDirty();
                }
            }
        }
    });

    Theme::splitToggleButton("Auto-save", "replay.auto_save", "Save", [] {
        hacks::saveCurrentReplay(true);
    });
    Theme::toggle("Ignore Inputs", "replay.block_inputs");
    Theme::splitButtons(
        "Continue", [] { hacks::continueSavedReplay(); }, "",
        "Clear",    [] { hacks::clearCurrentReplay(); }, ""
    );
    Theme::splitButtons(
        "Delete",   [] { hacks::deleteCurrentReplay(); }, "",
        "Folder",   [] { hacks::openReplaysFolder(); }, ""
    );
    if (Theme::actionButton("Detect Macros", "Scan Geometry Dash & Geode folders and choose which macro to import")) {
        m_detectedMacros = hacks::detectAllGameMacros();
        m_detectSearch.clear();
        m_openDetectPopup = true;
    }
    Theme::splitButtons(
        "Macro Studio", [this] {
            toggle();
            MobileUI::get().openXdBotPopup();
        }, "",
        "Showcases", [this] {
            toggle();
            MobileUI::get().openPlaybackPopup();
        }, ""
    );
}

void Menu::drawDetectMacrosPopup(float effectiveScale) {
    if (m_openDetectPopup) {
        ImGui::OpenPopup("Detected Macros##detect_macros_popup");
        m_openDetectPopup = false;
    }

    auto& io = ImGui::GetIO();
    ImVec2 center(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f);
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    float modalW = std::clamp(580.0f * effectiveScale, 360.0f, std::max(380.0f, io.DisplaySize.x * 0.88f));
    float modalH = std::clamp(440.0f * effectiveScale, 280.0f, std::max(300.0f, io.DisplaySize.y * 0.82f));
    ImGui::SetNextWindowSize(ImVec2(modalW, modalH), ImGuiCond_Appearing);

    auto cTitle = Config::get().getColor("home.theme.title_accent", {0.796f, 0.651f, 0.969f, 1.0f});
    ImGui::PushStyleColor(ImGuiCol_TitleBgActive, ImVec4(cTitle[0] * 0.85f, cTitle[1] * 0.85f, cTitle[2] * 0.85f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4(0.09f, 0.09f, 0.13f, 0.98f));

    bool open = true;
    if (ImGui::BeginPopupModal("Detected Macros##detect_macros_popup", &open, ImGuiWindowFlags_NoSavedSettings)) {
        float refreshW = 78.0f * effectiveScale;
        float searchW = std::max(120.0f, ImGui::GetContentRegionAvail().x - refreshW - ImGui::GetStyle().ItemSpacing.x);
        ImGui::PushItemWidth(searchW);
        ImGui::InputTextWithHint("##detect_search", "Filter by macro name, bot, or level...", &m_detectSearch);
        ImGui::PopItemWidth();
        ImGui::SameLine();
        if (ImGui::Button("Refresh", ImVec2(refreshW, 0.0f))) {
            m_detectedMacros = hacks::detectAllGameMacros();
        }

        ImGui::TextDisabled("Select a macro to import into Axis. (Closed-source XDBot .cml must be exported as .gdr/.gdr2 in XDBot.)");
        ImGui::Separator();

        auto icContains = [](std::string const& hay, std::string const& needle) -> bool {
            if (needle.empty()) return true;
            auto it = std::search(
                hay.begin(), hay.end(),
                needle.begin(), needle.end(),
                [](unsigned char a, unsigned char b) {
                    return std::tolower(a) == std::tolower(b);
                }
            );
            return it != hay.end();
        };

        float footerH = ImGui::GetFrameHeightWithSpacing() + 8.0f * effectiveScale;
        if (ImGui::BeginChild("##detect_list", ImVec2(0.0f, -footerH), ImGuiChildFlags_None, ImGuiWindowFlags_None)) {
            int shown = 0;
            for (size_t i = 0; i < m_detectedMacros.size(); ++i) {
                auto const& entry = m_detectedMacros[i];
                if (!m_detectSearch.empty() &&
                    !icContains(entry.displayName, m_detectSearch) &&
                    !icContains(entry.botTag, m_detectSearch) &&
                    !icContains(entry.levelName, m_detectSearch) &&
                    !icContains(entry.fileName, m_detectSearch)) {
                    continue;
                }
                shown++;
                ImGui::PushID(static_cast<int>(i));

                float btnW = 104.0f * effectiveScale;
                float rowAvail = ImGui::GetContentRegionAvail().x;
                float textMaxW = std::max(100.0f, rowAvail - btnW - 12.0f * effectiveScale);

                std::string badges;
                if (entry.isAutosave) badges += " [Autosave]";
                if (entry.alreadyImported) badges += " [In Library]";

                ImGui::BeginGroup();
                ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + textMaxW);
                ImGui::TextColored(ImVec4(cTitle[0], cTitle[1], cTitle[2], 1.0f), "[%s]", entry.botTag.c_str());
                ImGui::SameLine();
                ImGui::TextUnformatted((entry.displayName + badges).c_str());

                std::string sub = fmt::format("{} inputs", entry.inputCount);
                if (!entry.levelName.empty()) {
                    sub += fmt::format("  |  {}", entry.levelName);
                }
                if (!entry.fileName.empty() && entry.fileName != entry.displayName) {
                    sub += fmt::format("  |  {}", entry.fileName);
                }
                ImGui::TextDisabled("%s", sub.c_str());
                ImGui::PopTextWrapPos();
                ImGui::EndGroup();

                ImGui::SameLine(std::max(0.0f, rowAvail - btnW));
                const char* btnLabel = entry.alreadyImported ? "Load / Re-import" : "Import & Load";
                if (ImGui::Button(btnLabel, ImVec2(btnW, 30.0f * effectiveScale))) {
                    if (hacks::importDetectedMacro(entry, "", true, true)) {
                        m_detectedMacros = hacks::detectAllGameMacros();
                    }
                }
                if (ImGui::IsItemHovered() && !entry.filePath.empty()) {
                    ImGui::SetTooltip("%s", entry.filePath.c_str());
                }

                ImGui::Separator();
                ImGui::PopID();
            }

            if (m_detectedMacros.empty()) {
                ImGui::Spacing();
                ImGui::TextDisabled("No external macros found in Geometry Dash / Geode folders.");
                ImGui::TextDisabled("Supported: .gdr, .gdr2, .gdr.json, .slc, .pf, .mhr, .echo, .ybot, .txt");
            } else if (shown == 0) {
                ImGui::Spacing();
                ImGui::TextDisabled("No macros match the current filter.");
            }
        }
        ImGui::EndChild();

        ImGui::Separator();
        ImGui::TextDisabled("Found %zu macro(s)", m_detectedMacros.size());
        float closeW = 86.0f * effectiveScale;
        ImGui::SameLine(std::max(0.0f, ImGui::GetContentRegionAvail().x - closeW + ImGui::GetCursorPosX()));
        if (ImGui::Button("Close", ImVec2(closeW, 0.0f))) {
            ImGui::CloseCurrentPopup();
        }

        ImGui::EndPopup();
    }

    ImGui::PopStyleColor(2);
}

// ============================================================================
// 16. Favorites Window (Right-click any toggle to pin/unpin)
// ============================================================================
void Menu::drawFavoritesWindow() {
    auto favs = Config::get().getFavorites(); // copy so unpinning inside loop is safe
    if (favs.empty()) {
        ImGui::TextDisabled("Right-click any hack");
        ImGui::TextDisabled("to save it here.");
        return;
    }
    for (auto const& fav : favs) {
        Theme::toggle(fav.label.c_str(), fav.key);
    }
}

} // namespace axis::ui
