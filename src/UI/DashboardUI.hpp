#pragma once

#include <imgui.h>
#include <cmath>
#include <string>

#include "../Core/Config.hpp"
#include "../Core/KeybindManager.hpp"

// Shared chrome helpers for the Axis dashboard shell (sidebar, cards, chips).
namespace axis::ui::dashboard {

// ===========================================================================
//  Dashboard palette (single-window shell, sidebar + cards)
// ===========================================================================
inline constexpr ImU32 kColBg        = IM_COL32(10, 10, 12, 245);
inline constexpr ImU32 kColSidebar   = IM_COL32(18, 18, 21, 255);
inline constexpr ImU32 kColCard      = IM_COL32(24, 24, 28, 255);
inline constexpr ImU32 kColCardHover = IM_COL32(32, 32, 37, 255);
inline constexpr ImU32 kColBorder    = IM_COL32(42, 42, 48, 255);
inline constexpr ImU32 kColText      = IM_COL32(232, 232, 237, 255);
inline constexpr ImU32 kColTextDim   = IM_COL32(139, 139, 150, 255);
inline constexpr ImU32 kColAccent    = IM_COL32(0, 229, 255, 255);
inline constexpr ImU32 kColDanger    = IM_COL32(255, 59, 92, 255);
inline constexpr ImU32 kColSuccess   = IM_COL32(0, 230, 118, 255);

inline ImVec4 col4(ImU32 c) {
    return ImGui::ColorConvertU32ToFloat4(c);
}

inline ImU32 withAlpha(ImU32 c, float a) {
    ImU32 av = static_cast<ImU32>(std::clamp(a, 0.0f, 1.0f) *
                                   static_cast<float>((c >> IM_COL32_A_SHIFT) & 0xFF));
    return (c & ~IM_COL32_A_MASK) | (av << IM_COL32_A_SHIFT);
}

enum IconKind : int {
    IconLogo = 0,
    IconHome,
    IconPlay,
    IconBolt,
    IconSparkle,
    IconWrench,
    IconShield,
    IconSliders,
    IconKey,
    IconGear,
    IconStar,
    IconClose,
    IconSearch
};

// Minimal line-art icons drawn with the ImGui draw list (no texture assets).
inline void drawIcon(ImDrawList* dl, int kind, ImVec2 c, float s, ImU32 col) {
    const float h = s * 0.5f;
    const float th = std::max(1.2f, s * 0.12f);
    switch (kind) {
        case IconLogo: {
            dl->AddLine(ImVec2(c.x, c.y - h), ImVec2(c.x - h * 0.86f, c.y + h), col, th);
            dl->AddLine(ImVec2(c.x, c.y - h), ImVec2(c.x + h * 0.86f, c.y + h), col, th);
            dl->AddLine(ImVec2(c.x - h * 0.38f, c.y + h * 0.25f), ImVec2(c.x + h * 0.38f, c.y + h * 0.25f), col, th);
            break;
        }
        case IconHome: {
            dl->AddTriangleFilled(
                ImVec2(c.x, c.y - h), ImVec2(c.x - h, c.y + h * 0.05f), ImVec2(c.x + h, c.y + h * 0.05f), col);
            dl->AddRectFilled(
                ImVec2(c.x - h * 0.62f, c.y + h * 0.05f), ImVec2(c.x + h * 0.62f, c.y + h), col, 1.0f);
            break;
        }
        case IconPlay: {
            dl->AddTriangleFilled(
                ImVec2(c.x - h * 0.62f, c.y - h), ImVec2(c.x + h * 0.86f, c.y), ImVec2(c.x - h * 0.62f, c.y + h), col);
            break;
        }
        case IconBolt: {
            ImVec2 pts[4] = {
                ImVec2(c.x + h * 0.30f, c.y - h), ImVec2(c.x - h * 0.62f, c.y + h * 0.12f),
                ImVec2(c.x + h * 0.02f, c.y + h * 0.12f), ImVec2(c.x - h * 0.22f, c.y + h)
            };
            dl->AddQuadFilled(pts[0], pts[1], pts[2], pts[3], col);
            break;
        }
        case IconSparkle: {
            dl->AddQuadFilled(
                ImVec2(c.x, c.y - h), ImVec2(c.x + h * 0.42f, c.y), ImVec2(c.x, c.y + h),
                ImVec2(c.x - h * 0.42f, c.y), col);
            dl->AddQuadFilled(
                ImVec2(c.x - h, c.y), ImVec2(c.x - h * 0.55f, c.y - h * 0.28f), ImVec2(c.x - h * 0.1f, c.y),
                ImVec2(c.x - h * 0.55f, c.y + h * 0.28f), withAlpha(col, 0.55f));
            break;
        }
        case IconWrench: {
            dl->AddLine(ImVec2(c.x - h * 0.7f, c.y + h * 0.7f), ImVec2(c.x + h * 0.25f, c.y - h * 0.25f), col, th * 1.6f);
            dl->AddCircle(ImVec2(c.x + h * 0.45f, c.y - h * 0.45f), h * 0.42f, col, 12, th);
            break;
        }
        case IconShield: {
            ImVec2 pts[5] = {
                ImVec2(c.x - h * 0.85f, c.y - h * 0.75f), ImVec2(c.x + h * 0.85f, c.y - h * 0.75f),
                ImVec2(c.x + h * 0.7f, c.y + h * 0.2f), ImVec2(c.x, c.y + h),
                ImVec2(c.x - h * 0.7f, c.y + h * 0.2f)
            };
            dl->AddConvexPolyFilled(pts, 5, col);
            break;
        }
        case IconSliders: {
            for (int i = 0; i < 3; ++i) {
                float y = c.y - h * 0.7f + i * h * 0.7f;
                dl->AddLine(ImVec2(c.x - h, y), ImVec2(c.x + h, y), col, th * 0.9f);
                float kx = (i == 0) ? c.x + h * 0.35f : (i == 1 ? c.x - h * 0.35f : c.x + h * 0.1f);
                dl->AddCircleFilled(ImVec2(kx, y), std::max(1.5f, th), col, 8);
            }
            break;
        }
        case IconKey: {
            dl->AddCircle(ImVec2(c.x - h * 0.4f, c.y - h * 0.35f), h * 0.45f, col, 12, th);
            dl->AddLine(ImVec2(c.x - h * 0.1f, c.y - h * 0.05f), ImVec2(c.x + h * 0.85f, c.y + h * 0.7f), col, th);
            dl->AddLine(ImVec2(c.x + h * 0.35f, c.y + h * 0.25f), ImVec2(c.x + h * 0.62f, c.y), col, th);
            break;
        }
        case IconGear: {
            dl->AddCircle(c, h * 0.48f, col, 14, th);
            for (int i = 0; i < 8; ++i) {
                float a = (static_cast<float>(i) / 8.0f) * 6.2831853f;
                ImVec2 p0(c.x + std::cos(a) * h * 0.62f, c.y + std::sin(a) * h * 0.62f);
                ImVec2 p1(c.x + std::cos(a) * h, c.y + std::sin(a) * h);
                dl->AddLine(p0, p1, col, th);
            }
            break;
        }
        case IconStar: {
            ImVec2 pts[10];
            for (int i = 0; i < 10; ++i) {
                float a = -1.5707963f + static_cast<float>(i) * 0.6283185f;
                float r = (i % 2 == 0) ? h : h * 0.45f;
                pts[i] = ImVec2(c.x + std::cos(a) * r, c.y + std::sin(a) * r);
            }
            dl->AddPolyline(pts, 10, col, ImDrawFlags_Closed, th);
            break;
        }
        case IconClose: {
            dl->AddLine(ImVec2(c.x - h * 0.7f, c.y - h * 0.7f), ImVec2(c.x + h * 0.7f, c.y + h * 0.7f), col, th);
            dl->AddLine(ImVec2(c.x + h * 0.7f, c.y - h * 0.7f), ImVec2(c.x - h * 0.7f, c.y + h * 0.7f), col, th);
            break;
        }
        case IconSearch: {
            dl->AddCircle(ImVec2(c.x - h * 0.15f, c.y - h * 0.15f), h * 0.62f, col, 14, th);
            dl->AddLine(ImVec2(c.x + h * 0.35f, c.y + h * 0.35f), ImVec2(c.x + h * 0.9f, c.y + h * 0.9f), col, th);
            break;
        }
        default:
            break;
    }
}

// Sidebar navigation row.
inline bool navItem(const char* label, int icon, bool active, float width, float scale, float alpha) {
    ImGui::PushID(label);
    ImVec2 p = ImGui::GetCursorScreenPos();
    float h = std::round(36.0f * scale);
    bool clicked = ImGui::InvisibleButton("##nav", ImVec2(width, h));
    bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    if (active) {
        dl->AddRectFilled(p, ImVec2(p.x + width, p.y + h), withAlpha(IM_COL32(0, 229, 255, 26), alpha), 8.0f * scale);
    } else if (hovered) {
        dl->AddRectFilled(p, ImVec2(p.x + width, p.y + h), withAlpha(IM_COL32(255, 255, 255, 12), alpha), 8.0f * scale);
    }

    ImU32 fg = active ? withAlpha(kColAccent, alpha)
                      : withAlpha(hovered ? kColText : kColTextDim, alpha);
    drawIcon(dl, icon, ImVec2(p.x + 16.0f * scale, p.y + h * 0.5f), 14.0f * scale, fg);
    dl->AddText(
        ImVec2(p.x + 32.0f * scale, p.y + (h - ImGui::GetTextLineHeight()) * 0.5f), fg, label);

    ImGui::PopID();
    return clicked;
}

// Quick access pill toggling a boolean config key.
inline bool quickChip(const char* label, const std::string& key, float scale, float alpha) {
    bool& value = Config::get().refBool(key, false);
    ImGui::PushID(key.c_str());

    float w = std::round(ImGui::CalcTextSize(label).x + 34.0f * scale);
    float h = std::round(26.0f * scale);
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool clicked = ImGui::InvisibleButton("##chip", ImVec2(w, h));
    bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    ImU32 bg = value ? withAlpha(IM_COL32(0, 229, 255, 26), alpha)
                     : withAlpha(hovered ? kColCardHover : kColCard, alpha);
    ImU32 border = value ? withAlpha(IM_COL32(0, 229, 255, 90), alpha) : withAlpha(kColBorder, alpha);
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), bg, h * 0.5f);
    dl->AddRect(p, ImVec2(p.x + w, p.y + h), border, h * 0.5f);

    ImU32 dot = value ? withAlpha(kColAccent, alpha) : withAlpha(IM_COL32(68, 68, 68, 255), alpha);
    dl->AddCircleFilled(ImVec2(p.x + 12.0f * scale, p.y + h * 0.5f), 3.0f * scale, dot);
    dl->AddText(
        ImVec2(p.x + 21.0f * scale, p.y + (h - ImGui::GetTextLineHeight()) * 0.5f),
        withAlpha(value ? kColAccent : kColText, alpha), label);

    if (clicked) {
        if (!KeybindManager::get().handleHackClick(key, label)) {
            value = !value;
            Config::get().markAttemptCheated();
            Config::get().markDirty();
        }
    }
    if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
        Config::get().toggleFavorite(key, label);
    }

    ImGui::PopID();
    return clicked;
}

// Small square icon button used by the top bar.
inline bool iconButton(const char* id, int icon, float scale, float alpha) {
    ImGui::PushID(id);
    float s = std::round(34.0f * scale);
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool clicked = ImGui::InvisibleButton("##btn", ImVec2(s, s));
    bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    dl->AddRectFilled(p, ImVec2(p.x + s, p.y + s),
                      withAlpha(hovered ? kColCardHover : kColCard, alpha), 8.0f * scale);
    dl->AddRect(p, ImVec2(p.x + s, p.y + s), withAlpha(kColBorder, alpha), 8.0f * scale);
    drawIcon(dl, icon, ImVec2(p.x + s * 0.5f, p.y + s * 0.5f), 14.0f * scale,
             withAlpha(hovered ? kColText : kColTextDim, alpha));

    ImGui::PopID();
    return clicked;
}

// Applies the dashboard metrics on top of Theme::applyStyle (which is shared
// with the legacy widget look). Called once per frame, before drawing.
inline void applyDashboardStyle(float scale) {
    auto& st = ImGui::GetStyle();
    st.WindowPadding = ImVec2(10.0f * scale, 10.0f * scale);
    st.WindowRounding = 14.0f * scale;
    st.ChildRounding = 12.0f * scale;
    st.FramePadding = ImVec2(7.0f * scale, 3.0f * scale);
    st.FrameRounding = 6.0f * scale;
    st.PopupRounding = 10.0f * scale;
    st.ItemSpacing = ImVec2(6.0f * scale, 3.0f * scale);
    st.ItemInnerSpacing = ImVec2(4.0f * scale, 2.0f * scale);
    st.ScrollbarSize = 6.0f * scale;
    st.ScrollbarRounding = 3.0f * scale;
    st.GrabRounding = 3.0f * scale;
    st.ChildBorderSize = 1.0f;
}

inline bool approxCol(float a, float b) {
    return std::abs(a - b) < 0.02f;
}

// Moves installs still on the old mauve default to the dashboard palette.
// Custom user colours are never touched.
inline void migrateLegacyTheme() {
    auto accent = Config::get().getColor("home.theme.accent", {0.0f, 0.0f, 0.0f, 0.0f});
    if (approxCol(accent[0], 0.796f) && approxCol(accent[1], 0.651f) && approxCol(accent[2], 0.969f)) {
        Config::get().setColor("home.theme.accent", {0.0f, 0.898f, 1.0f, 1.0f});
        Config::get().markDirty();
    }
    auto title = Config::get().getColor("home.theme.title_accent", {0.0f, 0.0f, 0.0f, 0.0f});
    if (approxCol(title[0], 0.796f) && approxCol(title[1], 0.651f) && approxCol(title[2], 0.969f)) {
        Config::get().setColor("home.theme.title_accent", {0.0f, 0.722f, 0.831f, 1.0f});
        Config::get().markDirty();
    }
    auto bg = Config::get().getColor("home.theme.background", {0.0f, 0.0f, 0.0f, 0.0f});
    if (approxCol(bg[0], 0.118f) && approxCol(bg[1], 0.118f) && approxCol(bg[2], 0.180f)) {
        Config::get().setColor("home.theme.background", {0.039f, 0.039f, 0.047f, 1.0f});
        Config::get().markDirty();
    }
}

} // namespace axis::ui::dashboard
