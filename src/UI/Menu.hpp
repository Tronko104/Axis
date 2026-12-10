#pragma once

#include "../Hacks/Hacks.hpp"
#include <chrono>
#include <functional>
#include <imgui.h>
#include <string>
#include <utility>
#include <vector>

namespace axis::ui {

class Menu {
public:
    enum class Section : int {
        Home = 0,
        Gameplay,
        Speedhack,
        Bot,
        Cosmetic,
        Creator,
        Bypass,
        Interface,
        Keybinds,
        Count
    };

    static Menu& get();

    void init();
    void draw();
    void toggle();

    bool isOpen() const { return m_isOpen; }
    bool isAnimating() const { return m_animProgress > 0.001f; }
    float getOpenProgress() const { return m_animProgress; }
    void requestFocusSearch() { m_focusSearchNextFrame = true; }
    void sortInterface();

    static bool isDarkText();

    // Panel draw functions (used in category sections, search results, and settings)
    void drawAxisWindow();
    void drawScreenshotWindow();
    void drawBypassWindow();
    void drawSpeedhackWindow();
    void drawLevelWindow();
    void drawUniversalWindow();
    void drawCosmeticWindow();
    void drawFavoritesWindow();
    void drawCheatSafetyWindow();
    void drawCreatorWindow();
    void drawInterfaceWindow();
    void drawDisplayWindow();
    void drawStatusWindow();
    void drawReplayWindow();
    void drawBotWindow();
    void drawKeybindsWindow();
    void drawUtilityWindow();
    void drawDetectMacrosPopup(float effectiveScale);

private:
    Menu() = default;

    void drawShell(ImVec2 displaySize, float scale, float alpha);
    void drawSidebar(float sideW, float shellH, float scale, float alpha);
    void drawTopBar(float contentW, float scale, float alpha);
    void drawBottomBar(float contentW, float scale, float alpha);
    void drawAndroidSidebar(float sideW, float shellH, float scale, float alpha);
    void drawAndroidTopBar(float contentW, float scale, float alpha);
    void drawAndroidBottomBar(float contentW, float scale, float alpha);
    void drawSectionBody(float contentW, float contentH, float scale, float alpha);
    void drawSettingsWindow(float scale);
    void drawThemeQuickPopup(float scale);
    void drawSheet(ImVec2 shellPos, ImVec2 shellSize, float scale, float alpha);
    void drawSearchSheet(float width, float scale);
    void drawThemeSheet(float width, float scale);
    void drawProfilesSheet(float width, float scale);
    void drawActiveSheet(float width, float scale);
    void openSheet(int kind);
    void closeSheet();
    void drawPanelCard(const char* id, const char* title, int icon, float width,
                       const std::function<void()>& drawFn);
    void drawPanelByIndex(int panelIndex);
    bool probePanelMatches(int panelIndex);

    bool m_initialized = false;
    bool m_isOpen = false;
    bool m_justToggled = false;
    bool m_showSettings = false;
    bool m_focusSearchNextFrame = false;
    bool m_clearSearchInput = false;
    std::chrono::steady_clock::time_point m_lastToggleTime{};
    float m_animProgress = 0.0f;
    int m_crashConfirmStep = 0;
    Section m_section = Section::Home;

    bool m_openDetectPopup = false;
    int m_sheet = 0;       // 0 none, 1 search, 2 theme, 3 profiles, 4 active
    int m_sheetNext = 0;
    float m_sheetAnim = 0.0f;
    bool m_sheetJustOpened = false;
    float m_contentAnim = 1.0f;
    std::string m_searchQuery;
    std::string m_detectSearch;
    std::vector<axis::hacks::DetectedMacroEntry> m_detectedMacros;

    ImFont* m_font = nullptr;
    ImFont* m_watermarkFont = nullptr;
    std::vector<std::pair<float, ImFont*>> m_sizedFonts;
};

} // namespace axis::ui
