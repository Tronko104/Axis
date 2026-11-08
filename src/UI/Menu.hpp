#pragma once

#include <imgui.h>
#include <functional>
#include <string>
#include <vector>

namespace axis::ui {

struct AxisWindow {
    std::string title;
    int column = 0;
    int orderInColumn = 0;
    ImVec2 pos{0.0f, 0.0f};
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

    // Window drawers matching the 15 windows in the screenshot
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

    bool m_initialized = false;
    bool m_isOpen = false;
    bool m_justToggled = false;
    int m_sortFrames = 3;
    float m_animProgress = 0.0f;
    ImFont* m_font = nullptr;
    ImFont* m_watermarkFont = nullptr;
    std::vector<std::pair<float, ImFont*>> m_sizedFonts;
    std::vector<AxisWindow> m_windows;
    int m_crashConfirmStep = 0;
};

} // namespace axis::ui
