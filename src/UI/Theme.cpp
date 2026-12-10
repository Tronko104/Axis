#include "Theme.hpp"
#include "DashboardUI.hpp"
#include "Menu.hpp"
#include "../Core/Config.hpp"
#include "../Core/KeybindManager.hpp"
#include "../Core/Localisation.hpp"
#include "../Hacks/Hacks.hpp"

#include <fmt/format.h>
#include <imgui_internal.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <string>
#include <unordered_map>

namespace axis::ui {

using core::Config;

namespace {

bool g_searchProbe = false;
int g_probeMatches = 0;
std::unordered_map<ImGuiID, float> g_switchAnim;

std::string toLowerCopy(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        out.push_back(static_cast<char>(std::tolower(c)));
    }
    return out;
}

float getUiScale() {
    // Follow the rendered font so paddings, row heights and switches stay in
    // proportion with the text even when Auto Scale or DPI scaling is active.
    return dash::uiScale();
}

ImU32 lerpColor(ImU32 a, ImU32 b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    ImVec4 va = ImGui::ColorConvertU32ToFloat4(a);
    ImVec4 vb = ImGui::ColorConvertU32ToFloat4(b);
    return ImGui::ColorConvertFloat4ToU32(ImVec4(
        va.x + (vb.x - va.x) * t,
        va.y + (vb.y - va.y) * t,
        va.z + (vb.z - va.z) * t,
        va.w + (vb.w - va.w) * t
    ));
}

float animateSwitch(ImGuiID id, bool targetOn) {
    float& cur = g_switchAnim[id];
    if (cur == 0.0f && targetOn && g_switchAnim.find(id) == g_switchAnim.end()) {
        cur = 1.0f;
    }
    float target = targetOn ? 1.0f : 0.0f;
    float dt = std::min(0.05f, ImGui::GetIO().DeltaTime);
    cur += (target - cur) * std::min(1.0f, dt * 15.0f);
    if (std::abs(target - cur) < 0.005f) cur = target;
    return cur;
}

void drawPillSwitch(ImDrawList* dl, ImVec2 topLeft, float scale, float animT, bool hovered) {
    float swW = 38.0f * scale;
    float swH = 20.0f * scale;
    ImVec2 pMax(topLeft.x + swW, topLeft.y + swH);

    ImU32 offCol = hovered ? dash::shiftBrightness({0.18f, 0.18f, 0.21f, 1.0f}, 8, 8, 10) : dash::borderCol();
    ImU32 onCol = hovered ? dash::accentCol() : dash::accentDimCol();
    ImU32 trackCol = lerpColor(offCol, onCol, animT);

    dl->AddRectFilled(topLeft, pMax, trackCol, swH * 0.5f);

    float knobR = 7.5f * scale;
    float pad = 2.5f * scale;
    float knobX = topLeft.x + pad + knobR + animT * (swW - 2.0f * (pad + knobR));
    float knobY = topLeft.y + swH * 0.5f;
    dl->AddCircleFilled(ImVec2(knobX, knobY), knobR, IM_COL32(255, 255, 255, 255), 16);
}

void drawStarBadge(ImDrawList* dl, ImVec2 center, float r, ImU32 col) {
    ImVec2 pts[10];
    for (int i = 0; i < 10; ++i) {
        float a = static_cast<float>(i) * 0.62831853f - 1.5707963f;
        float rad = (i % 2 == 0) ? r : r * 0.44f;
        pts[i] = ImVec2(center.x + std::cos(a) * rad, center.y + std::sin(a) * rad);
    }
    dl->AddConvexPolyFilled(pts, 10, col);
}

std::string elideToWidth(ImFont* font, float fontSize, const std::string& text, float maxW) {
    if (!font || text.empty() || maxW <= 12.0f) return "";
    ImVec2 full = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, text.c_str());
    if (full.x <= maxW) return text;
    std::string ellipsis = "...";
    ImVec2 ell = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, ellipsis.c_str());
    float avail = maxW - ell.x;
    if (avail <= 8.0f) return "";
    size_t keep = text.size();
    while (keep > 0) {
        std::string sub = text.substr(0, keep);
        if (font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, sub.c_str()).x <= avail) {
            return sub + ellipsis;
        }
        --keep;
    }
    return "";
}

void drawToggleTextBlock(ImDrawList* dl, ImVec2 p, float maxTextW, float rowH, float scale,
                         const char* label, const std::string& subTip, bool value, bool isFav) {
    ImFont* font = ImGui::GetFont();
    float baseSize = ImGui::GetFontSize();
    float smallSize = std::max(10.0f, baseSize * 0.80f);

    ImU32 titleCol = value ? dash::accentCol() : dash::textCol();
    std::string titleFitted = elideToWidth(font, baseSize, label, isFav ? (maxTextW - 14.0f * scale) : maxTextW);
    if (titleFitted.empty()) titleFitted = label;

    if (!subTip.empty()) {
        float totalH = baseSize + smallSize * 1.1f;
        float yTop = p.y + (rowH - totalH) * 0.5f;
        dl->AddText(font, baseSize, ImVec2(p.x, yTop), titleCol, titleFitted.c_str());
        if (isFav) {
            float tw = font->CalcTextSizeA(baseSize, FLT_MAX, 0.0f, titleFitted.c_str()).x;
            drawStarBadge(dl, ImVec2(p.x + tw + 8.0f * scale, yTop + baseSize * 0.5f), 4.0f * scale, dash::kColWarning);
        }
        std::string subFitted = elideToWidth(font, smallSize, subTip, maxTextW);
        if (!subFitted.empty()) {
            dl->AddText(font, smallSize, ImVec2(p.x, yTop + baseSize + 1.0f * scale), dash::textDimCol(), subFitted.c_str());
        }
    } else {
        float yMid = p.y + (rowH - baseSize) * 0.5f;
        dl->AddText(font, baseSize, ImVec2(p.x, yMid), titleCol, titleFitted.c_str());
        if (isFav) {
            float tw = font->CalcTextSizeA(baseSize, FLT_MAX, 0.0f, titleFitted.c_str()).x;
            drawStarBadge(dl, ImVec2(p.x + tw + 8.0f * scale, yMid + baseSize * 0.5f), 4.0f * scale, dash::kColWarning);
        }
    }
}

void drawRowDivider(ImDrawList* dl, ImVec2 p, float w, float rowH) {
    dl->AddLine(ImVec2(p.x, p.y + rowH - 1.0f), ImVec2(p.x + w, p.y + rowH - 1.0f),
                IM_COL32(255, 255, 255, 10), 1.0f);
}

std::string resolveTip(const std::string& tipKey) {
    if (tipKey.empty()) return "";
    std::string tip = core::Localisation::get().tip(tipKey);
    if (tip == tipKey) return "";
    // Collapse newlines so inline subtitle remains crisp
    for (char& ch : tip) {
        if (ch == '\n' || ch == '\r') ch = ' ';
    }
    return tip;
}

void handleFavoriteRightClick(const std::string& configKey, const char* label) {
    if (ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Right) && !configKey.empty()) {
        Config::get().toggleFavorite(configKey, label);
        bool pinned = Config::get().isFavorite(configKey);
        hacks::showQuickToast(
            fmt::format("{} {}", label, pinned ? "pinned to Favorites" : "removed from Favorites"),
            hacks::ToastIcon::Info, 0.65f);
    }
}

} // namespace

void Theme::setSearchProbe(bool enabled) {
    g_searchProbe = enabled;
    if (enabled) g_probeMatches = 0;
}

bool Theme::isSearchProbing() {
    return g_searchProbe;
}

int Theme::probeMatchCount() {
    return g_probeMatches;
}

void Theme::applyStyle(float scale) {
    dash::applyDashboardStyle(scale);
}

bool Theme::isSearchMatch(const std::string& label, std::string& outQuery) {
    outQuery = Config::get().getString("home.search", "");
    bool match = true;
    if (!outQuery.empty()) {
        std::string lowLabel = toLowerCopy(label);
        std::string lowQuery = toLowerCopy(outQuery);
        match = (lowLabel.find(lowQuery) != std::string::npos);
    }
    if (g_searchProbe) {
        if (match) ++g_probeMatches;
        return false; // Dry run only: never submit ImGui widgets during probe
    }
    return match;
}

void Theme::drawTooltip(const std::string& tipText) {
    if (tipText.empty()) return;
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
        ImGui::SetTooltip("%s", tipText.c_str());
    }
}

void Theme::drawCornerArrow(ImVec2 minPt, ImVec2 maxPt, float scale) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float sz = 5.0f * scale;
    ImVec2 c((minPt.x + maxPt.x) * 0.5f, (minPt.y + maxPt.y) * 0.5f);
    dl->AddTriangleFilled(
        ImVec2(c.x - sz * 0.5f, c.y - sz * 0.35f),
        ImVec2(c.x + sz * 0.5f, c.y - sz * 0.35f),
        ImVec2(c.x, c.y + sz * 0.45f),
        dash::textDimCol());
}

bool Theme::toggle(const char* label, const std::string& configKey, const std::string& tipKey, float width) {
    std::string q;
    if (!isSearchMatch(label, q)) return false;

    float scale = getUiScale();
    float avail = ImGui::GetContentRegionAvail().x;
    float w = (width > 0.0f) ? width : avail;
    std::string subTip = resolveTip(tipKey);
    float rowH = (!subTip.empty() && w > 170.0f * scale) ? (40.0f * scale) : (32.0f * scale);

    bool value = Config::get().getBool(configKey, false);
    bool isFav = Config::get().isFavorite(configKey);

    ImGui::PushID(configKey.c_str());
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool clicked = ImGui::InvisibleButton("##tgl", ImVec2(w, rowH));
    bool hovered = ImGui::IsItemHovered();
    ImGuiID animId = ImGui::GetID("##tgl_anim");
    float animT = animateSwitch(animId, value);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (hovered) {
        dl->AddRectFilled(p, ImVec2(p.x + w, p.y + rowH - 1.0f), IM_COL32(255, 255, 255, 7), 6.0f * scale);
    }

    float swW = 38.0f * scale;
    float swH = 20.0f * scale;
    float textMaxW = std::max(24.0f, w - swW - 14.0f * scale);
    drawToggleTextBlock(dl, ImVec2(p.x + 2.0f * scale, p.y), textMaxW, rowH, scale,
                        label, (w > 170.0f * scale) ? subTip : std::string(), value, isFav);
    drawPillSwitch(dl, ImVec2(p.x + w - swW, p.y + (rowH - swH) * 0.5f), scale, animT, hovered);
    drawRowDivider(dl, p, w, rowH);

    handleFavoriteRightClick(configKey, label);
    drawTooltip(subTip);

    if (clicked) {
        if (!core::KeybindManager::get().handleHackClick(configKey, label)) {
            value = !value;
            Config::get().setBool(configKey, value);
            Config::get().markDirty();
        }
    }

    ImGui::PopID();
    return clicked;
}

bool Theme::toggleWithPopup(
    const char* label,
    const std::string& configKey,
    const std::string& tipKey,
    const std::function<void()>& popupContent
) {
    std::string q;
    if (!isSearchMatch(label, q)) return false;

    float scale = getUiScale();
    float w = ImGui::GetContentRegionAvail().x;
    std::string subTip = resolveTip(tipKey);
    float rowH = (!subTip.empty() && w > 170.0f * scale) ? (40.0f * scale) : (32.0f * scale);

    bool value = Config::get().getBool(configKey, false);
    bool isFav = Config::get().isFavorite(configKey);

    ImGui::PushID(configKey.c_str());
    ImVec2 p = ImGui::GetCursorScreenPos();
    float swW = 38.0f * scale;
    float swH = 20.0f * scale;
    float gearW = 24.0f * scale;
    float gearGap = 6.0f * scale;

    float leftW = std::max(30.0f, w - swW - gearW - gearGap);
    bool leftClick = ImGui::InvisibleButton("##tgl_main", ImVec2(leftW, rowH));
    bool leftHovered = ImGui::IsItemHovered();
    handleFavoriteRightClick(configKey, label);
    drawTooltip(subTip);

    ImGui::SameLine(0.0f, 0.0f);
    ImVec2 gearPos = ImGui::GetCursorScreenPos();
    bool gearClick = ImGui::InvisibleButton("##tgl_opts", ImVec2(gearW, rowH));
    bool gearHovered = ImGui::IsItemHovered();
    if (gearHovered) {
        ImGui::SetTooltip("Configure %s", label);
    }

    ImGui::SameLine(0.0f, gearGap);
    ImVec2 swAreaPos = ImGui::GetCursorScreenPos();
    bool swClick = ImGui::InvisibleButton("##tgl_sw", ImVec2(swW, rowH));
    bool swHovered = ImGui::IsItemHovered();
    handleFavoriteRightClick(configKey, label);

    bool anyHover = leftHovered || swHovered;
    ImGuiID animId = ImGui::GetID("##tgl_anim");
    float animT = animateSwitch(animId, value);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (anyHover) {
        dl->AddRectFilled(p, ImVec2(p.x + w, p.y + rowH - 1.0f), IM_COL32(255, 255, 255, 7), 6.0f * scale);
    }

    drawToggleTextBlock(dl, ImVec2(p.x + 2.0f * scale, p.y), std::max(24.0f, leftW - 6.0f * scale),
                        rowH, scale, label, (w > 170.0f * scale) ? subTip : std::string(), value, isFav);

    // Gear icon button
    float gBox = 20.0f * scale;
    ImVec2 gMin(gearPos.x + (gearW - gBox) * 0.5f, gearPos.y + (rowH - gBox) * 0.5f);
    ImVec2 gMax(gMin.x + gBox, gMin.y + gBox);
    dl->AddRectFilled(gMin, gMax, gearHovered ? dash::cardHoverCol() : dash::cardCol(), 6.0f * scale);
    dl->AddRect(gMin, gMax, gearHovered ? dash::accentDimCol() : dash::borderCol(), 6.0f * scale);
    dash::drawIcon(dl, dash::IconGear, ImVec2((gMin.x + gMax.x) * 0.5f, (gMin.y + gMax.y) * 0.5f),
                   12.0f * scale, gearHovered ? dash::accentCol() : dash::textDimCol());

    // Pill switch
    drawPillSwitch(dl, ImVec2(swAreaPos.x, swAreaPos.y + (rowH - swH) * 0.5f), scale, animT, anyHover);
    drawRowDivider(dl, p, w, rowH);

    bool toggled = false;
    if (leftClick || swClick) {
        if (!core::KeybindManager::get().handleHackClick(configKey, label)) {
            value = !value;
            Config::get().setBool(configKey, value);
            Config::get().markDirty();
            toggled = true;
        }
    }

    if (gearClick) {
        ImGui::OpenPopup("##opts_popup");
    }
    if (ImGui::BeginPopup("##opts_popup")) {
        ImGui::TextColored(dash::col4(dash::accentCol()), "%s", label);
        ImGui::Separator();
        if (popupContent) popupContent();
        ImGui::EndPopup();
    }

    ImGui::PopID();
    return toggled;
}

void Theme::submenuPopup(
    const char* label,
    const char* popupId,
    const std::function<void()>& popupContent,
    const std::string& tipKey,
    float width
) {
    std::string q;
    if (!isSearchMatch(label, q)) return;

    float scale = getUiScale();
    float w = (width > 0.0f) ? width : ImGui::GetContentRegionAvail().x;
    float rowH = 30.0f * scale;
    std::string subTip = resolveTip(tipKey);

    ImGui::PushID(popupId);
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool clicked = ImGui::InvisibleButton("##sub_btn", ImVec2(w, rowH));
    bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + rowH),
                      hovered ? dash::cardHoverCol() : dash::bgCol(), 8.0f * scale);
    dl->AddRect(p, ImVec2(p.x + w, p.y + rowH),
                hovered ? dash::accentDimCol() : dash::borderCol(), 8.0f * scale);

    ImFont* font = ImGui::GetFont();
    float fontSize = ImGui::GetFontSize();
    std::string lblFit = elideToWidth(font, fontSize, label, w - 32.0f * scale);
    dl->AddText(font, fontSize,
                ImVec2(p.x + 10.0f * scale, p.y + (rowH - fontSize) * 0.5f),
                hovered ? dash::accentCol() : dash::textCol(),
                lblFit.empty() ? label : lblFit.c_str());

    // Chevron right arrow
    ImVec2 ac(p.x + w - 14.0f * scale, p.y + rowH * 0.5f);
    float s = 4.0f * scale;
    dl->AddLine(ImVec2(ac.x - s * 0.4f, ac.y - s), ImVec2(ac.x + s * 0.5f, ac.y), dash::textDimCol(), 1.5f * scale);
    dl->AddLine(ImVec2(ac.x + s * 0.5f, ac.y), ImVec2(ac.x - s * 0.4f, ac.y + s), dash::textDimCol(), 1.5f * scale);

    drawTooltip(subTip);
    if (clicked) {
        ImGui::OpenPopup(popupId);
    }
    if (ImGui::BeginPopup(popupId)) {
        if (popupContent) popupContent();
        ImGui::EndPopup();
    }
    ImGui::PopID();
}

bool Theme::toggleWithColor(
    const char* label,
    const std::string& configKey,
    const std::string& colorKey,
    const std::string& tipKey
) {
    std::string q;
    if (!isSearchMatch(label, q)) return false;

    float scale = getUiScale();
    float w = ImGui::GetContentRegionAvail().x;
    std::string subTip = resolveTip(tipKey);
    float rowH = (!subTip.empty() && w > 170.0f * scale) ? (40.0f * scale) : (32.0f * scale);

    bool value = Config::get().getBool(configKey, false);
    bool isFav = Config::get().isFavorite(configKey);

    ImGui::PushID(configKey.c_str());
    ImVec2 p = ImGui::GetCursorScreenPos();
    float swW = 38.0f * scale;
    float swH = 20.0f * scale;
    float swatchW = 24.0f * scale;
    float gap = 6.0f * scale;

    float leftW = std::max(30.0f, w - swW - swatchW - gap);
    bool leftClick = ImGui::InvisibleButton("##tglc_main", ImVec2(leftW, rowH));
    bool leftHover = ImGui::IsItemHovered();
    handleFavoriteRightClick(configKey, label);
    drawTooltip(subTip);

    ImGui::SameLine(0.0f, 0.0f);
    ImVec2 swPos = ImGui::GetCursorScreenPos();
    bool colorClick = ImGui::InvisibleButton("##tglc_col", ImVec2(swatchW, rowH));
    bool colorHover = ImGui::IsItemHovered();
    if (colorHover) ImGui::SetTooltip("Pick color for %s", label);

    ImGui::SameLine(0.0f, gap);
    ImVec2 pillArea = ImGui::GetCursorScreenPos();
    bool pillClick = ImGui::InvisibleButton("##tglc_sw", ImVec2(swW, rowH));
    bool pillHover = ImGui::IsItemHovered();
    handleFavoriteRightClick(configKey, label);

    bool anyHover = leftHover || pillHover;
    ImGuiID animId = ImGui::GetID("##tgl_anim");
    float animT = animateSwitch(animId, value);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (anyHover) {
        dl->AddRectFilled(p, ImVec2(p.x + w, p.y + rowH - 1.0f), IM_COL32(255, 255, 255, 7), 6.0f * scale);
    }

    drawToggleTextBlock(dl, ImVec2(p.x + 2.0f * scale, p.y), std::max(24.0f, leftW - 6.0f * scale),
                        rowH, scale, label, (w > 170.0f * scale) ? subTip : std::string(), value, isFav);

    auto curCol = Config::get().getColor(colorKey, {0.0f, 0.898f, 1.0f, 1.0f});
    ImU32 colU32 = ImGui::ColorConvertFloat4ToU32(ImVec4(curCol[0], curCol[1], curCol[2], curCol[3]));
    float bSz = 18.0f * scale;
    ImVec2 cMin(swPos.x + (swatchW - bSz) * 0.5f, swPos.y + (rowH - bSz) * 0.5f);
    ImVec2 cMax(cMin.x + bSz, cMin.y + bSz);
    dl->AddRectFilled(cMin, cMax, colU32, 5.0f * scale);
    dl->AddRect(cMin, cMax, colorHover ? dash::accentCol() : dash::borderCol(), 5.0f * scale, 0, 1.2f);

    drawPillSwitch(dl, ImVec2(pillArea.x, pillArea.y + (rowH - swH) * 0.5f), scale, animT, anyHover);
    drawRowDivider(dl, p, w, rowH);

    bool toggled = false;
    if (leftClick || pillClick) {
        if (!core::KeybindManager::get().handleHackClick(configKey, label)) {
            value = !value;
            Config::get().setBool(configKey, value);
            Config::get().markDirty();
            toggled = true;
        }
    }

    if (colorClick) {
        ImGui::OpenPopup("##color_picker_pop");
    }
    if (ImGui::BeginPopup("##color_picker_pop")) {
        auto& ref = Config::get().refColor(colorKey, {0.0f, 0.898f, 1.0f, 1.0f});
        if (ImGui::ColorPicker4("##picker", ref.data(), ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_DisplayRGB)) {
            Config::get().markDirty();
        }
        ImGui::EndPopup();
    }

    ImGui::PopID();
    return toggled;
}

bool Theme::colorRow(
    const char* label,
    const std::string& configKey,
    const std::string& colorKey,
    const std::string& tipKey
) {
    std::string q;
    if (!isSearchMatch(label, q)) return false;

    float scale = getUiScale();
    float w = ImGui::GetContentRegionAvail().x;
    std::string subTip = resolveTip(tipKey);
    float rowH = (!subTip.empty() && w > 170.0f * scale) ? (40.0f * scale) : (32.0f * scale);

    ImGui::PushID(configKey.c_str());
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool clicked = ImGui::InvisibleButton("##color_row", ImVec2(w, rowH));
    bool hovered = ImGui::IsItemHovered();
    drawTooltip(subTip);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (hovered) {
        dl->AddRectFilled(p, ImVec2(p.x + w, p.y + rowH - 1.0f),
                          IM_COL32(255, 255, 255, 7), 6.0f * scale);
    }

    auto curCol = Config::get().getColor(colorKey, {0.0f, 0.898f, 1.0f, 1.0f});
    ImU32 colU32 = ImGui::ColorConvertFloat4ToU32(
        ImVec4(curCol[0], curCol[1], curCol[2], curCol[3]));

    drawToggleTextBlock(dl, ImVec2(p.x + 2.0f * scale, p.y),
                        std::max(24.0f, w - 32.0f * scale), rowH, scale,
                        label, (w > 170.0f * scale) ? subTip : std::string(), false, false);

    float bSz = 20.0f * scale;
    ImVec2 cMin(p.x + w - bSz - 6.0f * scale, p.y + (rowH - bSz) * 0.5f);
    ImVec2 cMax(cMin.x + bSz, cMin.y + bSz);
    dl->AddRectFilled(cMin, cMax, colU32, 5.0f * scale);
    dl->AddRect(cMin, cMax, hovered ? dash::accentCol() : dash::borderCol(),
                5.0f * scale, 0, 1.2f);
    drawRowDivider(dl, p, w, rowH);

    if (clicked) {
        ImGui::OpenPopup("##color_picker_pop");
    }

    bool changed = false;
    if (ImGui::BeginPopup("##color_picker_pop")) {
        auto& ref = Config::get().refColor(colorKey, {0.0f, 0.898f, 1.0f, 1.0f});
        if (ImGui::ColorPicker4("##picker", ref.data(),
                                ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_DisplayRGB)) {
            // Colour-only rows never expose an on/off switch. Picking a colour is the
            // intent to show that layer, so raise the old bool as well.
            Config::get().setBool(configKey, true);
            Config::get().markDirty();
            changed = true;
        }
        ImGui::EndPopup();
    }

    ImGui::PopID();
    return changed;
}

bool Theme::actionButton(const char* label, const std::string& tipKey, float width) {
    std::string q;
    if (!isSearchMatch(label, q)) return false;

    float scale = getUiScale();
    float w = (width > 0.0f) ? width : ImGui::GetContentRegionAvail().x;
    float h = 30.0f * scale;
    std::string subTip = resolveTip(tipKey);

    ImGui::PushID(label);
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool clicked = ImGui::InvisibleButton("##act_btn", ImVec2(w, h));
    bool hovered = ImGui::IsItemHovered();
    bool held = ImGui::IsItemActive();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImU32 fill = held ? dash::withAlpha(dash::accentCol(), 0.22f)
                      : (hovered ? dash::cardHoverCol() : dash::bgCol());
    ImU32 brd = hovered ? dash::accentDimCol() : dash::borderCol();
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), fill, 8.0f * scale);
    dl->AddRect(p, ImVec2(p.x + w, p.y + h), brd, 8.0f * scale);

    ImFont* font = ImGui::GetFont();
    float fontSize = ImGui::GetFontSize();
    ImVec2 ts = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, label);
    dl->AddText(font, fontSize,
                ImVec2(p.x + std::max(8.0f * scale, (w - ts.x) * 0.5f), p.y + (h - fontSize) * 0.5f),
                hovered ? dash::accentCol() : dash::textCol(), label);

    drawTooltip(subTip);
    if (clicked) {
        core::KeybindManager::get().handleHackClick(label, label);
    }
    ImGui::PopID();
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
    std::string q;
    if (prefix && prefix[0] != '\0') {
        if (!isSearchMatch(prefix, q)) return false;
    } else if (g_searchProbe) {
        return false;
    }

    float scale = getUiScale();
    float w = (width > 0.0f) ? width : ImGui::GetContentRegionAvail().x;
    float rowH = 38.0f * scale;

    float val = Config::get().getFloat(floatKey, minVal);
    val = std::clamp(val, minVal, maxVal);

    // Friendly visual range on slider track for huge-range controls (still allows typing any value)
    float sMin = minVal;
    float sMax = maxVal;
    if (floatKey == "speedhack.speed" && maxVal > 10.0f) {
        sMin = 0.1f;
        sMax = 5.0f;
    }

    ImGui::PushID(id);
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool changed = false;

    ImFont* font = ImGui::GetFont();
    float lblSize = std::max(11.0f, ImGui::GetFontSize() * 0.88f);

    char numBuf[64];
    std::snprintf(numBuf, sizeof(numBuf), numberFmt ? numberFmt : "%.2f", val);
    std::string valDisplay = std::string(numBuf) + (suffix ? suffix : "");
    ImVec2 valSz = font->CalcTextSizeA(lblSize, FLT_MAX, 0.0f, valDisplay.c_str());

    float topH = 18.0f * scale;
    float pillW = valSz.x + 10.0f * scale;
    float leftLabelW = std::max(10.0f, w - pillW - 4.0f * scale);

    // Non-overlapping top value edit trigger
    ImGui::Dummy(ImVec2(leftLabelW, topH));
    ImGui::SameLine(0.0f, 4.0f * scale);
    ImVec2 valPos = ImGui::GetCursorScreenPos();
    bool valClick = ImGui::InvisibleButton("##val_btn", ImVec2(pillW, topH));
    bool valHover = ImGui::IsItemHovered();
    if (valHover) ImGui::SetTooltip("Click to enter exact value");

    // Bottom interactive track
    ImVec2 trkAreaPos = ImGui::GetCursorScreenPos();
    float trkTouchH = 18.0f * scale;
    ImGui::InvisibleButton("##trk", ImVec2(w, trkTouchH));
    bool trkActive = ImGui::IsItemActive();
    bool trkHover = ImGui::IsItemHovered();

    if (trkActive && sMax > sMin) {
        float mouseX = ImGui::GetIO().MousePos.x;
        float frac = std::clamp((mouseX - (trkAreaPos.x + 6.0f * scale)) / std::max(1.0f, w - 12.0f * scale), 0.0f, 1.0f);
        float raw = sMin + frac * (sMax - sMin);
        if (step > 0.0001f) {
            raw = std::round(raw / step) * step;
        }
        raw = std::clamp(raw, minVal, maxVal);
        if (std::abs(raw - val) > 0.0001f) {
            val = raw;
            Config::get().setFloat(floatKey, val);
            Config::get().markDirty();
            changed = true;
        }
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (prefix && prefix[0] != '\0') {
        dl->AddText(font, lblSize, ImVec2(p.x + 2.0f * scale, p.y + (topH - lblSize) * 0.5f),
                    dash::textDimCol(), prefix);
    }

    // Value readout pill
    if (valHover) {
        dl->AddRectFilled(valPos, ImVec2(valPos.x + pillW, valPos.y + topH),
                          dash::withAlpha(dash::accentCol(), 0.14f), 4.0f * scale);
    }
    dl->AddText(font, lblSize, ImVec2(valPos.x + 5.0f * scale, valPos.y + (topH - lblSize) * 0.5f),
                dash::accentCol(), valDisplay.c_str());

    // Slider track + cyan fill + crisp white thumb
    float barH = 6.0f * scale;
    float barY = trkAreaPos.y + (trkTouchH - barH) * 0.5f;
    ImVec2 bMin(trkAreaPos.x + 4.0f * scale, barY);
    ImVec2 bMax(trkAreaPos.x + w - 4.0f * scale, barY + barH);
    dl->AddRectFilled(bMin, bMax, dash::borderCol(), barH * 0.5f);

    float frac = (sMax > sMin) ? std::clamp((val - sMin) / (sMax - sMin), 0.0f, 1.0f) : 0.0f;
    float fillEndX = bMin.x + frac * (bMax.x - bMin.x);
    if (fillEndX > bMin.x + 2.0f) {
        dl->AddRectFilled(bMin, ImVec2(fillEndX, bMax.y),
                          (trkHover || trkActive) ? dash::accentCol() : dash::accentDimCol(), barH * 0.5f);
    }

    float thumbR = (trkHover || trkActive) ? 7.5f * scale : 6.5f * scale;
    float thumbX = std::clamp(fillEndX, bMin.x + thumbR * 0.4f, bMax.x - thumbR * 0.4f);
    float thumbY = barY + barH * 0.5f;
    dl->AddCircleFilled(ImVec2(thumbX, thumbY), thumbR + 1.0f, IM_COL32(0, 0, 0, 90), 16);
    dl->AddCircleFilled(ImVec2(thumbX, thumbY), thumbR, IM_COL32(255, 255, 255, 255), 16);

    if (valClick) {
        ImGui::OpenPopup("##exact_float");
    }
    if (ImGui::BeginPopup("##exact_float")) {
        ImGui::SetNextItemWidth(110.0f * scale);
        float tmp = val;
        if (ImGui::InputFloat("##in", &tmp, step, step * 5.0f, numberFmt ? numberFmt : "%.2f",
                              ImGuiInputTextFlags_EnterReturnsTrue)) {
            val = std::clamp(tmp, minVal, maxVal);
            Config::get().setFloat(floatKey, val);
            Config::get().markDirty();
            changed = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("-")) {
            val = std::clamp(val - step, minVal, maxVal);
            Config::get().setFloat(floatKey, val);
            Config::get().markDirty();
            changed = true;
        }
        ImGui::SameLine();
        if (ImGui::Button("+")) {
            val = std::clamp(val + step, minVal, maxVal);
            Config::get().setFloat(floatKey, val);
            Config::get().markDirty();
            changed = true;
        }
        ImGui::EndPopup();
    }

    (void)rowH;
    ImGui::PopID();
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
    std::string q;
    if (prefix && prefix[0] != '\0') {
        if (!isSearchMatch(prefix, q)) return false;
    } else if (g_searchProbe) {
        return false;
    }

    float scale = getUiScale();
    float w = (width > 0.0f) ? width : ImGui::GetContentRegionAvail().x;

    int val = Config::get().getInt(intKey, minVal);
    val = std::clamp(val, minVal, maxVal);

    int sMin = minVal;
    int sMax = maxVal;
    if (intKey == "display.fps" && maxVal > 500) {
        sMin = 30;
        sMax = 480;
    } else if (intKey == "display.tps" && maxVal > 500) {
        sMin = 60;
        sMax = 480;
    }

    ImGui::PushID(id);
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool changed = false;

    ImFont* font = ImGui::GetFont();
    float lblSize = std::max(11.0f, ImGui::GetFontSize() * 0.88f);

    std::string valDisplay = fmt::format("{}{}", val, suffix ? suffix : "");
    ImVec2 valSz = font->CalcTextSizeA(lblSize, FLT_MAX, 0.0f, valDisplay.c_str());

    float topH = 18.0f * scale;
    float pillW = valSz.x + 10.0f * scale;
    float leftLabelW = std::max(10.0f, w - pillW - 4.0f * scale);

    ImGui::Dummy(ImVec2(leftLabelW, topH));
    ImGui::SameLine(0.0f, 4.0f * scale);
    ImVec2 valPos = ImGui::GetCursorScreenPos();
    bool valClick = ImGui::InvisibleButton("##val_btn_i", ImVec2(pillW, topH));
    bool valHover = ImGui::IsItemHovered();
    if (valHover) ImGui::SetTooltip("Click to enter exact value");

    ImVec2 trkAreaPos = ImGui::GetCursorScreenPos();
    float trkTouchH = 18.0f * scale;
    ImGui::InvisibleButton("##trk_i", ImVec2(w, trkTouchH));
    bool trkActive = ImGui::IsItemActive();
    bool trkHover = ImGui::IsItemHovered();

    if (trkActive && sMax > sMin) {
        float mouseX = ImGui::GetIO().MousePos.x;
        float frac = std::clamp((mouseX - (trkAreaPos.x + 6.0f * scale)) / std::max(1.0f, w - 12.0f * scale), 0.0f, 1.0f);
        float raw = static_cast<float>(sMin) + frac * static_cast<float>(sMax - sMin);
        int quant = static_cast<int>(std::round(raw / std::max(1, step)) * std::max(1, step));
        quant = std::clamp(quant, minVal, maxVal);
        if (quant != val) {
            val = quant;
            Config::get().setInt(intKey, val);
            Config::get().markDirty();
            changed = true;
        }
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (prefix && prefix[0] != '\0') {
        dl->AddText(font, lblSize, ImVec2(p.x + 2.0f * scale, p.y + (topH - lblSize) * 0.5f),
                    dash::textDimCol(), prefix);
    }

    if (valHover) {
        dl->AddRectFilled(valPos, ImVec2(valPos.x + pillW, valPos.y + topH),
                          dash::withAlpha(dash::accentCol(), 0.14f), 4.0f * scale);
    }
    dl->AddText(font, lblSize, ImVec2(valPos.x + 5.0f * scale, valPos.y + (topH - lblSize) * 0.5f),
                dash::accentCol(), valDisplay.c_str());

    float barH = 6.0f * scale;
    float barY = trkAreaPos.y + (trkTouchH - barH) * 0.5f;
    ImVec2 bMin(trkAreaPos.x + 4.0f * scale, barY);
    ImVec2 bMax(trkAreaPos.x + w - 4.0f * scale, barY + barH);
    dl->AddRectFilled(bMin, bMax, dash::borderCol(), barH * 0.5f);

    float frac = (sMax > sMin) ? std::clamp(static_cast<float>(val - sMin) / static_cast<float>(sMax - sMin), 0.0f, 1.0f) : 0.0f;
    float fillEndX = bMin.x + frac * (bMax.x - bMin.x);
    if (fillEndX > bMin.x + 2.0f) {
        dl->AddRectFilled(bMin, ImVec2(fillEndX, bMax.y),
                          (trkHover || trkActive) ? dash::accentCol() : dash::accentDimCol(), barH * 0.5f);
    }

    float thumbR = (trkHover || trkActive) ? 7.5f * scale : 6.5f * scale;
    float thumbX = std::clamp(fillEndX, bMin.x + thumbR * 0.4f, bMax.x - thumbR * 0.4f);
    float thumbY = barY + barH * 0.5f;
    dl->AddCircleFilled(ImVec2(thumbX, thumbY), thumbR + 1.0f, IM_COL32(0, 0, 0, 90), 16);
    dl->AddCircleFilled(ImVec2(thumbX, thumbY), thumbR, IM_COL32(255, 255, 255, 255), 16);

    if (valClick) {
        ImGui::OpenPopup("##exact_int");
    }
    if (ImGui::BeginPopup("##exact_int")) {
        ImGui::SetNextItemWidth(110.0f * scale);
        int tmp = val;
        if (ImGui::InputInt("##in", &tmp, step, step * 5, ImGuiInputTextFlags_EnterReturnsTrue)) {
            val = std::clamp(tmp, minVal, maxVal);
            Config::get().setInt(intKey, val);
            Config::get().markDirty();
            changed = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("-")) {
            val = std::clamp(val - step, minVal, maxVal);
            Config::get().setInt(intKey, val);
            Config::get().markDirty();
            changed = true;
        }
        ImGui::SameLine();
        if (ImGui::Button("+")) {
            val = std::clamp(val + step, minVal, maxVal);
            Config::get().setInt(intKey, val);
            Config::get().markDirty();
            changed = true;
        }
        ImGui::EndPopup();
    }

    ImGui::PopID();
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
    std::string q;
    if (!isSearchMatch(toggleLabel, q)) return;

    toggle(toggleLabel, boolKey, tipKey);
    std::string spId = fmt::format("##sp_{}", floatKey);
    const char* effPrefix = (prefix && prefix[0] != '\0') ? prefix : toggleLabel;
    // Bypass double search filter for attached slider so matched toggle always shows its slider
    bool prevProbe = g_searchProbe;
    std::string savedSearch = Config::get().getString("home.search", "");
    Config::get().setString("home.search", "");
    spinnerFloat(spId.c_str(), effPrefix, suffix, floatKey, step, minVal, maxVal, numberFmt);
    Config::get().setString("home.search", savedSearch);
    g_searchProbe = prevProbe;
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
    std::string q;
    if (!isSearchMatch(toggleLabel, q)) return;

    toggle(toggleLabel, boolKey, tipKey);
    std::string spId = fmt::format("##spi_{}", intKey);
    const char* effPrefix = (prefix && prefix[0] != '\0') ? prefix : toggleLabel;
    std::string savedSearch = Config::get().getString("home.search", "");
    Config::get().setString("home.search", "");
    spinnerInt(spId.c_str(), effPrefix, suffix, intKey, step, minVal, maxVal);
    Config::get().setString("home.search", savedSearch);
}

void Theme::splitToggles(
    const char* label1, const std::string& key1, const std::string& tip1,
    const char* label2, const std::string& key2, const std::string& tip2
) {
    std::string q1, q2;
    bool m1 = isSearchMatch(label1, q1);
    bool m2 = isSearchMatch(label2, q2);
    if (!m1 && !m2) return;

    float scale = getUiScale();
    float avail = ImGui::GetContentRegionAvail().x;
    if (m1 && m2) {
        float half = (avail - 8.0f * scale) * 0.5f;
        toggle(label1, key1, tip1, half);
        ImGui::SameLine(0.0f, 8.0f * scale);
        toggle(label2, key2, tip2, avail - half - 8.0f * scale);
    } else if (m1) {
        toggle(label1, key1, tip1, avail);
    } else {
        toggle(label2, key2, tip2, avail);
    }
}

void Theme::splitToggleButton(
    const char* toggleLabel, const std::string& toggleKey,
    const char* btnLabel, const std::function<void()>& onBtnClick
) {
    std::string q1, q2;
    bool m1 = isSearchMatch(toggleLabel, q1);
    bool m2 = isSearchMatch(btnLabel, q2);
    if (!m1 && !m2) return;

    float scale = getUiScale();
    float avail = ImGui::GetContentRegionAvail().x;
    if (m1 && m2) {
        float left = (avail - 8.0f * scale) * 0.56f;
        float right = avail - left - 8.0f * scale;
        toggle(toggleLabel, toggleKey, "", left);
        ImGui::SameLine(0.0f, 8.0f * scale);
        if (actionButton(btnLabel, "", right)) {
            if (onBtnClick) onBtnClick();
        }
    } else if (m1) {
        toggle(toggleLabel, toggleKey);
    } else {
        if (actionButton(btnLabel)) {
            if (onBtnClick) onBtnClick();
        }
    }
}

void Theme::splitButtons(
    const char* label1, const std::function<void()>& onClick1, const std::string& tip1,
    const char* label2, const std::function<void()>& onClick2, const std::string& tip2
) {
    std::string q1, q2;
    bool m1 = isSearchMatch(label1, q1);
    bool m2 = isSearchMatch(label2, q2);
    if (!m1 && !m2) return;

    float scale = getUiScale();
    float avail = ImGui::GetContentRegionAvail().x;
    if (m1 && m2) {
        float half = (avail - 8.0f * scale) * 0.5f;
        if (actionButton(label1, tip1, half) && onClick1) onClick1();
        ImGui::SameLine(0.0f, 8.0f * scale);
        if (actionButton(label2, tip2, avail - half - 8.0f * scale) && onClick2) onClick2();
    } else if (m1) {
        if (actionButton(label1, tip1) && onClick1) onClick1();
    } else {
        if (actionButton(label2, tip2) && onClick2) onClick2();
    }
}

bool Theme::radioDotRow(const char* label, bool active, float width) {
    std::string q;
    if (!isSearchMatch(label, q)) return false;

    float scale = getUiScale();
    float w = (width > 0.0f) ? width : ImGui::GetContentRegionAvail().x;
    float h = 28.0f * scale;

    ImGui::PushID(label);
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool clicked = ImGui::InvisibleButton("##rd", ImVec2(w, h));
    bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h),
                      active ? dash::withAlpha(dash::accentCol(), 0.12f)
                             : (hovered ? dash::cardHoverCol() : dash::bgCol()),
                      8.0f * scale);
    dl->AddRect(p, ImVec2(p.x + w, p.y + h),
                active ? dash::withAlpha(dash::accentCol(), 0.40f) : dash::borderCol(), 8.0f * scale);

    ImVec2 dc(p.x + 14.0f * scale, p.y + h * 0.5f);
    dl->AddCircle(dc, 5.5f * scale, active ? dash::accentCol() : dash::textDimCol(), 12, 1.4f);
    if (active) {
        dl->AddCircleFilled(dc, 3.0f * scale, dash::accentCol(), 10);
    }

    dl->AddText(ImVec2(p.x + 26.0f * scale, p.y + (h - ImGui::GetTextLineHeight()) * 0.5f),
                active ? dash::accentCol() : dash::textCol(), label);

    ImGui::PopID();
    return clicked;
}

void Theme::splitRadioDots(
    const char* label1, bool active1, const std::function<void()>& onClick1,
    const char* label2, bool active2, const std::function<void()>& onClick2
) {
    std::string q1, q2;
    bool m1 = isSearchMatch(label1, q1);
    bool m2 = isSearchMatch(label2, q2);
    if (!m1 && !m2) return;

    float scale = getUiScale();
    float avail = ImGui::GetContentRegionAvail().x;
    if (m1 && m2) {
        float half = (avail - 8.0f * scale) * 0.5f;
        if (radioDotRow(label1, active1, half) && onClick1) onClick1();
        ImGui::SameLine(0.0f, 8.0f * scale);
        if (radioDotRow(label2, active2, avail - half - 8.0f * scale) && onClick2) onClick2();
    } else if (m1) {
        if (radioDotRow(label1, active1) && onClick1) onClick1();
    } else {
        if (radioDotRow(label2, active2) && onClick2) onClick2();
    }
}

bool Theme::keybindBox(const char* label, const std::string& keyConfigId, float width) {
    std::string q;
    if (!isSearchMatch(label, q)) return false;

    static std::string s_capturingKeyId;
    float scale = getUiScale();
    float w = (width > 0.0f) ? width : ImGui::GetContentRegionAvail().x;
    float rowH = 30.0f * scale;

    bool capturing = (s_capturingKeyId == keyConfigId);
    auto curKey = static_cast<cocos2d::enumKeyCodes>(Config::get().getInt(keyConfigId, 0));
    std::string keyText = capturing ? "Press key..."
                                    : (curKey != cocos2d::KEY_None ? core::KeybindManager::keyToString(curKey) : "None");

    ImGui::PushID(keyConfigId.c_str());
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool clicked = ImGui::InvisibleButton("##kb_box", ImVec2(w, rowH));
    bool hovered = ImGui::IsItemHovered();

    if (clicked) {
        s_capturingKeyId = capturing ? "" : keyConfigId;
        capturing = !capturing;
    }
    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        Config::get().setInt(keyConfigId, 0);
        Config::get().markDirty();
        s_capturingKeyId.clear();
        capturing = false;
    }

    if (capturing) {
        for (int k = ImGuiKey_NamedKey_BEGIN; k < ImGuiKey_NamedKey_END; ++k) {
            auto ik = static_cast<ImGuiKey>(k);
            if (ik == ImGuiKey_MouseLeft || ik == ImGuiKey_MouseRight || ik == ImGuiKey_MouseMiddle) continue;
            if (ImGui::IsKeyPressed(ik, false)) {
                if (ik == ImGuiKey_Escape) {
                    Config::get().setInt(keyConfigId, 0);
                } else {
                    auto ccKey = core::KeybindManager::imguiKeyToCocos(ik);
                    Config::get().setInt(keyConfigId, static_cast<int>(ccKey));
                }
                Config::get().markDirty();
                s_capturingKeyId.clear();
                break;
            }
        }
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddText(ImVec2(p.x + 2.0f * scale, p.y + (rowH - ImGui::GetTextLineHeight()) * 0.5f),
                dash::textCol(), label);

    ImVec2 kSz = ImGui::CalcTextSize(keyText.c_str());
    float pillW = std::max(54.0f * scale, kSz.x + 18.0f * scale);
    float pillH = 22.0f * scale;
    ImVec2 kMin(p.x + w - pillW, p.y + (rowH - pillH) * 0.5f);
    ImVec2 kMax(p.x + w, kMin.y + pillH);
    dl->AddRectFilled(kMin, kMax,
                      capturing ? dash::withAlpha(dash::accentCol(), 0.16f)
                                : (hovered ? dash::cardHoverCol() : dash::bgCol()),
                      6.0f * scale);
    dl->AddRect(kMin, kMax,
                capturing ? dash::accentCol() : dash::borderCol(), 6.0f * scale);
    dl->AddText(ImVec2(kMin.x + (pillW - kSz.x) * 0.5f, kMin.y + (pillH - kSz.y) * 0.5f),
                capturing ? dash::accentCol() : dash::textDimCol(), keyText.c_str());

    ImGui::PopID();
    return clicked;
}

bool Theme::compactToggle(const char* label, const std::string& configKey, const std::string& subtitle) {
    std::string q;
    if (!isSearchMatch(label, q)) return false;

    float scale = getUiScale();
    float w = ImGui::GetContentRegionAvail().x;
    float rowH = subtitle.empty() ? (30.0f * scale) : (40.0f * scale);
    bool value = Config::get().getBool(configKey, false);

    ImGui::PushID(configKey.c_str());
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool clicked = ImGui::InvisibleButton("##compact_tgl", ImVec2(w, rowH));
    bool hovered = ImGui::IsItemHovered();
    float animT = animateSwitch(ImGui::GetID("##compact_anim"), value);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (hovered) {
        dl->AddRectFilled(p, ImVec2(p.x + w, p.y + rowH - 1.0f),
                          IM_COL32(255, 255, 255, 7), 6.0f * scale);
    }

    float swW = 38.0f * scale;
    float swH = 20.0f * scale;
    drawToggleTextBlock(dl, ImVec2(p.x + 2.0f * scale, p.y),
                        std::max(24.0f, w - swW - 10.0f * scale),
                        rowH, scale, label, subtitle, value, false);
    drawPillSwitch(dl, ImVec2(p.x + w - swW, p.y + (rowH - swH) * 0.5f),
                   scale, animT, hovered);

    if (clicked) {
        value = !value;
        Config::get().setBool(configKey, value);
        Config::get().markDirty();
    }
    ImGui::PopID();
    return clicked;
}

} // namespace axis::ui
