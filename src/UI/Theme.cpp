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
    auto c = Config::get().getColor("home.theme.accent", {0.910f, 0.220f, 0.400f, 1.0f});
    return ImVec4(c[0], c[1], c[2], c[3]);
}

ImVec4 getTitleAccentColor() {
    auto c = Config::get().getColor("home.theme.title_accent", {0.910f, 0.220f, 0.400f, 1.0f});
    return ImVec4(c[0], c[1], c[2], c[3]);
}

ImVec4 getWindowBgColor() {
    auto c = Config::get().getColor("home.theme.background", {0.165f, 0.165f, 0.165f, 1.0f});
    return ImVec4(c[0], c[1], c[2], c[3]);
}

ImU32 toU32(ImVec4 c, float alphaMult = 1.0f) {
    c.w *= ImGui::GetStyle().Alpha * alphaMult;
    return ImGui::ColorConvertFloat4ToU32(c);
}

void drawActiveGradientAndBar(ImVec2 minPt, ImVec2 maxPt, bool active, float scale, bool drawRightBar = true) {
    auto* dl = ImGui::GetWindowDrawList();
    ImVec4 accent = getAccentColor();
    ImVec4 bg = getWindowBgColor();

    if (active) {
        ImVec4 leftTint(
            bg.x * 0.88f + accent.x * 0.12f,
            bg.y * 0.88f + accent.y * 0.12f,
            bg.z * 0.88f + accent.z * 0.12f,
            1.0f
        );
        ImVec4 rightTint(
            bg.x * 0.78f + accent.x * 0.22f,
            bg.y * 0.78f + accent.y * 0.22f,
            bg.z * 0.78f + accent.z * 0.22f,
            1.0f
        );
        dl->AddRectFilledMultiColor(
            minPt, maxPt,
            toU32(leftTint), toU32(rightTint),
            toU32(rightTint), toU32(leftTint)
        );
    }

    if (drawRightBar) {
        ImVec4 barCol = active ? accent : ImVec4(0.36f, 0.36f, 0.36f, 1.0f);
        float barW = std::max(2.0f, 2.5f * scale);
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
    float pad = 3.0f * scale;
    float bottom = maxPt.y - pad;
    float top = minPt.y + pad + 1.5f * scale;
    float right = maxPt.x - pad;
    float side = std::max(4.0f * scale, bottom - top);
    float left = right - side;
    ImGui::GetWindowDrawList()->AddTriangleFilled(
        ImVec2(right, top),
        ImVec2(left, bottom),
        ImVec2(right, bottom),
        toU32(col)
    );
}

} // namespace

void Theme::applyStyle(float scale) {
    auto& style = ImGui::GetStyle();
    style = ImGuiStyle();

    style.WindowPadding = ImVec2(2.5f, 2.5f);
    style.WindowRounding = 0.0f;
    style.WindowBorderSize = 1.0f;
    style.WindowMinSize = ImVec2(32.0f, 20.0f);
    style.WindowTitleAlign = ImVec2(0.5f, 0.5f);
    style.WindowMenuButtonPosition = ImGuiDir_Left;

    style.FramePadding = ImVec2(5.0f, 3.5f);
    style.FrameRounding = 0.0f;
    style.FrameBorderSize = 0.0f;

    style.PopupRounding = 0.0f;
    style.PopupBorderSize = 1.0f;

    style.ItemSpacing = ImVec2(2.0f, 1.5f);
    style.ItemInnerSpacing = ImVec2(4.0f, 2.0f);
    style.IndentSpacing = 14.0f;
    style.ScrollbarSize = 5.0f;
    style.ScrollbarRounding = 2.0f;
    style.GrabMinSize = 6.0f;
    style.GrabRounding = 0.0f;

    style.ScaleAllSizes(scale);

    ImVec4 accent = getAccentColor();
    ImVec4 titleAccent = getTitleAccentColor();
    ImVec4 winBg = getWindowBgColor();

    auto& colors = style.Colors;
    colors[ImGuiCol_WindowBg] = winBg;
    colors[ImGuiCol_PopupBg] = winBg;
    colors[ImGuiCol_Border] = ImVec4(0.0f, 0.0f, 0.0f, 1.0f);
    colors[ImGuiCol_BorderShadow] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);

    colors[ImGuiCol_TitleBg] = titleAccent;
    colors[ImGuiCol_TitleBgActive] = titleAccent;
    colors[ImGuiCol_TitleBgCollapsed] = titleAccent;

    colors[ImGuiCol_Text] = ImVec4(0.92f, 0.92f, 0.90f, 1.0f);
    colors[ImGuiCol_TextDisabled] = ImVec4(0.55f, 0.55f, 0.53f, 1.0f);

    colors[ImGuiCol_FrameBg] = ImVec4(0.102f, 0.102f, 0.102f, 1.0f); // #1a1a1a
    colors[ImGuiCol_FrameBgHovered] = ImVec4(0.14f, 0.14f, 0.14f, 1.0f);
    colors[ImGuiCol_FrameBgActive] = ImVec4(0.18f, 0.18f, 0.18f, 1.0f);

    colors[ImGuiCol_Button] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
    colors[ImGuiCol_ButtonHovered] = ImVec4(1.0f, 1.0f, 1.0f, 0.06f);
    colors[ImGuiCol_ButtonActive] = ImVec4(1.0f, 1.0f, 1.0f, 0.12f);

    colors[ImGuiCol_Header] = accent;
    colors[ImGuiCol_HeaderHovered] = accent;
    colors[ImGuiCol_HeaderActive] = accent;
    colors[ImGuiCol_CheckMark] = accent;
    colors[ImGuiCol_SliderGrab] = accent;
    colors[ImGuiCol_SliderGrabActive] = accent;

    colors[ImGuiCol_ScrollbarBg] = ImVec4(0.10f, 0.10f, 0.10f, 0.45f);
    colors[ImGuiCol_ScrollbarGrab] = ImVec4(0.35f, 0.35f, 0.35f, 0.75f);
    colors[ImGuiCol_ScrollbarGrabHovered] = accent;
    colors[ImGuiCol_ScrollbarGrabActive] = accent;
}

bool Theme::isSearchMatch(const std::string& label, std::string& outQuery) {
    outQuery = Config::get().getString("home.search", "");
    if (outQuery.empty()) return false;
    std::string lLower = label;
    std::string qLower = outQuery;
    std::transform(lLower.begin(), lLower.end(), lLower.begin(), [](unsigned char c) { return std::tolower(c); });
    std::transform(qLower.begin(), qLower.end(), qLower.begin(), [](unsigned char c) { return std::tolower(c); });
    return lLower.find(qLower) != std::string::npos;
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
    float scale = Config::get().getFloat("home.scale", 1.2f);
    bool& value = Config::get().refBool(configKey, false);

    std::string query;
    bool matched = isSearchMatch(label, query);
    bool searching = !query.empty();

    float w = width > 0.0f ? width : ImGui::GetContentRegionAvail().x;
    ImVec2 curScreen = ImGui::GetCursorScreenPos();
    float h = ImGui::GetFrameHeight();

    // Pre-draw active gradient background so button text renders cleanly over it
    drawActiveGradientAndBar(curScreen, ImVec2(curScreen.x + w, curScreen.y + h), value, scale, true);

    ImVec4 textCol;
    if (searching) {
        textCol = matched ? ImVec4(1.0f, 0.95f, 0.35f, 1.0f) : ImVec4(0.45f, 0.45f, 0.45f, 0.55f);
    } else {
        textCol = value ? getAccentColor() : ImVec4(0.78f, 0.78f, 0.76f, 1.0f);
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
            Config::get().save();
        }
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
    float scale = Config::get().getFloat("home.scale", 1.2f);
    bool& value = Config::get().refBool(configKey, false);

    std::string query;
    bool matched = isSearchMatch(label, query);
    bool searching = !query.empty();

    float totalW = ImGui::GetContentRegionAvail().x;
    float arrowW = std::max(14.0f * scale, totalW * 0.11f);
    float btnW = totalW - arrowW;
    float h = ImGui::GetFrameHeight();

    ImVec2 curScreen = ImGui::GetCursorScreenPos();
    drawActiveGradientAndBar(curScreen, ImVec2(curScreen.x + totalW, curScreen.y + h), value, scale, false);

    ImVec4 textCol;
    if (searching) {
        textCol = matched ? ImVec4(1.0f, 0.95f, 0.35f, 1.0f) : ImVec4(0.45f, 0.45f, 0.45f, 0.55f);
    } else {
        textCol = value ? getAccentColor() : ImVec4(0.78f, 0.78f, 0.76f, 1.0f);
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
            Config::get().save();
        }
    }
    drawTooltip(tipKey);

    ImGui::SameLine(0.0f, 0.0f);
    std::string arrowId = fmt::format("##arrow_{}", configKey);
    bool openPopup = ImGui::Button(arrowId.c_str(), ImVec2(arrowW, h));

    ImVec2 arrowMin = ImGui::GetItemRectMin();
    ImVec2 arrowMax = ImGui::GetItemRectMax();
    ImVec4 triCol = value ? getAccentColor() : ImVec4(0.46f, 0.46f, 0.45f, 1.0f);
    drawCornerTriangle(arrowMin, arrowMax, triCol, scale);

    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();

    std::string popupName = fmt::format("##popup_{}", configKey);
    if (openPopup) {
        ImGui::OpenPopup(popupName.c_str());
    }

    ImGui::SetNextWindowSizeConstraints(ImVec2(170.0f * scale, 0.0f), ImVec2(320.0f * scale, 420.0f * scale));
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
    const std::string& tipKey
) {
    float scale = Config::get().getFloat("home.scale", 1.2f);
    float totalW = ImGui::GetContentRegionAvail().x;
    float h = ImGui::GetFrameHeight();

    ImVec4 textCol(0.78f, 0.78f, 0.76f, 1.0f);
    ImGui::PushStyleColor(ImGuiCol_Text, textCol);
    ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(0.0f, 0.5f));

    std::string btnId = fmt::format("{}##sub_{}", label, popupId);
    bool clicked = ImGui::Button(btnId.c_str(), ImVec2(totalW, h));

    ImVec2 itemMin = ImGui::GetItemRectMin();
    ImVec2 itemMax = ImGui::GetItemRectMax();
    drawCornerTriangle(ImVec2(itemMax.x - 14.0f * scale, itemMin.y), itemMax, ImVec4(0.46f, 0.46f, 0.45f, 1.0f), scale);

    ImGui::PopStyleVar();
    ImGui::PopStyleColor();

    drawTooltip(tipKey);

    std::string pName = fmt::format("##popup_sub_{}", popupId);
    if (clicked) {
        ImGui::OpenPopup(pName.c_str());
    }

    ImGui::SetNextWindowSizeConstraints(ImVec2(170.0f * scale, 0.0f), ImVec2(320.0f * scale, 420.0f * scale));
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
    float scale = Config::get().getFloat("home.scale", 1.2f);
    float totalW = ImGui::GetContentRegionAvail().x;
    float h = ImGui::GetFrameHeight();
    float swatchW = h;
    float btnW = totalW - swatchW - 2.0f;

    bool clicked = toggle(label, configKey, tipKey, btnW);
    ImGui::SameLine(0.0f, 2.0f);

    auto& col = Config::get().refColor(colorKey, {1.0f, 1.0f, 1.0f, 1.0f});
    std::string pickerId = fmt::format("##col_{}", colorKey);
    if (ImGui::ColorEdit4(pickerId.c_str(), col.data(), ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel)) {
        Config::get().save();
    }
    return clicked;
}

bool Theme::actionButton(const char* label, const std::string& tipKey, float width) {
    float scale = Config::get().getFloat("home.scale", 1.2f);
    float w = width > 0.0f ? width : ImGui::GetContentRegionAvail().x;
    float h = ImGui::GetFrameHeight();

    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.84f, 0.84f, 0.82f, 1.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(0.5f, 0.5f));

    bool clicked = ImGui::Button(label, ImVec2(w, h));

    ImVec2 minPt = ImGui::GetItemRectMin();
    ImVec2 maxPt = ImGui::GetItemRectMax();
    auto* dl = ImGui::GetWindowDrawList();
    ImU32 lineCol = toU32(ImVec4(0.24f, 0.24f, 0.24f, 1.0f));
    dl->AddLine(ImVec2(minPt.x + 1.0f, minPt.y + 1.0f), ImVec2(minPt.x + 1.0f, maxPt.y - 1.0f), lineCol, 1.5f * scale);
    dl->AddLine(ImVec2(maxPt.x - 1.5f, minPt.y + 1.0f), ImVec2(maxPt.x - 1.5f, maxPt.y - 1.0f), lineCol, 1.5f * scale);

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
    const char* numberFmt,
    float width
) {
    float w = width > 0.0f ? width : ImGui::GetContentRegionAvail().x;
    float& val = Config::get().refFloat(floatKey, 1.0f);

    std::string numStr = fmt::format(fmt::runtime(numberFmt), val);
    std::string fmtStr;
    if (prefix && prefix[0] != '\0') {
        fmtStr = fmt::format("{} {}{}", prefix, numberFmt, suffix ? suffix : "");
    } else {
        fmtStr = fmt::format("{}{}", numberFmt, suffix ? suffix : "");
    }

    ImGui::PushItemWidth(w);
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.78f, 0.78f, 0.76f, 1.0f));
    bool changed = ImGui::DragFloat(id, &val, step, minVal, maxVal, fmtStr.c_str());
    if (changed) {
        val = std::clamp(val, minVal, maxVal);
        Config::get().save();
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
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.78f, 0.78f, 0.76f, 1.0f));
    bool changed = ImGui::DragInt(id, &val, static_cast<float>(step), minVal, maxVal, fmtStr.c_str());
    if (changed) {
        val = std::clamp(val, minVal, maxVal);
        Config::get().save();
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
    float scale = Config::get().getFloat("home.scale", 1.2f);
    float w = width > 0.0f ? width : ImGui::GetContentRegionAvail().x;
    float h = ImGui::GetFrameHeight();

    ImVec2 curScreen = ImGui::GetCursorScreenPos();
    if (active) {
        drawActiveGradientAndBar(curScreen, ImVec2(curScreen.x + w, curScreen.y + h), true, scale, false);
    }

    ImVec4 textCol = active ? getAccentColor() : ImVec4(0.78f, 0.78f, 0.76f, 1.0f);
    ImGui::PushStyleColor(ImGuiCol_Text, textCol);
    ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(0.0f, 0.5f));

    bool clicked = ImGui::Button(label, ImVec2(w, h));

    ImVec2 minPt = ImGui::GetItemRectMin();
    ImVec2 maxPt = ImGui::GetItemRectMax();
    ImVec4 dotCol = active ? getAccentColor() : ImVec4(0.46f, 0.46f, 0.45f, 1.0f);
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
    if (keyVal > 0) {
        disp = fmt::format("{}: {}", label, KeybindManager::keyToString(static_cast<cocos2d::enumKeyCodes>(keyVal)));
    }

    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.102f, 0.102f, 0.102f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.15f, 0.15f, 0.15f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.20f, 0.20f, 0.20f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.62f, 0.62f, 0.60f, 1.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(0.5f, 0.5f));

    std::string btnId = fmt::format("{}##kb_{}", disp, keyConfigId);
    bool clicked = ImGui::Button(btnId.c_str(), ImVec2(w, h));

    ImGui::PopStyleVar();
    ImGui::PopStyleColor(4);

    std::string popupName = fmt::format("##kb_popup_{}", keyConfigId);
    if (clicked) {
        ImGui::OpenPopup(popupName.c_str());
    }

    if (ImGui::BeginPopup(popupName.c_str())) {
        ImGui::Text("Press a key for %s (ESC to clear)...", label);
        for (int k = ImGuiKey_NamedKey_BEGIN; k < ImGuiKey_NamedKey_END; ++k) {
            if (ImGui::IsKeyPressed(static_cast<ImGuiKey>(k))) {
                if (k == ImGuiKey_Escape) {
                    Config::get().setInt(keyConfigId, 0);
                } else {
                    Config::get().setInt(keyConfigId, k);
                }
                Config::get().save();
                ImGui::CloseCurrentPopup();
                break;
            }
        }
        ImGui::EndPopup();
    }

    return clicked;
}

} // namespace axis::ui
