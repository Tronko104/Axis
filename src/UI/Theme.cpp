#include "Theme.hpp"
#include "../Core/Config.hpp"
#include "../Core/KeybindManager.hpp"
#include "../Core/Localisation.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <imgui_internal.h>

namespace axis::ui {

using axis::core::Config;
using axis::core::KeybindManager;
using axis::core::Localisation;

namespace {

ImVec4 getAccentColor() {
    auto c = Config::get().getColor("home.theme.accent", {0.796f, 0.651f, 0.969f, 1.0f});
    return ImVec4(c[0], c[1], c[2], c[3]);
}

ImVec4 getTitleAccentColor() {
    auto c = Config::get().getColor("home.theme.title_accent", {0.796f, 0.651f, 0.969f, 1.0f});
    return ImVec4(c[0], c[1], c[2], c[3]);
}

ImVec4 getWindowBgColor() {
    auto c = Config::get().getColor("home.theme.background", {0.118f, 0.118f, 0.180f, 1.0f});
    return ImVec4(c[0], c[1], c[2], c[3]);
}

ImVec4 getNormalTextColor() {
    if (Config::get().getBool("home.theme.dark_text", false)) {
        return ImVec4(0.12f, 0.12f, 0.16f, 1.0f);
    }
    return ImVec4(0.84f, 0.84f, 0.88f, 1.0f);
}

ImU32 toU32(ImVec4 c, float alphaMult = 1.0f) {
    c.w *= ImGui::GetStyle().Alpha * alphaMult;
    return ImGui::ColorConvertFloat4ToU32(c);
}

float getEffectiveScale() {
    auto& io = ImGui::GetIO();
    float userScale = Config::get().getFloat("home.scale", 1.0f);
    float rawResScale = (io.DisplaySize.x > 0.0f) ? (io.DisplaySize.x / 1920.0f) : 1.0f;
    return std::clamp(rawResScale * userScale, 0.45f, 2.5f);
}

bool containsCaseInsensitive(std::string_view haystack, std::string_view needle) {
    if (needle.empty()) return false;
    if (needle.size() > haystack.size()) return false;
    for (size_t i = 0; i <= haystack.size() - needle.size(); ++i) {
        bool ok = true;
        for (size_t j = 0; j < needle.size(); ++j) {
            if (std::tolower(static_cast<unsigned char>(haystack[i + j])) !=
                std::tolower(static_cast<unsigned char>(needle[j]))) {
                ok = false;
                break;
            }
        }
        if (ok) return true;
    }
    return false;
}

void drawActiveGradientAndBar(ImVec2 minPt, ImVec2 maxPt, bool active, float scale, bool drawRightBar = true) {
    auto* dl = ImGui::GetWindowDrawList();
    ImVec4 accent = getAccentColor();
    ImVec4 bg = getWindowBgColor();

    if (active) {
        // Active row gradient: subtle accent tint on left fading into stronger accent on right
        ImVec4 leftTint(
            bg.x * 0.94f + accent.x * 0.06f,
            bg.y * 0.94f + accent.y * 0.06f,
            bg.z * 0.94f + accent.z * 0.06f,
            1.0f
        );
        ImVec4 rightTint(
            bg.x * 0.70f + accent.x * 0.30f,
            bg.y * 0.70f + accent.y * 0.30f,
            bg.z * 0.70f + accent.z * 0.30f,
            1.0f
        );
        dl->AddRectFilledMultiColor(
            minPt, maxPt,
            toU32(leftTint), toU32(rightTint),
            toU32(rightTint), toU32(leftTint)
        );
    }

    if (drawRightBar) {
        ImVec4 barCol = active ? accent : ImVec4(0.24f, 0.24f, 0.30f, 0.75f);
        float barW = std::max(1.5f, 2.5f * scale);
        dl->AddRectFilled(
            ImVec2(maxPt.x - barW - 1.0f, minPt.y + 1.0f),
            ImVec2(maxPt.x - 1.0f, maxPt.y - 1.0f),
            toU32(barCol)
        );
    }

    if (active && Config::get().getBool("home.indicator_dot", false)) {
        dl->AddCircleFilled(
            ImVec2(maxPt.x - 8.0f * scale, (minPt.y + maxPt.y) * 0.5f),
            2.2f * scale,
            toU32(accent)
        );
    }
}

void drawCornerTriangle(ImVec2 minPt, ImVec2 maxPt, ImVec4 col, float scale) {
    float pad = std::max(1.5f, 2.8f * scale);
    float bottom = maxPt.y - pad;
    float top = minPt.y + pad + 1.5f * scale;
    float right = maxPt.x - pad;
    float side = std::max(3.5f * scale, bottom - top);
    float left = right - side;
    ImGui::GetWindowDrawList()->AddTriangleFilled(
        ImVec2(right, top),
        ImVec2(left, bottom),
        ImVec2(right, bottom),
        toU32(col)
    );
}

void drawVectorStar(ImDrawList* dl, ImVec2 center, float outerR, ImU32 col) {
    float innerR = outerR * 0.44f;
    ImVec2 pts[10];
    constexpr float kPi = 3.14159265358979323846f;
    for (int i = 0; i < 10; ++i) {
        float angle = -kPi * 0.5f + static_cast<float>(i) * (kPi / 5.0f);
        float r = (i % 2 == 0) ? outerR : innerR;
        pts[i] = ImVec2(center.x + std::cos(angle) * r, center.y + std::sin(angle) * r);
    }
    for (int i = 0; i < 10; ++i) {
        dl->AddTriangleFilled(center, pts[i], pts[(i + 1) % 10], col);
    }
}

ImVec2 computeClampedPopupPos(ImVec2 anchorRightTop, float scale) {
    auto displaySize = ImGui::GetIO().DisplaySize;
    float approxPopupW = 200.0f * scale;
    float x = anchorRightTop.x - 2.0f * scale;
    if (displaySize.x > 0.0f && x + approxPopupW > displaySize.x) {
        x = std::max(4.0f, displaySize.x - approxPopupW - 4.0f);
    }
    float y = anchorRightTop.y;
    if (displaySize.y > 0.0f && y > displaySize.y - 80.0f * scale) {
        y = std::max(4.0f, displaySize.y - 120.0f * scale);
    }
    return ImVec2(x, y);
}

} // namespace

void Theme::drawCornerArrow(ImVec2 minPt, ImVec2 maxPt, float scale) {
    drawCornerTriangle(minPt, maxPt, ImVec4(0.459f, 0.447f, 0.506f, 1.0f), scale);
}

void Theme::applyStyle(float scale) {
    auto& style = ImGui::GetStyle();
    style = ImGuiStyle();

    style.WindowPadding = ImVec2(3.0f, 3.0f);
    style.WindowRounding = 2.0f;
    style.WindowBorderSize = 1.0f;
    style.WindowMinSize = ImVec2(24.0f, 14.0f);
    style.WindowTitleAlign = ImVec2(0.5f, 0.5f);
    style.WindowMenuButtonPosition = ImGuiDir_Left;

    style.FramePadding = ImVec2(4.0f, 1.5f);
    style.FrameRounding = 1.5f;
    style.FrameBorderSize = 0.0f;

    style.PopupRounding = 2.0f;
    style.PopupBorderSize = 1.0f;

    style.ItemSpacing = ImVec2(2.0f, 1.0f);
    style.ItemInnerSpacing = ImVec2(3.0f, 1.5f);
    style.IndentSpacing = 12.0f;
    style.ScrollbarSize = 5.0f;
    style.ScrollbarRounding = 2.0f;
    style.GrabMinSize = 6.0f;
    style.GrabRounding = 1.5f;

    style.ScaleAllSizes(scale);

    ImVec4 accent = getAccentColor();
    ImVec4 titleAccent = getTitleAccentColor();
    ImVec4 winBg = getWindowBgColor();
    bool darkText = Config::get().getBool("home.theme.dark_text", false);

    auto& colors = style.Colors;
    colors[ImGuiCol_WindowBg] = winBg;
    colors[ImGuiCol_ChildBg] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
    colors[ImGuiCol_PopupBg] = ImVec4(winBg.x * 0.96f, winBg.y * 0.96f, winBg.z * 0.96f, 0.98f);
    colors[ImGuiCol_Border] = ImVec4(0.06f, 0.06f, 0.09f, 0.95f);
    colors[ImGuiCol_BorderShadow] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);

    colors[ImGuiCol_TitleBg] = titleAccent;
    colors[ImGuiCol_TitleBgActive] = titleAccent;
    colors[ImGuiCol_TitleBgCollapsed] = titleAccent;

    colors[ImGuiCol_Text] = darkText ? ImVec4(0.10f, 0.10f, 0.14f, 1.0f) : ImVec4(0.91f, 0.91f, 0.94f, 1.0f);
    colors[ImGuiCol_TextDisabled] = ImVec4(0.54f, 0.54f, 0.60f, 1.0f);

    colors[ImGuiCol_FrameBg] = ImVec4(winBg.x * 0.68f, winBg.y * 0.68f, winBg.z * 0.72f, 1.0f);
    colors[ImGuiCol_FrameBgHovered] = ImVec4(winBg.x * 0.85f + 0.03f, winBg.y * 0.85f + 0.03f, winBg.z * 0.88f + 0.04f, 1.0f);
    colors[ImGuiCol_FrameBgActive] = ImVec4(winBg.x * 0.95f + 0.05f, winBg.y * 0.95f + 0.05f, winBg.z * 0.98f + 0.06f, 1.0f);

    colors[ImGuiCol_Button] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
    colors[ImGuiCol_ButtonHovered] = ImVec4(1.0f, 1.0f, 1.0f, 0.07f);
    colors[ImGuiCol_ButtonActive] = ImVec4(accent.x, accent.y, accent.z, 0.18f);

    colors[ImGuiCol_Header] = accent;
    colors[ImGuiCol_HeaderHovered] = accent;
    colors[ImGuiCol_HeaderActive] = accent;
    colors[ImGuiCol_CheckMark] = accent;
    colors[ImGuiCol_SliderGrab] = accent;
    colors[ImGuiCol_SliderGrabActive] = accent;

    colors[ImGuiCol_ScrollbarBg] = ImVec4(winBg.x * 0.60f, winBg.y * 0.60f, winBg.z * 0.65f, 1.0f);
    colors[ImGuiCol_ScrollbarGrab] = ImVec4(accent.x * 0.55f, accent.y * 0.55f, accent.z * 0.55f, 0.85f);
    colors[ImGuiCol_ScrollbarGrabHovered] = accent;
    colors[ImGuiCol_ScrollbarGrabActive] = accent;
}

bool Theme::isSearchMatch(const std::string& label, std::string& outQuery) {
    outQuery = Config::get().getString("home.search", "");
    if (outQuery.empty()) return false;
    return containsCaseInsensitive(label, outQuery);
}

void Theme::drawTooltip(const std::string& tipKey) {
    if (tipKey.empty()) return;
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
        std::string text = Localisation::get().tip(tipKey);
        if (text.empty()) text = tipKey;
        if (!text.empty()) {
            ImGui::BeginTooltip();
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 22.0f);
            ImGui::TextUnformatted(text.c_str());
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
    }
}

bool Theme::toggle(const char* label, const std::string& configKey, const std::string& tipKey, float width) {
    float scale = getEffectiveScale();
    bool& value = Config::get().refBool(configKey, false);

    std::string query;
    bool matched = isSearchMatch(label, query);
    bool searching = !query.empty();

    float w = width > 0.0f ? width : ImGui::GetContentRegionAvail().x;
    ImVec2 curScreen = ImGui::GetCursorScreenPos();
    float h = ImGui::GetFrameHeight();

    // Pre-draw active gradient background so button text renders cleanly over it
    drawActiveGradientAndBar(curScreen, ImVec2(curScreen.x + w, curScreen.y + h), value, scale, true);

    ImVec4 accent = getAccentColor();
    ImVec4 textCol;
    if (searching) {
        if (matched) {
            textCol = value ? accent : (Config::get().getBool("home.theme.dark_text", false) ? getNormalTextColor() : ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
        } else {
            textCol = value ? ImVec4(accent.x, accent.y, accent.z, 0.42f) : ImVec4(0.42f, 0.42f, 0.48f, 0.45f);
        }
    } else {
        textCol = value ? accent : getNormalTextColor();
    }

    ImGui::PushStyleColor(ImGuiCol_Text, textCol);
    ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(0.0f, 0.5f));

    std::string btnId = fmt::format("{}##{}", label, configKey);
    bool clicked = ImGui::Button(btnId.c_str(), ImVec2(w, h));

    ImGui::PopStyleVar();
    ImGui::PopStyleColor();

    if (clicked) {
        if (!KeybindManager::get().handleHackClick(configKey, label)) {
            value = !value;
            Config::get().markAttemptCheated();
            Config::get().markDirty();
        }
    }
    if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
        Config::get().toggleFavorite(configKey, label);
    }
    if (Config::get().isFavorite(configKey)) {
        drawVectorStar(
            ImGui::GetWindowDrawList(),
            ImVec2(curScreen.x + w - 10.5f * scale, curScreen.y + h * 0.5f),
            3.6f * scale,
            toU32(ImVec4(1.0f, 0.84f, 0.28f, 0.95f))
        );
    }

    drawTooltip(tipKey);
    return clicked;
}

bool Theme::toggleWithPopup(
    const char* label,
    const std::string& configKey,
    const std::string& tipKey,
    const std::function<void()>& popupContent
) {
    float scale = getEffectiveScale();
    bool& value = Config::get().refBool(configKey, false);

    std::string query;
    bool matched = isSearchMatch(label, query);
    bool searching = !query.empty();

    float totalW = ImGui::GetContentRegionAvail().x;
    float arrowW = std::max(14.0f * scale, totalW * 0.11f);
    float btnW = totalW - arrowW;
    float h = ImGui::GetFrameHeight();

    ImVec2 curScreen = ImGui::GetCursorScreenPos();
    drawActiveGradientAndBar(curScreen, ImVec2(curScreen.x + totalW, curScreen.y + h), value, scale, true);

    ImVec4 accent = getAccentColor();
    ImVec4 textCol;
    if (searching) {
        if (matched) {
            textCol = value ? accent : (Config::get().getBool("home.theme.dark_text", false) ? getNormalTextColor() : ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
        } else {
            textCol = value ? ImVec4(accent.x, accent.y, accent.z, 0.42f) : ImVec4(0.42f, 0.42f, 0.48f, 0.45f);
        }
    } else {
        textCol = value ? accent : getNormalTextColor();
    }

    ImGui::PushStyleColor(ImGuiCol_Text, textCol);
    ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(0.0f, 0.5f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, ImGui::GetStyle().ItemSpacing.y));

    std::string btnId = fmt::format("{}##{}", label, configKey);
    bool clicked = ImGui::Button(btnId.c_str(), ImVec2(btnW, h));

    if (clicked) {
        if (!KeybindManager::get().handleHackClick(configKey, label)) {
            value = !value;
            Config::get().markAttemptCheated();
            Config::get().markDirty();
        }
    }
    if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
        Config::get().toggleFavorite(configKey, label);
    }
    if (Config::get().isFavorite(configKey)) {
        drawVectorStar(
            ImGui::GetWindowDrawList(),
            ImVec2(curScreen.x + btnW - 7.0f * scale, curScreen.y + h * 0.5f),
            3.6f * scale,
            toU32(ImVec4(1.0f, 0.84f, 0.28f, 0.95f))
        );
    }
    drawTooltip(tipKey);

    ImGui::SameLine(0.0f, 0.0f);
    std::string arrowId = fmt::format("##arrow_{}", configKey);
    bool openPopup = ImGui::Button(arrowId.c_str(), ImVec2(arrowW, h));

    ImVec2 arrowMin = ImGui::GetItemRectMin();
    ImVec2 arrowMax = ImGui::GetItemRectMax();
    ImVec4 triCol = value ? ImVec4(0.88f, 0.88f, 0.92f, 1.0f) : ImVec4(0.459f, 0.447f, 0.506f, 1.0f);
    drawCornerTriangle(arrowMin, arrowMax, triCol, scale);

    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();

    std::string popupName = fmt::format("##popup_{}", configKey);
    if (openPopup) {
        ImGui::OpenPopup(popupName.c_str());
        ImGui::SetNextWindowPos(computeClampedPopupPos(ImVec2(arrowMax.x, arrowMin.y), scale), ImGuiCond_Appearing);
    }

    ImGui::SetNextWindowSizeConstraints(ImVec2(175.0f * scale, 0.0f), ImVec2(330.0f * scale, 430.0f * scale));
    if (ImGui::BeginPopup(popupName.c_str())) {
        if (popupContent) popupContent();
        ImGui::EndPopup();
    }

    return clicked;
}

void Theme::submenuPopup(
    const char* label,
    const char* popupId,
    const std::function<void()>& popupContent,
    const std::string& tipKey,
    float width
) {
    float scale = getEffectiveScale();
    float totalW = width > 0.0f ? width : ImGui::GetContentRegionAvail().x;
    float h = ImGui::GetFrameHeight();

    std::string query;
    bool matched = isSearchMatch(label, query);
    bool searching = !query.empty();
    ImVec4 textCol = getNormalTextColor();
    if (searching) {
        textCol = matched ? (Config::get().getBool("home.theme.dark_text", false) ? getNormalTextColor() : ImVec4(1.0f, 1.0f, 1.0f, 1.0f))
                          : ImVec4(0.42f, 0.42f, 0.48f, 0.45f);
    }

    ImGui::PushStyleColor(ImGuiCol_Text, textCol);
    ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(0.0f, 0.5f));

    std::string btnId = fmt::format("{}##sub_{}", label, popupId);
    bool clicked = ImGui::Button(btnId.c_str(), ImVec2(totalW, h));

    ImVec2 itemMin = ImGui::GetItemRectMin();
    ImVec2 itemMax = ImGui::GetItemRectMax();
    drawCornerTriangle(ImVec2(itemMax.x - 14.0f * scale, itemMin.y), itemMax, ImVec4(0.459f, 0.447f, 0.506f, 1.0f), scale);

    ImGui::PopStyleVar();
    ImGui::PopStyleColor();

    drawTooltip(tipKey);

    std::string pName = fmt::format("##popup_sub_{}", popupId);
    if (clicked) {
        ImGui::OpenPopup(pName.c_str());
        ImGui::SetNextWindowPos(computeClampedPopupPos(ImVec2(itemMax.x, itemMin.y), scale), ImGuiCond_Appearing);
    }

    ImGui::SetNextWindowSizeConstraints(ImVec2(175.0f * scale, 0.0f), ImVec2(330.0f * scale, 430.0f * scale));
    if (ImGui::BeginPopup(pName.c_str())) {
        if (popupContent) popupContent();
        ImGui::EndPopup();
    }
}

bool Theme::toggleWithColor(
    const char* label,
    const std::string& configKey,
    const std::string& colorKey,
    const std::string& tipKey
) {
    float totalW = ImGui::GetContentRegionAvail().x;
    float h = ImGui::GetFrameHeight();
    float swatchW = h;
    float btnW = totalW - swatchW - 2.0f;

    bool clicked = toggle(label, configKey, tipKey, btnW);
    ImGui::SameLine(0.0f, 2.0f);

    auto& col = Config::get().refColor(colorKey, {1.0f, 1.0f, 1.0f, 1.0f});
    std::string pickerId = fmt::format("##col_{}", colorKey);
    if (ImGui::ColorEdit4(
        pickerId.c_str(),
        col.data(),
        ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel |
        ImGuiColorEditFlags_PickerHueBar | ImGuiColorEditFlags_AlphaBar |
        ImGuiColorEditFlags_DisplayHex | ImGuiColorEditFlags_DisplayHSV
    )) {
        Config::get().markDirty();
    }
    return clicked;
}

bool Theme::actionButton(const char* label, const std::string& tipKey, float width) {
    float scale = getEffectiveScale();
    float w = width > 0.0f ? width : ImGui::GetContentRegionAvail().x;
    float h = ImGui::GetFrameHeight();

    std::string query;
    bool matched = isSearchMatch(label, query);
    bool searching = !query.empty();
    ImVec4 textCol = getNormalTextColor();
    if (searching) {
        textCol = matched ? (Config::get().getBool("home.theme.dark_text", false) ? getNormalTextColor() : ImVec4(1.0f, 1.0f, 1.0f, 1.0f))
                          : ImVec4(0.42f, 0.42f, 0.48f, 0.45f);
    }

    ImGui::PushStyleColor(ImGuiCol_Text, textCol);
    ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(0.5f, 0.5f));

    bool clicked = ImGui::Button(label, ImVec2(w, h));

    ImVec2 minPt = ImGui::GetItemRectMin();
    ImVec2 maxPt = ImGui::GetItemRectMax();
    auto* dl = ImGui::GetWindowDrawList();
    ImU32 lineCol = toU32(ImVec4(0.26f, 0.26f, 0.34f, 0.85f));
    dl->AddLine(ImVec2(minPt.x + 1.0f, minPt.y + 1.0f), ImVec2(minPt.x + 1.0f, maxPt.y - 1.0f), lineCol, std::max(1.0f, 1.4f * scale));
    dl->AddLine(ImVec2(maxPt.x - 1.5f, minPt.y + 1.0f), ImVec2(maxPt.x - 1.5f, maxPt.y - 1.0f), lineCol, std::max(1.0f, 1.4f * scale));

    ImGui::PopStyleVar();
    ImGui::PopStyleColor();

    drawTooltip(tipKey);
    return clicked;
}

bool Theme::spinnerFloat(
    const char* id,
    const char* prefix,
    const char* suffix,
    const std::string& floatKey,
    float step,
    float minVal,
    float maxVal,
    const char* /*numberFmt*/,
    float width
) {
    float w = width > 0.0f ? width : ImGui::GetContentRegionAvail().x;
    float& val = Config::get().refFloat(floatKey, 1.0f);

    // Clean Axis float formatting: 1.0 -> %.0f ("1"), 0.4 -> %.1f ("0.4"), 0.45 -> %.2f ("0.45")
    const char* cleanFmt = "%.2f";
    if (std::abs(val - std::round(val)) < 0.001f) {
        cleanFmt = "%.0f";
    } else if (std::abs(val * 10.0f - std::round(val * 10.0f)) < 0.01f) {
        cleanFmt = "%.1f";
    }

    std::string fmtStr;
    if (prefix && prefix[0] != '\0') {
        fmtStr = fmt::format("{} {}{}", prefix, cleanFmt, suffix ? suffix : "");
    } else {
        fmtStr = fmt::format("{}{}", cleanFmt, suffix ? suffix : "");
    }

    ImGui::PushItemWidth(w);
    ImGui::PushStyleColor(ImGuiCol_Text, getNormalTextColor());
    bool changed = ImGui::DragFloat(id, &val, step, minVal, maxVal, fmtStr.c_str(), ImGuiSliderFlags_AlwaysClamp);
    if (changed) {
        val = std::clamp(val, minVal, maxVal);
        Config::get().syncFastCache();
    }
    if (ImGui::IsItemDeactivatedAfterEdit()) {
        Config::get().markDirty();
    }
    ImGui::PopStyleColor();
    ImGui::PopItemWidth();
    return changed;
}

bool Theme::spinnerInt(
    const char* id,
    const char* prefix,
    const char* suffix,
    const std::string& intKey,
    int step,
    int minVal,
    int maxVal,
    float width
) {
    float w = width > 0.0f ? width : ImGui::GetContentRegionAvail().x;
    int& val = Config::get().refInt(intKey, 0);

    std::string fmtStr;
    if (prefix && prefix[0] != '\0') {
        fmtStr = fmt::format("{} %d{}", prefix, suffix ? suffix : "");
    } else {
        fmtStr = fmt::format("%d{}", suffix ? suffix : "");
    }

    ImGui::PushItemWidth(w);
    ImGui::PushStyleColor(ImGuiCol_Text, getNormalTextColor());
    bool changed = ImGui::DragInt(id, &val, static_cast<float>(step), minVal, maxVal, fmtStr.c_str(), ImGuiSliderFlags_AlwaysClamp);
    if (changed) {
        val = std::clamp(val, minVal, maxVal);
        Config::get().syncFastCache();
    }
    if (ImGui::IsItemDeactivatedAfterEdit()) {
        Config::get().markDirty();
    }
    ImGui::PopStyleColor();
    ImGui::PopItemWidth();
    return changed;
}

void Theme::spinnerToggleFloat(
    const char* prefix,
    const char* suffix,
    const std::string& floatKey,
    float step,
    float minVal,
    float maxVal,
    const char* numberFmt,
    const char* toggleLabel,
    const std::string& boolKey,
    const std::string& tipKey
) {
    float totalW = ImGui::GetContentRegionAvail().x;
    float leftW = totalW * 0.48f;
    float rightW = totalW - leftW - 2.0f;

    std::string spinId = fmt::format("##spin_{}", floatKey);
    spinnerFloat(spinId.c_str(), prefix, suffix, floatKey, step, minVal, maxVal, numberFmt, leftW);
    ImGui::SameLine(0.0f, 2.0f);
    toggle(toggleLabel, boolKey, tipKey, rightW);
}

void Theme::spinnerToggleInt(
    const char* prefix,
    const char* suffix,
    const std::string& intKey,
    int step,
    int minVal,
    int maxVal,
    const char* toggleLabel,
    const std::string& boolKey,
    const std::string& tipKey
) {
    float totalW = ImGui::GetContentRegionAvail().x;
    float leftW = totalW * 0.48f;
    float rightW = totalW - leftW - 2.0f;

    std::string spinId = fmt::format("##spin_{}", intKey);
    spinnerInt(spinId.c_str(), prefix, suffix, intKey, step, minVal, maxVal, leftW);
    ImGui::SameLine(0.0f, 2.0f);
    toggle(toggleLabel, boolKey, tipKey, rightW);
}

void Theme::splitToggles(
    const char* label1, const std::string& key1, const std::string& tip1,
    const char* label2, const std::string& key2, const std::string& tip2
) {
    float totalW = ImGui::GetContentRegionAvail().x;
    float halfW = (totalW - 2.0f) * 0.5f;

    toggle(label1, key1, tip1, halfW);
    ImGui::SameLine(0.0f, 2.0f);
    toggle(label2, key2, tip2, halfW);
}

void Theme::splitToggleButton(
    const char* toggleLabel, const std::string& toggleKey,
    const char* btnLabel, const std::function<void()>& onBtnClick
) {
    float totalW = ImGui::GetContentRegionAvail().x;
    float halfW = (totalW - 2.0f) * 0.5f;

    toggle(toggleLabel, toggleKey, "", halfW);
    ImGui::SameLine(0.0f, 2.0f);
    if (actionButton(btnLabel, "", halfW) && onBtnClick) {
        onBtnClick();
    }
}

void Theme::splitButtons(
    const char* label1, const std::function<void()>& onClick1, const std::string& tip1,
    const char* label2, const std::function<void()>& onClick2, const std::string& tip2
) {
    float totalW = ImGui::GetContentRegionAvail().x;
    float halfW = (totalW - 2.0f) * 0.5f;

    if (actionButton(label1, tip1, halfW) && onClick1) onClick1();
    ImGui::SameLine(0.0f, 2.0f);
    if (actionButton(label2, tip2, halfW) && onClick2) onClick2();
}

bool Theme::radioDotRow(const char* label, bool active, float width) {
    float scale = getEffectiveScale();
    float w = width > 0.0f ? width : ImGui::GetContentRegionAvail().x;
    float h = ImGui::GetFrameHeight();

    ImVec2 curScreen = ImGui::GetCursorScreenPos();
    if (active) {
        drawActiveGradientAndBar(curScreen, ImVec2(curScreen.x + w, curScreen.y + h), true, scale, false);
    }

    std::string query;
    bool matched = isSearchMatch(label, query);
    bool searching = !query.empty();
    ImVec4 accent = getAccentColor();
    ImVec4 textCol;
    if (searching) {
        if (matched) {
            textCol = active ? accent : (Config::get().getBool("home.theme.dark_text", false) ? getNormalTextColor() : ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
        } else {
            textCol = active ? ImVec4(accent.x, accent.y, accent.z, 0.42f) : ImVec4(0.42f, 0.42f, 0.48f, 0.45f);
        }
    } else {
        textCol = active ? accent : getNormalTextColor();
    }
    ImGui::PushStyleColor(ImGuiCol_Text, textCol);
    ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(0.0f, 0.5f));

    bool clicked = ImGui::Button(label, ImVec2(w, h));

    ImVec2 minPt = ImGui::GetItemRectMin();
    ImVec2 maxPt = ImGui::GetItemRectMax();
    ImVec4 dotCol = active ? getAccentColor() : ImVec4(0.459f, 0.447f, 0.506f, 1.0f);
    ImGui::GetWindowDrawList()->AddCircleFilled(
        ImVec2(maxPt.x - 6.0f * scale, (minPt.y + maxPt.y) * 0.5f),
        2.3f * scale,
        toU32(dotCol)
    );

    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    return clicked;
}

void Theme::splitRadioDots(
    const char* label1, bool active1, const std::function<void()>& onClick1,
    const char* label2, bool active2, const std::function<void()>& onClick2
) {
    float totalW = ImGui::GetContentRegionAvail().x;
    float halfW = (totalW - 2.0f) * 0.5f;

    if (radioDotRow(label1, active1, halfW) && onClick1) onClick1();
    ImGui::SameLine(0.0f, 2.0f);
    if (radioDotRow(label2, active2, halfW) && onClick2) onClick2();
}

bool Theme::keybindBox(const char* label, const std::string& keyConfigId, float width) {
    float w = width > 0.0f ? width : ImGui::GetContentRegionAvail().x;
    float h = ImGui::GetFrameHeight();

    int keyVal = Config::get().getInt(keyConfigId, 0);
    std::string disp = label;
    if (keyVal > 0 && keyVal < 512) {
        disp = fmt::format("{}: {}", label, KeybindManager::keyToString(static_cast<cocos2d::enumKeyCodes>(keyVal)));
    }

    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.075f, 0.075f, 0.114f, 1.0f)); // #13131d
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.11f, 0.11f, 0.16f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.15f, 0.15f, 0.21f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.66f, 0.65f, 0.72f, 1.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(0.5f, 0.5f));

    std::string btnId = fmt::format("{}##kb_{}", disp, keyConfigId);
    bool clicked = ImGui::Button(btnId.c_str(), ImVec2(w, h));

    ImGui::PopStyleVar();
    ImGui::PopStyleColor(4);

    std::string popupName = fmt::format("##kb_popup_{}", keyConfigId);
    if (clicked) {
        ImGui::OpenPopup(popupName.c_str());
    }

    bool valueChanged = false;
    if (ImGui::BeginPopup(popupName.c_str())) {
        ImGui::Text("Press a key for %s (ESC to clear)...", label);
        for (int k = ImGuiKey_NamedKey_BEGIN; k < ImGuiKey_NamedKey_END; ++k) {
            ImGuiKey ik = static_cast<ImGuiKey>(k);
            // Ignore mouse/gamepad/modifier-meta pseudo keys
            if (ik >= ImGuiKey_MouseLeft && ik <= ImGuiKey_MouseWheelY) continue;
            if (ik == ImGuiMod_Ctrl || ik == ImGuiMod_Shift || ik == ImGuiMod_Alt || ik == ImGuiMod_Super) continue;

            if (ImGui::IsKeyPressed(ik, false)) {
                if (ik == ImGuiKey_Escape) {
                    Config::get().setInt(keyConfigId, 0);
                    Config::get().markDirty();
                    valueChanged = true;
                    ImGui::CloseCurrentPopup();
                    break;
                }
                auto cocosKey = KeybindManager::imguiKeyToCocos(ik);
                if (cocosKey != cocos2d::KEY_None) {
                    Config::get().setInt(keyConfigId, static_cast<int>(cocosKey));
                    Config::get().markDirty();
                    valueChanged = true;
                    ImGui::CloseCurrentPopup();
                    break;
                }
            }
        }
        ImGui::EndPopup();
    }

    return valueChanged;
}

} // namespace axis::ui
