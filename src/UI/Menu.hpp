#pragma once

#include "MobileUI.hpp"

#include <imgui.h>
#include <chrono>
#include <cstddef>
#include <string>
#include <vector>

namespace axis::ui {

class Menu {
public:
    static Menu& get();

    void init();
    void draw();
    void toggle();
    bool isOpen() const { return m_isOpen; }
    void sortInterface();

    // Section shown in the dashboard sidebar.
    enum class Section : int {
        Home = 0,
        Gameplay,
        Speedhack,
        Cosmetic,
        Creator,
        Bypass,
        Interface,
        Keybinds,
        Count
    };

private:
    Menu() = default;

    // ---- Dashboard shell -------------------------------------------------
    void drawShell(ImVec2 displaySize, float scale, float alpha);
    void drawSidebar(float width, float height, float scale, float alpha);
    void drawTopBar(float width, float scale, float alpha);
    void drawBottomBar(float width, float scale, float alpha);
    void drawSectionBody(float width, float height, float scale, float alpha);
    void drawSettingsWindow(float scale);

    // One card wrapping an existing panel, drawn inside its own column.
    void drawPanelCard(int panelIndex, const char* id, const char* title, float width, float scale, float alpha);
    void drawPanelByIndex(int panelIndex);

    // ---- Panel drawers ---------------------------------------------------
    void drawAxisWindow();
    void drawScreenshotWindow();
    void drawBypassWindow();
    void drawSpeedhackWindow();
    void drawCreatorWindow();
    void drawCosmeticWindow();
    void drawLevelWindow();
    void drawStatusWindow();
    void drawUniversalWindow();
    void drawCheatSafetyWindow();
    void drawInterfaceWindow();
    void drawDisplayWindow();
    void drawKeybindsWindow();
    void drawUtilityWindow();
    void drawReplayWindow();
    void drawFavoritesWindow();

    bool m_initialized = false;
    bool m_isOpen = false;
    bool m_justToggled = false;
    bool m_focusSearchNextFrame = false;
    bool m_clearSearchInput = false;
    bool m_showSettings = false;
    Section m_section = Section::Home;
    float m_animProgress = 0.0f;
    std::chrono::steady_clock::time_point m_lastToggleTime{};
    ImVec2 m_lastDisplaySize{0.0f, 0.0f};
    ImFont* m_font = nullptr;
    ImFont* m_watermarkFont = nullptr;
    std::vector<std::pair<float, ImFont*>> m_sizedFonts;
    int m_crashConfirmStep = 0;
};

} // namespace axis::ui
