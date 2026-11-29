#pragma once

#include "../Hacks/Hacks.hpp"
#include <imgui.h>
#include <chrono>
#include <cstddef>
#include <functional>
#include <string>
#include <vector>

namespace axis::ui {

struct MoveAction {
    size_t windowIndex = 0;
    ImVec2 start{0.0f, 0.0f};
    ImVec2 end{0.0f, 0.0f};
    ImVec2 delta{0.0f, 0.0f};
    double duration = 0.25;
    double totalTime = 0.0;

    ImVec2 evaluate(double dt);
    bool isFinished() const;
    double getProgress() const;
};

struct AxisWindow {
    std::string title;
    int column = 0;
    int orderInColumn = 0;
    ImVec2 pos{0.0f, 0.0f};
    ImVec2 drawPos{0.0f, 0.0f};
    ImVec2 size{180.0f, 100.0f};
    bool collapsed = false;
    bool scrollable = false;
    std::function<void()> drawContent;
};

class Menu {
public:
    static Menu& get();

    void init();
    void draw();
    void toggle();
    bool isOpen() const { return m_isOpen; }
    void sortInterface();

private:
    Menu() = default;
    void setupWindows();
    void updateWindowLayout(ImVec2 displaySize, float effectiveScale);
    void triggerWindowAnimations(bool state, ImVec2 displaySize, float effectiveScale);
    static ImVec2 randomWindowPosition(const ImVec2& screenSize, const ImVec2& windowSize);

    // Window drawers for the 16 Axis desktop panels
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
    void drawDetectMacrosPopup(float effectiveScale);

    bool m_initialized = false;
    bool m_isOpen = false;
    bool m_justToggled = false;
    bool m_pendingToggleAnim = false;
    bool m_focusSearchNextFrame = false;
    bool m_clearSearchInput = false;
    bool m_hasMeasuredSizes = false;
    int m_sortFrames = 3;
    float m_animProgress = 0.0f;
    std::chrono::steady_clock::time_point m_lastToggleTime{};
    ImVec2 m_lastDisplaySize{0.0f, 0.0f};
    ImFont* m_font = nullptr;
    ImFont* m_watermarkFont = nullptr;
    std::vector<std::pair<float, ImFont*>> m_sizedFonts;
    std::vector<AxisWindow> m_windows;
    std::vector<MoveAction> m_actions;
    int m_crashConfirmStep = 0;

    bool m_openDetectPopup = false;
    std::string m_detectSearch;
    std::vector<axis::hacks::DetectedMacroEntry> m_detectedMacros;
};

} // namespace axis::ui
