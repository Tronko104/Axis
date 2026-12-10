#pragma once

#include <imgui.h>
#include <functional>
#include <string>

namespace axis::ui {

class Theme {
public:
    static void applyStyle(float scale);

    // Used by MenuSections global search probe to discover matching panels with 0 ImGui side effects
    static void setSearchProbe(bool enabled);
    static bool isSearchProbing();
    static int probeMatchCount();

    static bool isSearchMatch(const std::string& label, std::string& outQuery);
    static void drawTooltip(const std::string& tipText);

    // Core Axis ImGui widgets (Dashboard / HTML Mockup styled)
    static bool toggle(const char* label, const std::string& configKey, const std::string& tipKey = "", float width = 0.0f);

    // Compact label + optional subtitle + spring switch (search sheet rows).
    static bool compactToggle(const char* label, const std::string& configKey, const std::string& subtitle = "");

    static bool toggleWithPopup(
        const char* label,
        const std::string& configKey,
        const std::string& tipKey,
        const std::function<void()>& popupContent
    );

    static void submenuPopup(
        const char* label,
        const char* popupId,
        const std::function<void()>& popupContent,
        const std::string& tipKey = "",
        float width = 0.0f
    );

    static void drawCornerArrow(ImVec2 minPt, ImVec2 maxPt, float scale);

    static bool toggleWithColor(
        const char* label,
        const std::string& configKey,
        const std::string& colorKey,
        const std::string& tipKey = ""
    );

    // Colour-only row for modes where the layer is always part of the mode.
    // Choosing a colour also raises configKey, so an old build cannot leave a dead swatch.
    static bool colorRow(
        const char* label,
        const std::string& configKey,
        const std::string& colorKey,
        const std::string& tipKey = ""
    );

    static bool actionButton(const char* label, const std::string& tipKey = "", float width = 0.0f);

    static bool spinnerFloat(
        const char* id,
        const char* prefix,
        const char* suffix,
        const std::string& floatKey,
        float step,
        float minVal,
        float maxVal,
        const char* numberFmt = "%.1f",
        float width = 0.0f
    );

    static bool spinnerInt(
        const char* id,
        const char* prefix,
        const char* suffix,
        const std::string& intKey,
        int step,
        int minVal,
        int maxVal,
        float width = 0.0f
    );

    static void spinnerToggleFloat(
        const char* prefix,
        const char* suffix,
        const std::string& floatKey,
        float step,
        float minVal,
        float maxVal,
        const char* numberFmt,
        const char* toggleLabel,
        const std::string& boolKey,
        const std::string& tipKey = ""
    );

    static void spinnerToggleInt(
        const char* prefix,
        const char* suffix,
        const std::string& intKey,
        int step,
        int minVal,
        int maxVal,
        const char* toggleLabel,
        const std::string& boolKey,
        const std::string& tipKey = ""
    );

    static void splitToggles(
        const char* label1, const std::string& key1, const std::string& tip1,
        const char* label2, const std::string& key2, const std::string& tip2
    );

    static void splitToggleButton(
        const char* toggleLabel, const std::string& toggleKey,
        const char* btnLabel, const std::function<void()>& onBtnClick
    );

    static void splitButtons(
        const char* label1, const std::function<void()>& onClick1, const std::string& tip1,
        const char* label2, const std::function<void()>& onClick2, const std::string& tip2
    );

    static bool radioDotRow(const char* label, bool active, float width = 0.0f);

    static void splitRadioDots(
        const char* label1, bool active1, const std::function<void()>& onClick1,
        const char* label2, bool active2, const std::function<void()>& onClick2
    );

    static bool keybindBox(const char* label, const std::string& keyConfigId, float width = 0.0f);
};

} // namespace axis::ui
