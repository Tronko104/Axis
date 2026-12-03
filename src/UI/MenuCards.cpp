#include "Menu.hpp"
#include "DashboardUI.hpp"
#include "../Core/Config.hpp"

#include <imgui.h>
#include <algorithm>
#include <functional>

namespace axis::ui {

using core::Config;

void Menu::drawPanelCard(const char* id, const char* title, int icon, float width,
                         const std::function<void()>& drawFn) {
    float scale = std::clamp(Config::get().getFloat("home.scale", 1.0f), 0.5f, 2.5f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->ChannelsSplit(2);
    dl->ChannelsSetCurrent(1);

    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 14.0f * scale);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f * scale, 13.0f * scale));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
    ImGui::BeginChild(id, ImVec2(width, 0.0f),
        ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding,
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

    dash::drawCardHeader(title, icon, scale, m_animProgress);
    if (drawFn) drawFn();

    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);

    ImVec2 cMin = ImGui::GetItemRectMin();
    ImVec2 cMax = ImGui::GetItemRectMax();
    bool hovered = ImGui::IsMouseHoveringRect(cMin, cMax);
    float alpha = m_animProgress;

    dl->ChannelsSetCurrent(0);
    // Elevated surface with a soft top sheen, so cards read as layered panels.
    dl->AddRectFilled(cMin, cMax, dash::withAlpha(dash::cardCol(), alpha), 14.0f * scale);
    float sheenH = std::min((cMax.y - cMin.y) * 0.55f, 90.0f * scale);
    dl->AddRectFilledMultiColor(
        ImVec2(cMin.x + 1.0f, cMin.y + 1.0f), ImVec2(cMax.x - 1.0f, cMin.y + sheenH),
        dash::withAlpha(IM_COL32(255, 255, 255, 255), 0.028f * alpha),
        dash::withAlpha(IM_COL32(255, 255, 255, 255), 0.020f * alpha),
        dash::withAlpha(IM_COL32(255, 255, 255, 255), 0.0f),
        dash::withAlpha(IM_COL32(255, 255, 255, 255), 0.0f));
    // Hairline top edge in the accent, then the frame.
    dl->AddLine(ImVec2(cMin.x + 14.0f * scale, cMin.y + 0.5f),
                ImVec2(cMin.x + 56.0f * scale, cMin.y + 0.5f),
                dash::withAlpha(dash::accentCol(), 0.55f * alpha), 1.4f * scale);
    dl->AddRect(cMin, cMax,
                dash::withAlpha(hovered ? dash::accentDimCol() : dash::borderCol(),
                                (hovered ? 0.75f : 1.0f) * alpha),
                14.0f * scale);
    dl->ChannelsMerge();
}

} // namespace axis::ui
