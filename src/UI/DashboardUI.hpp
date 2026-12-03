#pragma once

#include "../Core/Config.hpp"
#include <imgui.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <string>

namespace axis::ui::dashboard {

using axis::core::Config;

inline ImU32 toImU32(const std::array<float, 4>& c) {
    auto clampU8 = [](float v) -> ImU32 {
        return static_cast<ImU32>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f);
    };
    return IM_COL32(clampU8(c[0]), clampU8(c[1]), clampU8(c[2]), clampU8(c[3]));
}

inline ImU32 shiftBrightness(const std::array<float, 4>& base, int deltaR, int deltaG, int deltaB) {
    auto clampU8 = [](int v) -> ImU32 {
        return static_cast<ImU32>(std::clamp(v, 0, 255));
    };
    int r = static_cast<int>(std::clamp(base[0], 0.0f, 1.0f) * 255.0f + 0.5f) + deltaR;
    int g = static_cast<int>(std::clamp(base[1], 0.0f, 1.0f) * 255.0f + 0.5f) + deltaG;
    int b = static_cast<int>(std::clamp(base[2], 0.0f, 1.0f) * 255.0f + 0.5f) + deltaB;
    return IM_COL32(clampU8(r), clampU8(g), clampU8(b), 255);
}

inline ImU32 bgCol() {
    auto c = Config::get().getColor("home.theme.background", {0.039f, 0.039f, 0.047f, 1.0f});
    c[3] = 1.0f;
    return toImU32(c);
}

inline ImU32 sidebarCol() {
    auto c = Config::get().getColor("home.theme.background", {0.039f, 0.039f, 0.047f, 1.0f});
    return shiftBrightness(c, 5, 6, 11);   // ink base -> slightly lifted rail
}

inline ImU32 cardCol() {
    auto c = Config::get().getColor("home.theme.background", {0.039f, 0.039f, 0.047f, 1.0f});
    return shiftBrightness(c, 10, 11, 18); // ink base -> surface
}

inline ImU32 cardHoverCol() {
    auto c = Config::get().getColor("home.theme.background", {0.039f, 0.039f, 0.047f, 1.0f});
    return shiftBrightness(c, 17, 19, 29);
}

// Nested / pressed surfaces (rows inside a card, chips, segmented controls).
inline ImU32 surfaceHighCol() {
    auto c = Config::get().getColor("home.theme.background", {0.039f, 0.039f, 0.047f, 1.0f});
    return shiftBrightness(c, 22, 24, 36);
}

inline ImU32 borderCol() {
    auto c = Config::get().getColor("home.theme.background", {0.039f, 0.039f, 0.047f, 1.0f});
    return shiftBrightness(c, 27, 29, 42); // hairline
}

inline ImU32 accentCol() {
    auto c = Config::get().getColor("home.theme.accent", {0.0f, 0.898f, 1.0f, 1.0f});
    c[3] = 1.0f;
    return toImU32(c);
}

inline ImU32 accentDimCol() {
    auto c = Config::get().getColor("home.theme.accent", {0.0f, 0.898f, 1.0f, 1.0f});
    c[0] *= 0.80f;
    c[1] *= 0.80f;
    c[2] *= 0.86f;
    c[3] = 1.0f;
    return toImU32(c);
}

inline ImU32 withAlpha(ImU32 c, float a); // defined below, forward declared for the helpers here

// Secondary accent: the far end of the Aurora gradient (logo, active pill,
// switch tracks, progress bars). Purely decorative, never a feature colour.
inline ImU32 accentAltCol() {
    auto c = Config::get().getColor("home.theme.accent2", {0.545f, 0.361f, 0.965f, 1.0f});
    c[3] = 1.0f;
    return toImU32(c);
}

// Vertical accent gradient with rounded ends (AddRectFilledMultiColor has no
// rounding, so the two end caps are painted solid and the middle blends).
inline void gradientFill(ImDrawList* dl, ImVec2 a, ImVec2 b, float rounding,
                         ImU32 top, ImU32 bottom, float alpha = 1.0f) {
    top = withAlpha(top, alpha);
    bottom = withAlpha(bottom, alpha);
    rounding = std::min(rounding, (b.y - a.y) * 0.5f);
    dl->AddRectFilled(a, b, top, rounding);
    float h = b.y - a.y;
    if (h <= rounding * 2.0f + 1.0f) return;
    dl->AddRectFilledMultiColor(ImVec2(a.x, a.y + rounding), ImVec2(b.x, b.y - rounding),
                                top, top, bottom, bottom);
}

// Soft accent halo used behind the logo badge and the active nav pill.
inline void accentHalo(ImDrawList* dl, ImVec2 a, ImVec2 b, float rounding, float alpha) {
    dl->AddRectFilled(ImVec2(a.x - 1.0f, a.y - 1.0f), ImVec2(b.x + 1.0f, b.y + 1.0f),
                      withAlpha(accentCol(), 0.10f * alpha), rounding + 2.0f);
}

inline ImU32 textCol() {
    if (Config::get().getBool("home.theme.dark_text", false)) {
        return IM_COL32(28, 30, 38, 255);
    }
    return IM_COL32(232, 232, 237, 255); // #e8e8ed
}

inline ImU32 textDimCol() {
    if (Config::get().getBool("home.theme.dark_text", false)) {
        return IM_COL32(85, 88, 102, 255);
    }
    return IM_COL32(139, 139, 150, 255); // #8b8b96
}

inline constexpr ImU32 kColDanger    = IM_COL32(255, 59, 92, 255);   // #ff3b5c
inline constexpr ImU32 kColSuccess   = IM_COL32(0, 230, 118, 255);   // #00e676
inline constexpr ImU32 kColWarning   = IM_COL32(255, 171, 0, 255);   // #ffab00

inline ImVec4 col4(ImU32 c) {
    return ImGui::ColorConvertU32ToFloat4(c);
}

inline ImU32 withAlpha(ImU32 c, float a) {
    ImU32 origA = (c >> IM_COL32_A_SHIFT) & 0xFF;
    ImU32 av = static_cast<ImU32>(std::clamp(a, 0.0f, 1.0f) *
                                  static_cast<float>(origA) + 0.5f);
    return (c & ~(0xFFu << IM_COL32_A_SHIFT)) | (av << IM_COL32_A_SHIFT);
}

enum IconKind : int {
    IconLogo = 0,
    IconHome,
    IconPlay,
    IconSpeed,
    IconCosmetic,
    IconCreator,
    IconBypass,
    IconInterface,
    IconKeybind,
    IconSun,
    IconGear,
    IconClose,
    IconSearch,
    IconPrecision,
    IconShield,
    IconMonitor,
    IconUser,
    IconReplay,
    IconBot,
    IconCpu,
    IconVolume,
    IconList,
    IconEye,
    IconChevron,
    IconUndo,
    IconCommand,
    IconHistory,
};

inline void drawIcon(ImDrawList* dl, int kind, ImVec2 c, float s, ImU32 col) {
    float h = s * 0.42f;
    float th = std::max(1.4f, s * 0.11f);
    switch (kind) {
        case IconLogo: { // Stylised glowing A monogram inside logo badge
            dl->AddLine(ImVec2(c.x, c.y - h), ImVec2(c.x - h * 0.85f, c.y + h * 0.88f), col, th * 1.15f);
            dl->AddLine(ImVec2(c.x, c.y - h), ImVec2(c.x + h * 0.85f, c.y + h * 0.88f), col, th * 1.15f);
            dl->AddLine(ImVec2(c.x - h * 0.44f, c.y + h * 0.25f), ImVec2(c.x + h * 0.44f, c.y + h * 0.25f), col, th * 1.1f);
            break;
        }
        case IconHome: { // House silhouette
            dl->AddTriangleFilled(
                ImVec2(c.x, c.y - h), ImVec2(c.x - h, c.y + h * 0.05f), ImVec2(c.x + h, c.y + h * 0.05f), col);
            dl->AddRectFilled(
                ImVec2(c.x - h * 0.62f, c.y + h * 0.05f), ImVec2(c.x + h * 0.62f, c.y + h * 0.92f), col, 1.5f);
            break;
        }
        case IconPlay: { // Play arrow
            dl->AddTriangleFilled(
                ImVec2(c.x - h * 0.60f, c.y - h), ImVec2(c.x + h * 0.88f, c.y), ImVec2(c.x - h * 0.60f, c.y + h), col);
            break;
        }
        case IconSpeed: { // Fast lightning bolt
            ImVec2 pts[4] = {
                ImVec2(c.x + h * 0.30f, c.y - h), ImVec2(c.x - h * 0.62f, c.y + h * 0.12f),
                ImVec2(c.x + h * 0.02f, c.y + h * 0.12f), ImVec2(c.x - h * 0.22f, c.y + h)
            };
            dl->AddPolyline(pts, 4, col, 0, th * 1.35f);
            break;
        }
        case IconCosmetic: { // Starburst / Sparkles
            dl->AddQuadFilled(
                ImVec2(c.x, c.y - h), ImVec2(c.x + h * 0.38f, c.y), ImVec2(c.x, c.y + h),
                ImVec2(c.x - h * 0.38f, c.y), col);
            dl->AddQuadFilled(
                ImVec2(c.x - h, c.y), ImVec2(c.x, c.y - h * 0.35f), ImVec2(c.x + h, c.y),
                ImVec2(c.x, c.y + h * 0.35f), col);
            break;
        }
        case IconCreator: { // Wrench / Hammer stroke
            dl->AddLine(ImVec2(c.x - h * 0.7f, c.y + h * 0.7f), ImVec2(c.x + h * 0.25f, c.y - h * 0.25f), col, th * 1.45f);
            dl->AddCircle(ImVec2(c.x + h * 0.45f, c.y - h * 0.45f), h * 0.42f, col, 12, th);
            break;
        }
        case IconBypass:
        case IconShield: { // Security shield outline
            ImVec2 pts[5] = {
                ImVec2(c.x - h * 0.80f, c.y - h * 0.72f), ImVec2(c.x + h * 0.80f, c.y - h * 0.72f),
                ImVec2(c.x + h * 0.68f, c.y + h * 0.18f), ImVec2(c.x, c.y + h),
                ImVec2(c.x - h * 0.68f, c.y + h * 0.18f)
            };
            dl->AddConvexPolyFilled(pts, 5, withAlpha(col, 0.16f));
            dl->AddPolyline(pts, 5, col, ImDrawFlags_Closed, th);
            break;
        }
        case IconInterface:
        case IconMonitor: { // Sliders / Screen lines
            for (int r = -1; r <= 1; ++r) {
                float y = c.y + static_cast<float>(r) * h * 0.62f;
                dl->AddLine(ImVec2(c.x - h, y), ImVec2(c.x + h, y), col, th * 0.9f);
                float kx = c.x + (r == 0 ? h * 0.36f : -h * 0.36f);
                dl->AddCircleFilled(ImVec2(kx, y), std::max(1.8f, th * 1.15f), col, 8);
            }
            break;
        }
        case IconKeybind: { // Keyboard keycap
            dl->AddRect(ImVec2(c.x - h * 0.92f, c.y - h * 0.68f), ImVec2(c.x + h * 0.92f, c.y + h * 0.68f), col, 2.0f, 0, th);
            dl->AddLine(ImVec2(c.x - h * 0.42f, c.y + h * 0.18f), ImVec2(c.x + h * 0.42f, c.y + h * 0.18f), col, th);
            dl->AddCircleFilled(ImVec2(c.x - h * 0.4f, c.y - h * 0.22f), std::max(1.2f, th * 0.75f), col, 6);
            dl->AddCircleFilled(ImVec2(c.x + h * 0.4f, c.y - h * 0.22f), std::max(1.2f, th * 0.75f), col, 6);
            break;
        }
        case IconSun: { // Theme sun rays
            dl->AddCircle(c, h * 0.42f, col, 12, th);
            for (int i = 0; i < 8; ++i) {
                float a = static_cast<float>(i) * 0.78539816f;
                ImVec2 p0(c.x + std::cos(a) * h * 0.66f, c.y + std::sin(a) * h * 0.66f);
                ImVec2 p1(c.x + std::cos(a) * h, c.y + std::sin(a) * h);
                dl->AddLine(p0, p1, col, th);
            }
            break;
        }
        case IconGear: { // Settings gear
            dl->AddCircle(c, h * 0.44f, col, 12, th * 1.1f);
            for (int i = 0; i < 6; ++i) {
                float a = static_cast<float>(i) * 1.04719755f;
                ImVec2 p0(c.x + std::cos(a) * h * 0.56f, c.y + std::sin(a) * h * 0.56f);
                ImVec2 p1(c.x + std::cos(a) * h * 0.92f, c.y + std::sin(a) * h * 0.92f);
                dl->AddLine(p0, p1, col, th * 1.35f);
            }
            break;
        }
        case IconUser: { // Profile silhouette (HTML top-right button)
            dl->AddCircle(ImVec2(c.x, c.y - h * 0.38f), h * 0.36f, col, 12, th);
            dl->PathArcTo(ImVec2(c.x, c.y + h * 0.85f), h * 0.68f, 3.3f, 6.12f, 10);
            dl->PathStroke(col, 0, th);
            break;
        }
        case IconPrecision: { // Target bullseye for Frame Counter
            dl->AddCircle(c, h * 0.85f, col, 16, th);
            dl->AddCircle(c, h * 0.42f, col, 12, th);
            dl->AddCircleFilled(c, std::max(1.8f, th), col, 8);
            break;
        }
        case IconReplay: { // Film / timeline bars
            dl->AddRect(ImVec2(c.x - h * 0.85f, c.y - h * 0.68f), ImVec2(c.x + h * 0.85f, c.y + h * 0.68f), col, 2.0f, 0, th);
            dl->AddTriangleFilled(
                ImVec2(c.x - h * 0.25f, c.y - h * 0.35f),
                ImVec2(c.x + h * 0.40f, c.y),
                ImVec2(c.x - h * 0.25f, c.y + h * 0.35f), col);
            break;
        }
        case IconBot: { // Bot head with antenna
            dl->AddLine(ImVec2(c.x, c.y - h * 0.95f), ImVec2(c.x, c.y - h * 0.62f), col, th);
            dl->AddCircleFilled(ImVec2(c.x, c.y - h), std::max(1.2f, th * 0.75f), col, 8);
            dl->AddRect(ImVec2(c.x - h * 0.85f, c.y - h * 0.55f), ImVec2(c.x + h * 0.85f, c.y + h * 0.9f), col, 2.5f, 0, th);
            dl->AddCircleFilled(ImVec2(c.x - h * 0.38f, c.y + h * 0.14f), std::max(1.4f, th * 0.95f), col, 8);
            dl->AddCircleFilled(ImVec2(c.x + h * 0.38f, c.y + h * 0.14f), std::max(1.4f, th * 0.95f), col, 8);
            dl->AddLine(ImVec2(c.x - h * 0.3f, c.y + h * 0.52f), ImVec2(c.x + h * 0.3f, c.y + h * 0.52f), col, th);
            break;
        }
        case IconCpu: { // Processor chip
            dl->AddRect(ImVec2(c.x - h * 0.62f, c.y - h * 0.62f), ImVec2(c.x + h * 0.62f, c.y + h * 0.62f), col, 2.0f, 0, th);
            dl->AddRect(ImVec2(c.x - h * 0.24f, c.y - h * 0.24f), ImVec2(c.x + h * 0.24f, c.y + h * 0.24f), col, 1.0f, 0, th * 0.8f);
            for (int i = -1; i <= 1; ++i) {
                float o = static_cast<float>(i) * h * 0.42f;
                dl->AddLine(ImVec2(c.x + o, c.y - h * 0.95f), ImVec2(c.x + o, c.y - h * 0.62f), col, th);
                dl->AddLine(ImVec2(c.x + o, c.y + h * 0.62f), ImVec2(c.x + o, c.y + h * 0.95f), col, th);
                dl->AddLine(ImVec2(c.x - h * 0.95f, c.y + o), ImVec2(c.x - h * 0.62f, c.y + o), col, th);
                dl->AddLine(ImVec2(c.x + h * 0.62f, c.y + o), ImVec2(c.x + h * 0.95f, c.y + o), col, th);
            }
            break;
        }
        case IconVolume: { // Speaker with sound wave
            ImVec2 pts[4] = {
                ImVec2(c.x - h * 0.9f, c.y - h * 0.3f), ImVec2(c.x - h * 0.45f, c.y - h * 0.3f),
                ImVec2(c.x + h * 0.05f, c.y - h * 0.85f), ImVec2(c.x + h * 0.05f, c.y + h * 0.85f)
            };
            dl->AddConvexPolyFilled(pts, 4, col);
            dl->AddRectFilled(ImVec2(c.x - h * 0.95f, c.y - h * 0.3f), ImVec2(c.x - h * 0.45f, c.y + h * 0.3f), col);
            dl->PathArcTo(ImVec2(c.x + h * 0.15f, c.y), h * 0.62f, -1.0f, 1.0f, 10);
            dl->PathStroke(col, 0, th);
            break;
        }
        case IconList: { // Bulleted list
            for (int r = -1; r <= 1; ++r) {
                float y = c.y + static_cast<float>(r) * h * 0.62f;
                dl->AddCircleFilled(ImVec2(c.x - h * 0.75f, y), std::max(1.3f, th * 0.8f), col, 8);
                dl->AddLine(ImVec2(c.x - h * 0.42f, y), ImVec2(c.x + h * 0.9f, y), col, th * 0.95f);
            }
            break;
        }
        case IconEye: { // Eye outline with pupil
            ImVec2 pts[20];
            for (int i = 0; i < 20; ++i) {
                float a = static_cast<float>(i) * 0.31415926f;
                pts[i] = ImVec2(c.x + std::cos(a) * h, c.y + std::sin(a) * h * 0.62f);
            }
            dl->AddPolyline(pts, 20, col, ImDrawFlags_Closed, th);
            dl->AddCircleFilled(c, std::max(1.6f, h * 0.30f), col, 12);
            break;
        }
        case IconChevron: { // Downward chevron
            dl->AddLine(ImVec2(c.x - h * 0.6f, c.y - h * 0.25f), ImVec2(c.x, c.y + h * 0.35f), col, th * 1.1f);
            dl->AddLine(ImVec2(c.x, c.y + h * 0.35f), ImVec2(c.x + h * 0.6f, c.y - h * 0.25f), col, th * 1.1f);
            break;
        }
        case IconUndo: { // Counter-clockwise undo arrow
            dl->PathArcTo(ImVec2(c.x, c.y + h * 0.12f), h * 0.72f, 2.60f, 6.05f, 14);
            dl->PathStroke(col, 0, th * 1.1f);
            dl->AddTriangleFilled(
                ImVec2(c.x - h * 0.80f, c.y - h * 0.58f),
                ImVec2(c.x - h * 0.86f, c.y - h * 0.02f),
                ImVec2(c.x - h * 0.28f, c.y - h * 0.24f), col);
            break;
        }
        case IconCommand: { // Terminal prompt: chevron + caret line
            dl->AddLine(ImVec2(c.x - h * 0.85f, c.y - h * 0.55f), ImVec2(c.x - h * 0.25f, c.y), col, th * 1.2f);
            dl->AddLine(ImVec2(c.x - h * 0.25f, c.y), ImVec2(c.x - h * 0.85f, c.y + h * 0.55f), col, th * 1.2f);
            dl->AddLine(ImVec2(c.x + h * 0.05f, c.y + h * 0.55f), ImVec2(c.x + h * 0.85f, c.y + h * 0.55f), col, th * 1.2f);
            break;
        }
        case IconHistory: { // Clock with a rewind hand
            dl->AddCircle(c, h * 0.78f, col, 18, th);
            dl->AddLine(ImVec2(c.x, c.y - h * 0.34f), ImVec2(c.x, c.y + h * 0.10f), col, th);
            dl->AddLine(ImVec2(c.x, c.y + h * 0.10f), ImVec2(c.x + h * 0.38f, c.y + h * 0.28f), col, th);
            break;
        }
        case IconClose: { // Crisp X
            dl->AddLine(ImVec2(c.x - h * 0.72f, c.y - h * 0.72f), ImVec2(c.x + h * 0.72f, c.y + h * 0.72f), col, th * 1.15f);
            dl->AddLine(ImVec2(c.x + h * 0.72f, c.y - h * 0.72f), ImVec2(c.x - h * 0.72f, c.y + h * 0.72f), col, th * 1.15f);
            break;
        }
        case IconSearch: { // Magnifying glass
            dl->AddCircle(ImVec2(c.x - h * 0.16f, c.y - h * 0.16f), h * 0.58f, col, 14, th);
            dl->AddLine(ImVec2(c.x + h * 0.28f, c.y + h * 0.28f), ImVec2(c.x + h * 0.85f, c.y + h * 0.85f), col, th * 1.15f);
            break;
        }
        default: {
            dl->AddCircleFilled(c, h * 0.45f, col);
            break;
        }
    }
}

inline bool navItem(const char* label, int icon, bool active, float width, float scale, float alpha) {
    ImGui::PushID(label);
    ImVec2 p = ImGui::GetCursorScreenPos();
    float h = 36.0f * scale;
    bool clicked = ImGui::InvisibleButton("##nav", ImVec2(width, h));
    bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    ImU32 acc = accentCol();
    if (active) {
        dl->AddRectFilled(p, ImVec2(p.x + width, p.y + h), withAlpha(acc, 0.12f * alpha), 8.0f * scale);
    } else if (hovered) {
        dl->AddRectFilled(p, ImVec2(p.x + width, p.y + h), withAlpha(IM_COL32(255, 255, 255, 11), alpha), 8.0f * scale);
    }

    ImU32 fg = active ? withAlpha(acc, alpha)
                      : withAlpha(hovered ? textCol() : textDimCol(), alpha);
    drawIcon(dl, icon, ImVec2(p.x + 17.0f * scale, p.y + h * 0.5f), 15.0f * scale,
             active ? fg : withAlpha(fg, 0.82f));
    dl->AddText(
        ImVec2(p.x + 34.0f * scale, p.y + (h - ImGui::GetTextLineHeight()) * 0.5f), fg, label);

    ImGui::PopID();
    return clicked;
}

inline bool quickChip(const char* label, const std::string& key, float scale, float alpha) {
    ImGui::PushID(key.c_str());
    bool value = Config::get().getBool(key, false);
    ImVec2 ts = ImGui::CalcTextSize(label);
    float h = 30.0f * scale;
    float w = ts.x + 34.0f * scale;
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool clicked = ImGui::InvisibleButton("##chip", ImVec2(w, h));
    bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    ImU32 acc = accentCol();
    ImU32 bg = value ? withAlpha(acc, 0.11f * alpha)
                     : withAlpha(hovered ? cardHoverCol() : cardCol(), alpha);
    ImU32 border = value ? withAlpha(acc, 0.38f * alpha)
                         : withAlpha(hovered ? shiftBrightness({0.25f, 0.25f, 0.28f, 1.0f}, 0, 0, 0) : borderCol(), alpha);
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), bg, h * 0.5f);
    dl->AddRect(p, ImVec2(p.x + w, p.y + h), border, h * 0.5f);

    ImVec2 dotPos(p.x + 13.0f * scale, p.y + h * 0.5f);
    if (value) {
        dl->AddCircleFilled(dotPos, 5.5f * scale, withAlpha(acc, 0.24f * alpha), 12);
    }
    ImU32 dot = value ? withAlpha(acc, alpha) : withAlpha(IM_COL32(72, 72, 82, 255), alpha);
    dl->AddCircleFilled(dotPos, 3.0f * scale, dot, 10);
    dl->AddText(
        ImVec2(p.x + 22.0f * scale, p.y + (h - ImGui::GetTextLineHeight()) * 0.5f),
        withAlpha(value ? acc : textCol(), alpha), label);

    if (clicked) {
        Config::get().setBool(key, !value);
        Config::get().markDirty();
    }
    ImGui::PopID();
    return clicked;
}

inline bool quickChipEx(const char* label, const char* meta, bool active, float scale, float alpha) {
    ImGui::PushID(label);
    ImVec2 ts = ImGui::CalcTextSize(label);
    float h = 30.0f * scale;
    float metaW = (meta && *meta) ? (ImGui::CalcTextSize(meta).x + 13.0f * scale) : 0.0f;
    float w = ts.x + 34.0f * scale + (metaW > 0.0f ? metaW + 4.0f * scale : 0.0f);
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool clicked = ImGui::InvisibleButton("##chip", ImVec2(w, h));
    bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    ImU32 acc = accentCol();
    ImU32 bg = active ? withAlpha(acc, 0.11f * alpha)
                      : withAlpha(hovered ? cardHoverCol() : cardCol(), alpha);
    ImU32 border = active ? withAlpha(acc, 0.42f * alpha)
                          : withAlpha(hovered ? shiftBrightness({0.26f, 0.26f, 0.29f, 1.0f}, 0, 0, 0) : borderCol(), alpha);
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), bg, h * 0.5f);
    dl->AddRect(p, ImVec2(p.x + w, p.y + h), border, h * 0.5f);

    ImVec2 dotPos(p.x + 13.0f * scale, p.y + h * 0.5f);
    if (active) {
        dl->AddCircleFilled(dotPos, 5.5f * scale, withAlpha(acc, 0.24f * alpha), 12);
    }
    ImU32 dot = active ? withAlpha(acc, alpha) : withAlpha(IM_COL32(72, 72, 82, 255), alpha);
    dl->AddCircleFilled(dotPos, 3.0f * scale, dot, 10);
    dl->AddText(
        ImVec2(p.x + 22.0f * scale, p.y + (h - ImGui::GetTextLineHeight()) * 0.5f),
        withAlpha(active ? acc : textCol(), alpha), label);

    if (metaW > 0.0f) {
        float metaX = p.x + w - metaW - 6.0f * scale;
        dl->AddRectFilled(
            ImVec2(metaX, p.y + 7.0f * scale),
            ImVec2(p.x + w - 6.0f * scale, p.y + h - 7.0f * scale),
            withAlpha(active ? acc : IM_COL32(255, 255, 255, 255), 0.09f * alpha), 99.0f);
        dl->AddText(
            ImVec2(metaX + 6.0f * scale, p.y + (h - ImGui::GetTextLineHeight()) * 0.5f),
            withAlpha(active ? acc : textDimCol(), alpha), meta);
    }

    ImGui::PopID();
    return clicked;
}

inline bool iconButton(const char* id, int icon, float scale, float alpha, bool active = false) {
    ImGui::PushID(id);
    float s = 34.0f * scale;
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool clicked = ImGui::InvisibleButton("##btn", ImVec2(s, s));
    bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    ImU32 acc = accentCol();
    ImU32 fill = active ? withAlpha(acc, 0.14f * alpha)
                        : withAlpha(hovered ? cardHoverCol() : cardCol(), alpha);
    ImU32 brd = active ? withAlpha(acc, 0.45f * alpha) : withAlpha(borderCol(), alpha);
    dl->AddRectFilled(p, ImVec2(p.x + s, p.y + s), fill, 8.0f * scale);
    dl->AddRect(p, ImVec2(p.x + s, p.y + s), brd, 8.0f * scale);
    drawIcon(dl, icon, ImVec2(p.x + s * 0.5f, p.y + s * 0.5f), 15.0f * scale,
             withAlpha(active ? acc : (hovered ? textCol() : textDimCol()), alpha));

    ImGui::PopID();
    return clicked;
}

inline void drawCardHeader(const char* title, int icon, float scale, float alpha) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* font = ImGui::GetFont();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float h = 27.0f * scale;
    float w = std::max(10.0f, ImGui::GetContentRegionAvail().x);
    float chip = 21.0f * scale;

    // Icon chip: tinted square, accent glyph inside.
    ImVec2 cMin(p.x, p.y + (h - chip) * 0.5f);
    ImVec2 cMax(cMin.x + chip, cMin.y + chip);
    dl->AddRectFilled(cMin, cMax, withAlpha(accentCol(), 0.11f * alpha), 7.0f * scale);
    dl->AddRect(cMin, cMax, withAlpha(accentCol(), 0.20f * alpha), 7.0f * scale);
    drawIcon(dl, icon, ImVec2((cMin.x + cMax.x) * 0.5f, (cMin.y + cMax.y) * 0.5f),
             chip * 0.58f, withAlpha(accentCol(), 0.92f * alpha));

    // Uppercase micro title
    std::string upper(title);
    for (char& ch : upper) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    float sz = std::max(10.0f, ImGui::GetFontSize() * 0.80f);
    dl->AddText(font, sz, ImVec2(cMax.x + 9.0f * scale, p.y + (h - sz) * 0.5f),
                withAlpha(textCol(), alpha), upper.c_str());
    ImGui::Dummy(ImVec2(w, h + 4.0f * scale));
}

inline void applyDashboardStyle(float scale) {
    ImGuiStyle& st = ImGui::GetStyle();
    st.WindowPadding = ImVec2(14.0f * scale, 14.0f * scale);
    st.WindowRounding = 16.0f * scale;
    st.ChildRounding = 16.0f * scale;
    st.PopupRounding = 12.0f * scale;
    st.FramePadding = ImVec2(9.0f * scale, 6.0f * scale);
    st.FrameRounding = 10.0f * scale;
    st.GrabRounding = 8.0f * scale;
    st.ScrollbarSize = 6.0f * scale;
    st.ScrollbarRounding = 8.0f * scale;
    st.ItemSpacing = ImVec2(6.0f * scale, 5.0f * scale);
    st.ItemInnerSpacing = ImVec2(6.0f * scale, 4.0f * scale);
    st.WindowBorderSize = 1.0f;

    auto& cols = st.Colors;
    ImVec4 cBg = col4(sidebarCol());
    ImVec4 cCard = col4(cardCol());
    ImVec4 cHover = col4(cardHoverCol());
    ImVec4 cBorder = col4(borderCol());
    ImVec4 cAccent = col4(accentCol());
    ImVec4 cAccentDim = col4(accentDimCol());
    ImVec4 cText = col4(textCol());
    ImVec4 cTextDim = col4(textDimCol());

    cols[ImGuiCol_Text] = cText;
    cols[ImGuiCol_TextDisabled] = cTextDim;
    cols[ImGuiCol_WindowBg] = cBg;
    cols[ImGuiCol_ChildBg] = ImVec4(0, 0, 0, 0);
    cols[ImGuiCol_PopupBg] = cBg;
    cols[ImGuiCol_Border] = cBorder;
    cols[ImGuiCol_BorderShadow] = ImVec4(0, 0, 0, 0);
    cols[ImGuiCol_FrameBg] = cCard;
    cols[ImGuiCol_FrameBgHovered] = cHover;
    cols[ImGuiCol_FrameBgActive] = cHover;
    cols[ImGuiCol_TitleBg] = cBg;
    cols[ImGuiCol_TitleBgActive] = cCard;
    cols[ImGuiCol_TitleBgCollapsed] = cBg;
    cols[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    cols[ImGuiCol_ScrollbarGrab] = ImVec4(cBorder.x, cBorder.y, cBorder.z, 0.7f);
    cols[ImGuiCol_ScrollbarGrabHovered] = cTextDim;
    cols[ImGuiCol_ScrollbarGrabActive] = cAccent;
    cols[ImGuiCol_CheckMark] = cAccent;
    cols[ImGuiCol_SliderGrab] = cAccentDim;
    cols[ImGuiCol_SliderGrabActive] = cAccent;
    cols[ImGuiCol_Button] = cCard;
    cols[ImGuiCol_ButtonHovered] = cHover;
    cols[ImGuiCol_ButtonActive] = ImVec4(cAccent.x, cAccent.y, cAccent.z, 0.25f);
    cols[ImGuiCol_Header] = ImVec4(cAccent.x, cAccent.y, cAccent.z, 0.16f);
    cols[ImGuiCol_HeaderHovered] = ImVec4(cAccent.x, cAccent.y, cAccent.z, 0.24f);
    cols[ImGuiCol_HeaderActive] = ImVec4(cAccent.x, cAccent.y, cAccent.z, 0.34f);
    cols[ImGuiCol_Separator] = cBorder;
    cols[ImGuiCol_SeparatorHovered] = cAccentDim;
    cols[ImGuiCol_SeparatorActive] = cAccent;
}

inline void migrateLegacyTheme() {
    int preset = Config::get().getInt("home.theme", 0);
    if (preset != 0) return;
    auto acc = Config::get().getColor("home.theme.accent", {0.0f, 0.898f, 1.0f, 1.0f});
    if (std::abs(acc[0] - 0.796f) < 0.03f && std::abs(acc[1] - 0.651f) < 0.03f && std::abs(acc[2] - 0.969f) < 0.03f) {
        Config::get().setColor("home.theme.accent", {0.0f, 0.898f, 1.0f, 1.0f});
        Config::get().setColor("home.theme.title_accent", {0.0f, 0.898f, 1.0f, 1.0f});
        Config::get().setColor("home.theme.background", {0.039f, 0.039f, 0.047f, 1.0f});
        Config::get().markDirty();
    }
}

} // namespace axis::ui::dashboard

namespace axis::ui {
namespace dash = dashboard;
} // namespace axis::ui
